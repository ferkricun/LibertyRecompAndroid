#include "gta4_audio_sample_gather.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <random>
#include <vector>

using gta4::audio::TryGatherSamples8;
using gta4::audio::GatherPairInRam;

// Byte-exact model of the reviewed LVLX mask and VS LDOI (alignr 14).
// Unlike the fast path, it reconstructs the full 16-byte LVLX result.
static void OriginalLane(std::array<uint8_t, 16>& reg, uint32_t address,
                         const std::array<uint8_t, 4096>& memory) {
  std::array<uint8_t, 16> lv{};
  const auto aligned = address & ~15u;
  const unsigned offset = address & 15u;
  for (unsigned lane = offset; lane < 16; ++lane)
    lv[lane] = memory[(aligned + 15 - lane + offset) & 4095u];
  std::memmove(reg.data() + 2, reg.data(), 14);
  reg[0] = lv[14];
  reg[1] = lv[15];
}
int main() {
  std::mt19937_64 rng(8210310);
  std::array<uint8_t, 4096> memory;
  for (auto& x : memory) x = uint8_t(rng());
  unsigned accepted = 0, rejected = 0;
  for (unsigned trial = 0; trial < 100000; ++trial) {
    const uint64_t source = trial % 3 == 0 ? rng() :
        uint64_t(0xA1000000u + (rng() & 0xFFFFEu));
    uint64_t phase = trial % 3 == 0 ? rng() : rng() & 0x000000FF'FFFFFFFFull;
    const uint64_t step = trial % 3 == 0 ? rng() : rng() & 0x00000003'FFFFFFFFull;
    uint64_t reference_phase = phase, last = 0xDEADBEEF, reference_last = last;
    std::array<uint16_t, 8> current, next;
    current.fill(0xABCD); next.fill(0x4321);
    std::array<uint8_t, 16> old_current, old_next;
    old_current.fill(0xAB); old_next.fill(0xCD);
    std::vector<uint32_t> expected_reads, reads;
    bool valid = !(source & 1u);
    for (unsigned i = 0; i < 8; ++i) {
      reference_last = source + uint32_t(uint32_t(reference_phase >> 32) << 1);
      reference_phase += step;
      uint32_t address = uint32_t(reference_last);
      valid &= GatherPairInRam(address);
      expected_reads.push_back(address + 2); expected_reads.push_back(address);
      OriginalLane(old_next, address + 2, memory);
      OriginalLane(old_current, address, memory);
    }
    const auto old_phase = phase;
    bool ok = TryGatherSamples8(source, step, phase, last, current.data(), next.data(),
        [&](uint32_t a) {
          reads.push_back(a);
          return uint16_t(uint16_t(memory[a & 4095u]) << 8 | memory[(a+1) & 4095u]);
        });
    assert(ok == valid);
    if (ok) {
      ++accepted;
      assert(phase == reference_phase && last == reference_last && reads == expected_reads);
      assert(std::memcmp(current.data(), old_current.data(), 16) == 0);
      assert(std::memcmp(next.data(), old_next.data(), 16) == 0);
    } else {
      ++rejected;
      assert(phase == old_phase && last == 0xDEADBEEF && reads.empty());
      assert(std::all_of(current.begin(), current.end(), [](auto v){return v == 0xABCD;}));
      assert(std::all_of(next.begin(), next.end(), [](auto v){return v == 0x4321;}));
    }
  }
  assert(accepted > 50000 && rejected > 10000);
  assert(GatherPairInRam(0xBFFFFFFC));
  assert(!GatherPairInRam(0xBFFFFFFE));
  assert(!GatherPairInRam(0x7F000000));
  assert(!GatherPairInRam(0xFFFFFFFF));
  assert(!GatherPairInRam(0x10001));
}
