#pragma once

#include <array>
#include <cstdint>
#include <limits>

namespace rex::graphics::gta4_native {

// For at least two bytes per block, the macro contribution to offset2 is
// 512-byte aligned and survives the final permutation as a linear tile base.
// The remaining bits depend only on x%32, y%8, z%4 and offset_outer.
constexpr uint32_t NativeTiled3DLocalOffset(uint32_t x, uint32_t y, uint32_t z,
                                            uint32_t outer, uint32_t log2) {
  const uint32_t micro = ((x & 7) + ((y & 6) << 2)) << log2;
  const uint32_t offset1 = outer + ((((x >> 3) + (outer << 1)) & 3) << 1);
  const uint32_t offset2 = ((micro & ~15u) << 1) + (micro & 15) +
                           (z << (log2 + 6)) + ((y & 1) << 4);
  return (((offset1 & 1) << 3) + ((offset2 >> 6) & 7)) * 256 +
         ((offset1 & ~1u) << 5) + ((offset2 & ~511u) << 3) + (offset2 & 63);
}

inline constexpr auto kNativeTiled3DLocalOffsets = [] {
  std::array<std::array<std::array<std::array<std::array<uint16_t, 32>, 8>, 4>, 2>, 4> result{};
  for (uint32_t log2 = 1; log2 <= 4; ++log2)
    for (uint32_t outer = 0; outer < 2; ++outer)
      for (uint32_t z = 0; z < 4; ++z)
        for (uint32_t y = 0; y < 8; ++y)
          for (uint32_t x = 0; x < 32; ++x)
            result[log2 - 1][outer][z][y][x] =
                uint16_t(NativeTiled3DLocalOffset(x, y, z, outer, log2));
  return result;
}();

class NativeTiled3DRow {
 public:
  NativeTiled3DRow(uint32_t first_x, uint32_t width, uint32_t y, uint32_t z,
                   uint32_t pitch, uint32_t height, uint32_t log2) {
    if (log2 < 1 || log2 > 4 || !width || !pitch || !height ||
        uint64_t(first_x) + width > uint64_t(INT32_MAX) + 1 ||
        y > INT32_MAX || z > INT32_MAX || pitch > UINT32_MAX - 31 ||
        height > UINT32_MAX - 31) return;
    const uint64_t pitch_tiles = (uint64_t(pitch) + 31) >> 5;
    const uint64_t height_rows = ((uint64_t(height) + 31) >> 5) * 2;
    const uint64_t row_units = (y >> 4) + uint64_t(z >> 2) * height_rows;
    tile_shift_ = log2 + 11;
    const uint64_t limit = (uint64_t(INT32_MAX) + 1) >> tile_shift_;
    if (row_units > (limit - 1) / pitch_tiles) return;
    const uint64_t row_tile = row_units * pitch_tiles;
    if (row_tile + ((uint64_t(first_x) + width - 1) >> 5) >= limit) return;
    base_ = uint32_t(row_tile << tile_shift_);
    const uint32_t outer = ((y >> 3) + (z >> 2)) & 1;
    local_ = kNativeTiled3DLocalOffsets[log2 - 1][outer][z & 3][y & 7].data();
  }
  bool valid() const { return local_ != nullptr; }
  int32_t Offset(uint32_t x) const {
    return int32_t(base_ + ((x >> 5) << tile_shift_) + local_[x & 31]);
  }

 private:
  const uint16_t* local_ = nullptr;
  uint32_t base_ = 0;
  uint32_t tile_shift_ = 0;
};

}  // namespace rex::graphics::gta4_native
