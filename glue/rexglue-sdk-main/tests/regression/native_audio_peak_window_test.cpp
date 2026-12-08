#include "gta4_audio_peak_window.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <random>
using namespace gta4::audio;

static uint32_t Reference(const std::array<uint32_t, 276>& x, unsigned i) {
  double peak = std::fabs(double(std::bit_cast<float>(x[20+i])));
  for (unsigned j = i; j < i+20; ++j) {
    double v = std::fabs(double(std::bit_cast<float>(x[j])));
    peak = double(float(peak - v)) >= 0.0 ? peak : v;
  }
  return std::bit_cast<uint32_t>(float(peak));
}
int main() {
  std::mt19937 rng(0x82934F00u);
  PeakWindow peaks;
  std::array<uint32_t, 276> input;
  const auto build = [&] {
    return BuildPeakWindow(peaks, [&](unsigned i) { return input[i]; },
                          [&](unsigned i) { return input[20+i]; });
  };
  for (unsigned trial = 0; trial < 10000; ++trial) {
    for (unsigned i = 0; i < input.size(); ++i) {
      uint32_t v = 0;
      switch (trial % 6) {
        case 0: v = 0x10000000u + rng() % 0x6F800000u; break;
        case 1: v = 0x3F000000u + i; break;
        case 2: v = 0x3F000000u - i; break;
        case 3: v = i % 21 == 0 ? 0x3F800000u : 0; break;
        case 4: v = 0x10000000u + rng() % 4; break;
        case 5: v = 0x7F7FFFFFu - rng() % 4; break;
      }
      input[i] = v | (rng() & 0x80000000u);
    }
    assert(build());
    for (unsigned i = 0; i < peaks.size(); ++i) assert(peaks[i] == Reference(input, i));
  }
  for (uint32_t bad : {1u, 0x80000001u, 0x0FFFFFFFu, 0x7F800000u, 0x7FC00000u, 0xFF800000u}) {
    // Reject every possible input position, including the partial final
    // block, before publishing any output or reading later sample words.
    for (unsigned at = 0; at < kPeakHistory + kPeakFastSamples; ++at) {
      input.fill(0); input[at] = bad;
      peaks.fill(0x12345678u);
      unsigned reads = 0;
      const bool ok = BuildPeakWindow(peaks,
          [&](unsigned i) { assert(reads++ == i); return input[i]; },
          [&](unsigned i) { assert(reads++ == kPeakHistory + i); return input[kPeakHistory+i]; });
      assert(!ok && reads == at+1);
      assert(std::all_of(peaks.begin(), peaks.end(), [](uint32_t v) {return v == 0x12345678u;}));
    }
  }
  assert(PeakAddressDomain(0x100000, 0x10000C, 0x200000, 0x831CC480, 0));
  assert(PeakAddressDomain(0x100000, 0x10019C, 0x200000, 0x831CC480, 100));
  assert(!PeakAddressDomain(0x100000, 0x10000C, 0x831CC480, 0x831CC480, 0));
  assert(!PeakAddressDomain(0x100000, 0x10000C, 0xA0000000, 0x831CC480, 0));
  assert(!PeakAddressDomain(0x100000, 0x10000C, 0x7EFFFFFC, 0x831CC480, 0));
  assert(!PeakAddressDomain(0x100000, 0x10000C, 0x200000, 0x831CC480, 20));
}
