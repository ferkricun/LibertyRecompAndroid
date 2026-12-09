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
}  // namespace rex::graphics::gta4_native
