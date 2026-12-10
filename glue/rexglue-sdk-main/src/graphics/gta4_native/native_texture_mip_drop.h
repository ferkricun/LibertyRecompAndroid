#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>

namespace rex::graphics::gta4_native {
// Only conventional power-of-two 2D asset chains. Guest layout and fetch
// stay unchanged; these values select the first captured guest mip.
inline uint32_t SelectNativeTextureMipDrop(uint32_t requested, uint32_t width,
    uint32_t height, uint32_t min_mip, uint32_t max_mip, bool eligible) {
  if (!requested || !eligible || min_mip != 0 || max_mip < 2 ||
      !std::has_single_bit(width) || !std::has_single_bit(height) ||
      std::min(width, height) < 256 || std::max(width, height) < 512 ||
      max_mip >= uint32_t(std::bit_width(std::max(width, height)))) return 0;
  const uint32_t by_extent = std::bit_width(std::min(width, height)) - 8;
  return std::min({requested, 2u, by_extent, max_mip - 1});
}
inline uint32_t RebaseNativeTextureMip(uint32_t guest_mip, uint32_t drop) {
  return guest_mip > drop ? guest_mip - drop : 0;
}
}  // namespace rex::graphics::gta4_native
