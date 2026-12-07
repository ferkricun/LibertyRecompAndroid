#pragma once

#include <array>
#include <cstdint>
#include <limits>

namespace rex::graphics::gta4_native {

// At 4/8/16 bytes per block the macro-tile contribution is a multiple
// of 512 before the final bit permutation, so it is independent of
// the local 32x32 address. Smaller blocks retain the generic path.
constexpr uint32_t NativeTiledLocalOffset(uint32_t x, uint32_t y, uint32_t log2) {
  const uint32_t micro = ((x & 7) + ((y & 14) << 2)) << log2;
  const uint32_t offset = ((micro & ~15u) << 1) + (micro & 15) + ((y & 1) << 4);
  return ((offset & ~511u) << 3) + ((y & 16) << 7) + ((offset & 448) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 63);
}

inline constexpr auto kNativeTiled2DLocalOffsets = [] {
  std::array<std::array<std::array<uint16_t, 32>, 32>, 3> result{};
  for (uint32_t log2 = 2; log2 <= 4; ++log2)
    for (uint32_t y = 0; y < 32; ++y)
      for (uint32_t x = 0; x < 32; ++x)
        result[log2 - 2][y][x] = uint16_t(NativeTiledLocalOffset(x, y, log2));
  return result;
}();

class NativeTiled2DRow {
 public:
  // Validate all coordinates in the row before allowing the unsigned fast
  // path. Use the original implementation for other or oversized layouts.
  NativeTiled2DRow(uint32_t first_x, uint32_t width, uint32_t y,
                   uint32_t pitch, uint32_t log2) {
    if (log2 < 2 || log2 > 4 || !width || !pitch ||
        uint64_t(first_x) + width > uint64_t(INT32_MAX) + 1 || y > INT32_MAX ||
        pitch > UINT32_MAX - 31) return;
    const uint64_t pitch_tiles = (uint64_t(pitch) + 31) >> 5;
    const uint64_t row_tile = uint64_t(y >> 5) * pitch_tiles;
    const uint64_t last_tile = row_tile + ((uint64_t(first_x) + width - 1) >> 5);
    tile_shift_ = log2 + 10;
    // Avoid overflow in both the generic signed offset and the fast path.
    if (last_tile >= (uint64_t(INT32_MAX) + 1) >> tile_shift_) return;
    base_ = uint32_t(row_tile << tile_shift_);
    local_ = kNativeTiled2DLocalOffsets[log2 - 2][y & 31].data();
  }
  bool valid() const { return local_ != nullptr; }
  // Caller uses only the x range validated by the constructor.
  int32_t Offset(uint32_t x) const {
    return int32_t(base_ + ((x >> 5) << tile_shift_) + local_[x & 31]);
  }

 private:
  const uint16_t* local_ = nullptr;
  uint32_t base_ = 0;
  uint32_t tile_shift_ = 0;
};

}  // namespace rex::graphics::gta4_native
