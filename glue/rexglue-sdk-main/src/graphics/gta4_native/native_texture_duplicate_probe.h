#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <span>

namespace rex::graphics::gta4_native {
struct NativeTexturePayloadView {
  uint64_t hash;
  const uint8_t* data;
  size_t size;
};
struct NativeTextureDuplicateStats {
  size_t unique_storage = 0;
  uint64_t sampled_bytes = 0;
  size_t duplicate_count = 0;
  uint64_t duplicate_bytes = 0;
  uint64_t compared_bytes = 0;
  size_t skipped_budget = 0;
};
// Diagnostic only. Compare one representative per (hash,size) group;
// collisions can hide savings, never create false duplicates. Count each
// underlying allocation once. Callers retain immutable storage throughout.
inline NativeTextureDuplicateStats ProbeNativeTextureDuplicates(
    std::span<NativeTexturePayloadView> views, uint64_t comparison_budget) {
  NativeTextureDuplicateStats stats;
  std::sort(views.begin(), views.end(), [](const auto& a, const auto& b) {
    if (a.hash != b.hash) return a.hash < b.hash;
    if (a.size != b.size) return a.size < b.size;
    return std::less<const uint8_t*>{}(a.data, b.data);
  });
  const NativeTexturePayloadView* first = nullptr;
  const NativeTexturePayloadView* previous = nullptr;
  for (const auto& view : views) {
    if (!view.data || !view.size) continue;
    if (!first || first->hash != view.hash || first->size != view.size) {
      first = &view;
      previous = nullptr;
    }
    if (previous && previous->data == view.data) continue;
    previous = &view;
    ++stats.unique_storage;
    stats.sampled_bytes += view.size;
    if (&view == first) continue;
    if (view.size > comparison_budget - stats.compared_bytes) {
      ++stats.skipped_budget;
      continue;
    }
    stats.compared_bytes += view.size;
    if (std::memcmp(first->data, view.data, view.size) == 0) {
      ++stats.duplicate_count;
      stats.duplicate_bytes += view.size;
    }
  }
  return stats;
}
}  // namespace rex::graphics::gta4_native
