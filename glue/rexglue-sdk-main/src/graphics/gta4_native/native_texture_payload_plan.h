#pragma once
#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Accumulate equally sized array layers without walking them. Each layer
// starts at the next aligned offset, including the first one. On failure
// leave the caller's total unchanged so the original capture can proceed.
inline bool TryAccumulateTexturePayload(size_t& total, size_t bytes,
                                        size_t layers, size_t alignment,
                                        size_t limit) noexcept {
  if (!bytes || !layers || !alignment || (alignment & (alignment - 1)) ||
      total > limit || bytes > limit) return false;
  const size_t mask = alignment - 1;
  const size_t padding = (size_t(0) - total) & mask;
  if (padding > limit - total) return false;
  const size_t start = total + padding;
  if (bytes > limit - start) return false;
  size_t end = start + bytes;
  if (layers > 1) {
    const size_t layer_padding = (size_t(0) - bytes) & mask;
    if (layer_padding > limit - bytes) return false;
    const size_t stride = bytes + layer_padding;
    if (layers - 1 > (limit - end) / stride) return false;
    end += (layers - 1) * stride;
  }
  total = end;
  return true;
}

}  // namespace rex::graphics::gta4_native
