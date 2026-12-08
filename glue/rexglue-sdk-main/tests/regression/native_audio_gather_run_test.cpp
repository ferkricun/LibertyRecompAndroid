#include "gta4_audio_sample_gather.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>

using gta4::audio::TryGatherSamples8;

struct Result {
  uint64_t phase, last = 42;
  std::array<uint16_t, 8> current{}, next{};
  std::array<uint32_t, 16> reads{};
  unsigned count = 0;
  bool ok = false;
  uint16_t Read(uint32_t a) {
    assert(count < reads.size());
    reads[count++] = a;
    return uint16_t((a >> 1) ^ (a >> 16));
  }
  bool operator==(const Result&) const = default;
};

// Independent per-pair range validation and read sequence.
static Result Reference(uint64_t source, uint64_t step, uint64_t phase) {
  Result r{phase};
  if (source & 1) return r;
  std::array<uint64_t, 8> addresses{};
  uint64_t cursor = phase;
  for (auto& a : addresses) {
    a = source + uint32_t(uint32_t(cursor >> 32) << 1);
    cursor += step;
    uint32_t p = uint32_t(a);
    if (!gta4::audio::GatherPairInRam(p)) return r;
  }
  for (unsigned i = 0; i < 8; ++i) {
    r.next[7-i] = r.Read(uint32_t(addresses[i]) + 2);
    r.current[7-i] = r.Read(uint32_t(addresses[i]));
  }
  r.phase = cursor;
  r.last = addresses.back();
  r.ok = true;
  return r;
}

int main() {
  std::mt19937_64 g(123);
  unsigned accepted = 0, fast = 0;
  constexpr uint32_t edges[] = {0x10000u, 0x7EFFFFFCu, 0xA0000000u,
      0xBFFFFFFCu, 0xC0000000u, 0xDFFFFFFCu, 0xE0000000u, 0xFFCFFFFCu};
  for (unsigned i = 0; i < 2000000; ++i) {
    uint64_t s = g(), d = g(), p = g();
    if (i % 4 == 0) {
      s = 0xA1000000u + (g() & 0xFFFFE);
      d = g() & 0x3FFFFFFFFull;
      p = g() & 0xFFFFFFFFFFull;
    } else if (i % 4 == 1) {
      s = (s & 0xFFFFFFFF00000000ull) | uint32_t(edges[(i / 4) % 8] - 128 + (g() & 0xFE));
      d = g() & 0x7FFFFFFFFull;
      p = g() & 0xFFFFFFFFull;
    } else if (i % 4 == 2) {
      s &= ~1ull;
      d = g() & 0x3FFFFFFFFull;
      p = (i % 8 == 2 ? 0x7FFFFFFF00000000ull : 0xFFFFFFFF00000000ull) + (g() & 0xFFFFFFFFull);
    }
    const Result ref = Reference(s, d, p);
    Result r{p};
    unsigned translations = 0;
    r.ok = TryGatherSamples8(s, d, r.phase, r.last, r.current.data(),
        r.next.data(), [&](uint32_t a) { return r.Read(a); },
        [&](uint32_t first) {
          ++translations;
          return [&, first](uint32_t a) {
            assert(a >= first && !(a & 1));
            return r.Read(first + ((a - first) / 2) * 2);
          };
        });
    assert(r == ref);
    assert(translations == unsigned(!(s & 1) && gta4::audio::GatherRunInRam(s, d, p)));
    if (!(s & 1) && gta4::audio::GatherRunInRam(s, d, p)) {
      assert(ref.ok);
      ++fast;
    }
    accepted += r.ok;
  }
  assert(fast > 400000 && accepted < 2000000 && accepted > fast);
  // Exercise the actual volatile, big-endian reader with real backing memory.
  std::array<uint16_t, 2048> words;
  for (auto& word : words) word = uint16_t(g());
  for (unsigned i = 0; i < 100000; ++i) {
    const uint64_t s = 0x10000u + (g() % 512) * 2;
    const uint64_t d = g() & 0x7FFFFFFFFull, p = g() & 0xFFFFFFFFFFull;
    auto read = [&](uint32_t a) {
      return __builtin_bswap16(static_cast<const volatile uint16_t*>(words.data())[(a - 0x10000u) / 2]);
    };
    Result a{p}, b{p};
    a.ok = TryGatherSamples8(s, d, a.phase, a.last, a.current.data(), a.next.data(), read);
    b.ok = TryGatherSamples8(s, d, b.phase, b.last, b.current.data(), b.next.data(), read,
        [&](uint32_t first) {
          const auto* start = static_cast<const volatile uint16_t*>(words.data()) + (first - 0x10000u) / 2;
          return [start, first](uint32_t address) { return __builtin_bswap16(start[(address - first) / 2]); };
        });
    assert(a == b);
  }
  std::puts("100000 volatile memory comparisons passed");
  std::printf("2000000 exact comparisons, %u accepted, %u fast-path\n", accepted, fast);
}
