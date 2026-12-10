#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace rex::graphics::gta4_native {
// The caller excludes tiled, byte-swapped and format-converting textures.
// Only a fully contiguous, padding-free span is equivalent to appending the
// source bytes directly. Other layouts retain the zero-filled row/block path.
inline bool TryAppendContiguousLinearTexture(
    std::vector<uint8_t>& payload, size_t offset, size_t bytes,
    const uint8_t* source, uint32_t width, uint32_t height, uint32_t depth,
    uint32_t source_x, uint32_t source_y, uint32_t source_pitch,
    uint32_t source_height, uint32_t destination_pitch,
    uint32_t destination_height, uint32_t block_bytes) {
  constexpr uint32_t kMaxDimension = 65536;
  if (!source || !width || !height || !depth || !block_bytes || block_bytes > 16 ||
      width > kMaxDimension || height > kMaxDimension || depth > kMaxDimension ||
      source_x || source_y || source_pitch != width || source_height != height ||
      destination_pitch != width || destination_height != height ||
      offset != payload.size() || bytes > payload.max_size() - offset) return false;
  const uint64_t span = uint64_t(width) * height * depth * block_bytes;
  if (span != bytes || span > uint64_t(std::numeric_limits<int32_t>::max()) + 1)
    return false;
  payload.insert(payload.end(), source, source + bytes);
  return true;
}

// The caller excludes tiled, byte-swapped and format-converting textures.
// A packed destination can also be appended from validated padded rows.
// Destination padding retains the old zero-fill.
inline bool TryAppendLinearTexture(
    std::vector<uint8_t>& payload, size_t offset, size_t bytes,
    const uint8_t* source, uint32_t width, uint32_t height, uint32_t depth,
    uint32_t source_x, uint32_t source_y, uint32_t source_pitch,
    uint32_t source_height, uint32_t destination_pitch,
    uint32_t destination_height, uint32_t block_bytes) {
  constexpr uint32_t kMaxDimension = 65536;
  if (!source || !width || !height || !depth || !block_bytes || block_bytes > 16 ||
      width > kMaxDimension || height > kMaxDimension || depth > kMaxDimension ||
      destination_pitch != width || destination_height != height ||
      offset != payload.size() || bytes > payload.max_size() - offset) return false;
  const uint64_t span = uint64_t(width) * height * depth * block_bytes;
  if (span != bytes || span > uint64_t(std::numeric_limits<int32_t>::max()) + 1)
    return false;
  if (!source_x && !source_y && source_pitch == width && source_height == height) {
    payload.insert(payload.end(), source, source + bytes);
    return true;
  }
  if (source_pitch > kMaxDimension || source_height > kMaxDimension ||
      source_x > source_pitch || width > source_pitch - source_x ||
      source_y > source_height || height > source_height - source_y) return false;
  const uint64_t row = uint64_t(source_pitch) * block_bytes;
  const uint64_t slice = row * source_height;
  const uint64_t row_bytes = uint64_t(width) * block_bytes;
  const uint64_t start = uint64_t(source_y) * row + uint64_t(source_x) * block_bytes;
  const uint64_t end = start + uint64_t(depth - 1) * slice +
                       uint64_t(height - 1) * row + row_bytes;
  if (end > uint64_t(std::numeric_limits<int32_t>::max()) + 1) return false;
  // Avoid the insert-per-row overhead for small copy units.
  if (row_bytes * (source_pitch == width ? height : 1) < 256) return false;
  // Never repeatedly reserve exact mip-chain growth: retain normal vector
  // growth when an already populated payload would need more capacity.
  if (offset && offset + bytes > payload.capacity()) return false;
  payload.reserve(offset + bytes);
  for (uint32_t z = 0; z < depth; ++z) {
    const uint8_t* src = source + size_t(start + z * slice);
    if (source_pitch == width) {
      payload.insert(payload.end(), src, src + size_t(row_bytes * height));
    } else {
      for (uint32_t y = 0; y < height; ++y) {
        const uint8_t* line = src + size_t(y * row);
        payload.insert(payload.end(), line, line + size_t(row_bytes));
      }
    }
  }
  return true;
}
}  // namespace rex::graphics::gta4_native
