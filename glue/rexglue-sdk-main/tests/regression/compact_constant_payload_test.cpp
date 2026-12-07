#include "compact_constant_payload.h"

#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using namespace rex::graphics::gta4_native;

struct Range {
  uint32_t destination_offset, payload_offset, byte_count;
  bool operator==(const Range&) const = default;
};
struct Delta {
  std::vector<Range> ranges;
  std::vector<uint8_t> payload;
  bool complete_snapshot = false;
};

// Independent reference: inspect transport bits in guest order and coalesce
// individual 64-byte groups. Ignore the low eight bits of the pixel mask.
static void Reference(std::span<const uint8_t> source, uint64_t transport,
                      Delta& delta) {
  delta.ranges.clear();
  delta.payload.clear();
  delta.complete_snapshot = false;
  for (uint32_t i = 0; i < source.size() / 64; ++i) {
    if (!(transport & (uint64_t{1} << (63 - i)))) continue;
    const uint32_t offset = i * 64;
    if (!delta.ranges.empty() && delta.ranges.back().destination_offset +
        delta.ranges.back().byte_count == offset) {
      delta.ranges.back().byte_count += 64;
    } else {
      delta.ranges.push_back({offset, static_cast<uint32_t>(delta.payload.size()), 64});
    }
    delta.payload.insert(delta.payload.end(), source.begin() + offset,
                         source.begin() + offset + 64);
  }
}

int main() {
  std::mt19937_64 rng(93741);
  std::array<uint8_t, 4096> source;
  Delta a, b;
  for (uint32_t trial = 0; trial < 100000; ++trial) {
    for (auto& byte : source) byte = static_cast<uint8_t>(rng());
    uint64_t word = rng();
    switch (trial % 5) {
      case 0: word = 0; break;
      case 1: word = UINT64_MAX; break;
      case 2: word = uint64_t{1} << (rng() % 64); break;
      case 3: word &= rng() & rng(); break;
      default: break;
    }
    for (uint32_t groups : {56u, 64u}) {
      auto bank = std::span<const uint8_t>(source).first(groups * 64);
      const uint64_t mask = dirty_state_delta_internal::CompactDirtySpan(
          word, 64 - groups, groups, 0, true);
      Reference(bank, word, a);
      b.complete_snapshot = true;
      assert(CaptureCompactConstantPayload(bank, mask, 64, b));
      assert(a.ranges == b.ranges && a.payload == b.payload && !b.complete_snapshot);
    }
  }
  assert(!CaptureCompactConstantPayload(std::span<const uint8_t>(source).first(3584),
                                        uint64_t{1} << 56, 64, b));
  assert(b.ranges.empty() && b.payload.empty());
  assert(!CaptureCompactConstantPayload(std::span<const uint8_t>(source), 1, 0, b));
  assert(!CaptureCompactConstantPayload(std::span<const uint8_t>(), 1, 64, b));
  assert(CaptureCompactConstantPayload(std::span<const uint8_t>(), 0, 64, b));
  std::puts("200000 bank captures: exact range and byte equivalence; invalid masks rejected");
}
