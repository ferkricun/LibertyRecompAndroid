#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rex::graphics::texture_conversion::detail {

using BCColor = std::array<uint8_t, 4>;
using BCColors = std::array<BCColor, 4>;

inline BCColors MakeBCColors(const uint8_t* block, bool allow_three) {
  const uint32_t c0 = uint32_t(block[0]) | (uint32_t(block[1]) << 8);
  const uint32_t c1 = uint32_t(block[2]) | (uint32_t(block[3]) << 8);
  const auto expand = [](uint32_t c) -> BCColor {
    const uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return {uint8_t((r << 3) | (r >> 2)), uint8_t((g << 2) | (g >> 4)),
            uint8_t((b << 3) | (b >> 2)), 255};
  };
  BCColors p{expand(c0), expand(c1), {}, {}};
  if (c0 > c1 || !allow_three) {
    for (unsigned i = 0; i < 3; ++i) {
      p[2][i] = uint8_t((2 * uint32_t(p[0][i]) + p[1][i] + 1) / 3);
      p[3][i] = uint8_t((uint32_t(p[0][i]) + 2 * p[1][i] + 1) / 3);
    }
    p[2][3] = p[3][3] = 255;
  } else {
    for (unsigned i = 0; i < 3; ++i)
      p[2][i] = uint8_t((uint32_t(p[0][i]) + p[1][i]) / 2);
    p[2][3] = 255;
  }
  return p;
}

// Input has already been converted from guest endian to the original
// decoder's byte order. Pack four palette entries, not sixteen texels.
inline void DecodeBC1Packed16(const uint8_t* block, uint8_t* output, size_t pitch) {
  const auto colors = MakeBCColors(block, true);
  std::array<uint16_t, 4> packed;
  for (unsigned i = 0; i < 4; ++i) {
    const auto& c = colors[i];
    packed[i] = uint16_t((c[3] ? 0x8000u : 0u) | (uint32_t(c[0] >> 3) << 10) |
                         (uint32_t(c[1] >> 3) << 5) | uint32_t(c[2] >> 3));
  }
  for (unsigned y = 0; y < 4; ++y) {
    const unsigned s = block[4 + y];
    const std::array<uint16_t, 4> row{packed[s & 3], packed[(s >> 2) & 3],
                                     packed[(s >> 4) & 3], packed[s >> 6]};
    std::memcpy(output + y * pitch, row.data(), sizeof(row));
  }
}

}  // namespace rex::graphics::texture_conversion::detail
