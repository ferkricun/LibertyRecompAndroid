#pragma once

#include <bit>
#include <cstdint>

namespace rex::graphics::gta4_native::dirty_state_delta_internal {

inline uint64_t ReverseDirtyBits(uint64_t bits) {
#if defined(__clang__)
  return __builtin_bitreverse64(bits);
#else
  bits = ((bits & 0x5555555555555555ull) << 1) | ((bits >> 1) & 0x5555555555555555ull);
  bits = ((bits & 0x3333333333333333ull) << 2) | ((bits >> 2) & 0x3333333333333333ull);
  bits = ((bits & 0x0f0f0f0f0f0f0f0full) << 4) | ((bits >> 4) & 0x0f0f0f0f0f0f0f0full);
  bits = ((bits & 0x00ff00ff00ff00ffull) << 8) | ((bits >> 8) & 0x00ff00ff00ff00ffull);
  bits = ((bits & 0x0000ffff0000ffffull) << 16) | ((bits >> 16) & 0x0000ffff0000ffffull);
  return (bits << 32) | (bits >> 32);
#endif
}

// For a validated span in a component of at most 64 elements, map the
// transport word to its semantic bit positions. OR combines duplicate spans.
inline uint64_t CompactDirtySpan(uint64_t word, unsigned first_bit, unsigned count,
                                 unsigned first_element, bool reverse) {
  const uint64_t mask = count == 64 ? ~uint64_t{0} : (uint64_t{1} << count) - 1;
  uint64_t bits = (word >> first_bit) & mask;
  if (reverse) bits = ReverseDirtyBits(bits) >> (64 - count);
  return bits << first_element;
}

template <typename Emit>
inline void ForEachCompactDirtyRun(uint64_t bits, Emit&& emit) {
  uint32_t offset = 0;
  while (bits) {
    const unsigned gap = std::countr_zero(bits);
    bits >>= gap;
    const unsigned run = std::countr_one(bits);
    offset += gap;
    emit(offset, run);
    if (run == 64) break;
    bits >>= run;
    offset += run;
  }
}

}  // namespace rex::graphics::gta4_native::dirty_state_delta_internal
