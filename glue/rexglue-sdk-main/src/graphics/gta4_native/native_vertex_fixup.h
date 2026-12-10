#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rex::graphics::gta4_native {

// Dispatch once per declaration element, not once per vertex. Keep element
// order and the exact original source/destination dependencies for overlaps.
inline uint64_t ApplyNativeVertexFixup(uint8_t* destination, const uint8_t* source,
    size_t size, size_t first, uint32_t stride, uint32_t components16,
    uint32_t type, bool unsigned_color) {
  if (!stride || (!components16 && type != 0x1A2187 &&
                  (type != 0x182886 || !unsigned_color))) return 0;
  const size_t width = components16 ? size_t(components16) * 2 : 4;
  if (width > size || first > size - width) return 0;
  const size_t last = size - width;
  const auto walk = [&](auto fix) {
    uint64_t count = 0;
    for (size_t offset = first;; offset += stride) {
      fix(offset);
      ++count;
      if (stride > last - offset) break;
    }
    return count;
  };
  if (components16) {
    return walk([&](size_t offset) {
      for (uint32_t component = 0; component < components16; ++component) {
        uint16_t value;
        const size_t pos = offset + size_t(component) * 2;
        std::memcpy(&value, source + pos, sizeof(value));
        value = __builtin_bswap16(value);
        std::memcpy(destination + pos, &value, sizeof(value));
      }
    });
  }
  if (type == 0x1A2187) {
    return walk([&](size_t offset) {
      uint32_t value;
      std::memcpy(&value, destination + offset, sizeof(value));
      value = (value & 0x3FFFFFFF) | 0x40000000;
      std::memcpy(destination + offset, &value, sizeof(value));
    });
  }
  return walk([&](size_t offset) {
    std::swap(destination[offset], destination[offset + 2]);
  });
}

}  // namespace rex::graphics::gta4_native
