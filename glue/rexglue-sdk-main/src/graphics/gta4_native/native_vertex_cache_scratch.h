#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace rex::graphics::gta4_native {
struct NativeVertexCacheScratch {
  std::vector<uint32_t> triangle_offsets, adjacency, remaining;
  std::vector<int8_t> cache_position;
  std::vector<float> vertex_score, triangle_score;
  std::vector<uint8_t> emitted;

  size_t RetainedBytes() const noexcept {
    return (triangle_offsets.capacity() + adjacency.capacity() + remaining.capacity()) *
               sizeof(uint32_t) + cache_position.capacity() * sizeof(int8_t) +
           (vertex_score.capacity() + triangle_score.capacity()) * sizeof(float) +
           emitted.capacity() * sizeof(uint8_t);
  }
  void TrimIfOversized(size_t limit = 8 * 1024 * 1024) {
    if (RetainedBytes() > limit) *this = NativeVertexCacheScratch{};
  }
};
}  // namespace rex::graphics::gta4_native
