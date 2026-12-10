#pragma once
#include <cassert>
#include <vector>

namespace rex::graphics::gta4_native {

// Vertex callers consume only the Vulkan buffer and offset. The per-frame
// upload map must never retain a CPU pointer into a discarded conversion.
// The caller has already completed the synchronous copy into mapped Vulkan
// memory or staging storage when persistent_upload is true.
template <typename Conversion, typename Allocation, typename OnDiscard>
void FinishNativeVertexUpload(std::vector<Conversion>& conversions,
                              const Conversion* selected,
                              Allocation& allocation, bool persistent_upload,
                              OnDiscard on_discard) {
  allocation.host_data = nullptr;
  if (!persistent_upload || !selected) return;
  for (auto it = conversions.begin(); it != conversions.end(); ++it) {
    if (&*it != selected) continue;
    on_discard(*it);
    conversions.erase(it);
    return;
  }
  assert(false && "selected vertex conversion must belong to its owner");
}

}  // namespace rex::graphics::gta4_native
