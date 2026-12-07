#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rex::graphics::gta4_native {
// The input and output spans are disjoint in both renderer callers. Split
// element widths and omit trace-only branches so the compiler can vectorize.
template <uint32_t Mask>
inline void CopyNativeIndicesWithoutTrace(uint8_t* destination, const uint8_t* source,
                                          size_t size, bool index32) {
  size_t offset = 0;
  if (index32) {
    const size_t end = size & ~size_t(3);
    for (; offset < end; offset += 4) {
      uint32_t value;
      std::memcpy(&value, source + offset, sizeof(value));
      value = __builtin_bswap32(value) & Mask;
      std::memcpy(destination + offset, &value, sizeof(value));
    }
  } else {
    const size_t end = size & ~size_t(1);
    for (; offset < end; offset += 2) {
      uint16_t value;
      std::memcpy(&value, source + offset, sizeof(value));
      value = __builtin_bswap16(value);
      std::memcpy(destination + offset, &value, sizeof(value));
    }
  }
  if (offset != size) std::memcpy(destination + offset, source + offset, size - offset);
}
}  // namespace rex::graphics::gta4_native
