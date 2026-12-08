#pragma once
#include <array>
#include <bit>
#include <cstdint>

namespace gta4::audio {
constexpr unsigned kPeakHistory = 20;
constexpr unsigned kPeakFastSamples = 255;
using PeakWindow = std::array<uint32_t, kPeakFastSamples>;

// Keep exceptional FP inputs on the generated path. A positive normal
// magnitude >= 2^-95 has a nonzero, normal subtraction from any distinct
// allowed magnitude; integer magnitude order then exactly matches fsubs/fsel.
inline bool PeakMagnitude(uint32_t bits, uint32_t& magnitude) noexcept {
  magnitude = bits & 0x7FFFFFFFu;
  return magnitude == 0 || (magnitude >= 0x10000000u && magnitude < 0x7F800000u);
}

// History is oldest to newest. The original scans the current sample and
// its preceding 20 samples; finite magnitudes have identical max semantics
// regardless of scan order. The last sample stays in the original loop.
template <typename ReadHistory, typename ReadSample>
bool BuildPeakWindow(PeakWindow& peaks, ReadHistory history, ReadSample sample) {
  constexpr unsigned count = kPeakHistory + kPeakFastSamples;
  std::array<uint32_t, count> magnitudes;
  for (unsigned i = 0; i < kPeakHistory; ++i)
    if (!PeakMagnitude(history(i), magnitudes[i])) return false;
  for (unsigned i = 0; i < kPeakFastSamples; ++i)
    if (!PeakMagnitude(sample(i), magnitudes[kPeakHistory + i])) return false;
  // Partition into blocks of one window (21 samples). Each window is
  // either one whole block or a suffix of one and a prefix of the next.
  // A fixed scan avoids the deque's data-dependent branches and indices.
  constexpr unsigned window = kPeakHistory + 1;
  // Finish each block while its suffix values are hot; the next block's
  // prefix uses the immutable magnitudes, not a second full-size array.
  for (unsigned base = 0; base < kPeakFastSamples; base += window) {
    std::array<uint32_t, window> suffix;
    uint32_t high = magnitudes[base + window - 1];
    suffix[window - 1] = high;
    for (unsigned i = window - 1; i > 0; --i) {
      high = high > magnitudes[base + i - 1] ? high : magnitudes[base + i - 1];
      suffix[i - 1] = high;
    }
    peaks[base] = suffix[0];
    high = 0;
    for (unsigned i = 1; i < window && base + i < kPeakFastSamples; ++i) {
      const uint32_t next = magnitudes[base + window + i - 1];
      high = high > next ? high : next;
      peaks[base + i] = high > suffix[i] ? high : suffix[i];
    }
  }
  return true;
}

inline bool PeakRamRange(uint32_t start, uint32_t bytes) noexcept {
  if (start & 3u) return false;
  const uint64_t end = uint64_t(start) + bytes;
  return (start >= 0x10000u && end <= 0x7F000000ull) ||
         (start >= 0x82000000u && end <= 0x84000000ull);
}
inline bool PeakDisjoint(uint32_t a, uint32_t an, uint32_t b, uint32_t bn) noexcept {
  return uint64_t(a) + an <= b || uint64_t(b) + bn <= a;
}
// Limit the specialization to ordinary virtual allocations and the title's
// reviewed scratch region. Do not speculate across physical aliases, MMIO,
// guest pointer wrap, or an unexpected channel layout.
inline bool PeakAddressDomain(uint32_t object, uint32_t history, uint32_t input,
                              uint32_t scratch, uint32_t channel_offset) noexcept {
  return channel_offset <= 100 && channel_offset % 20 == 0 &&
      uint64_t(history) == uint64_t(object) + 12 + 4 * channel_offset &&
      scratch == 0x831CC480u && PeakRamRange(object, 659) &&
      PeakRamRange(history, 80) && PeakRamRange(input, 1024) &&
      PeakRamRange(scratch, 1024) &&
      PeakDisjoint(object, 659, scratch, 1024) &&
      PeakDisjoint(input, 1024, scratch, 1024);
}
}  // namespace gta4::audio
