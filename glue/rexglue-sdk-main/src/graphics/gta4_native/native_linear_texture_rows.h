#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace rex::graphics::gta4_native {

// Ordinary linear, equal-size blocks only. A row-wide endian conversion
// is equivalent to separate blocks if each block contains whole swap units.
// Validate all arithmetic before touching either buffer; unsupported layouts
// retain the original block loop.
template <typename Copy>
bool TryCopyLinearTextureRows(uint8_t* destination, size_t destination_size,
                              const uint8_t* source, uint32_t width, uint32_t height,
                              uint32_t depth, uint32_t source_x, uint32_t source_y,
                              uint32_t source_pitch, uint32_t source_height,
                              uint32_t destination_pitch, uint32_t destination_height,
                              uint32_t block_bytes, uint32_t swap_unit, Copy copy) {
  constexpr uint32_t kMaxDimension = 65536;
  if (!width || !height || !depth || !block_bytes || block_bytes > 16 ||
      !swap_unit || block_bytes % swap_unit || width > kMaxDimension ||
      height > kMaxDimension || depth > kMaxDimension ||
      source_pitch > kMaxDimension || source_height > kMaxDimension ||
      destination_pitch > kMaxDimension || destination_height > kMaxDimension ||
      source_x > source_pitch || width > source_pitch - source_x ||
      source_y > source_height || height > source_height - source_y ||
      width > destination_pitch || height > destination_height) return false;
  const uint64_t source_slice = uint64_t(source_pitch) * source_height * block_bytes;
  const uint64_t destination_slice = uint64_t(destination_pitch) * destination_height * block_bytes;
  const uint64_t source_row = uint64_t(source_pitch) * block_bytes;
  const uint64_t destination_row = uint64_t(destination_pitch) * block_bytes;
  const uint64_t row_bytes = uint64_t(width) * block_bytes;
  const uint64_t source_start = uint64_t(source_y) * source_row + uint64_t(source_x) * block_bytes;
  const uint64_t source_end = source_start + uint64_t(depth - 1) * source_slice +
                              uint64_t(height - 1) * source_row + row_bytes;
  const uint64_t destination_end = uint64_t(depth - 1) * destination_slice +
                                   uint64_t(height - 1) * destination_row + row_bytes;
  // The original linear source offset is a signed 32-bit byte offset.
  if (source_end > uint64_t(std::numeric_limits<int32_t>::max()) + 1 ||
      destination_end > destination_size) return false;
  for (uint32_t z = 0; z < depth; ++z) {
    for (uint32_t y = 0; y < height; ++y) {
      copy(destination + size_t(z * destination_slice + y * destination_row),
           source + size_t(source_start + z * source_slice + y * source_row),
           size_t(row_bytes));
    }
  }
  return true;
}

}  // namespace rex::graphics::gta4_native
