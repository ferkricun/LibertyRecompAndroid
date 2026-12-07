#pragma once
#include <cstdint>

namespace rex::graphics::gta4_native {
// The map records last use across frames; this epoch only deduplicates
// identical updates within one scan, even if submitted_frame repeats.
class NativeTextureInputScanEpoch {
 public:
  uint64_t Begin() noexcept {
    if (epoch_ == UINT64_MAX) return 0;  // Never reuse an old stamp.
    return ++epoch_;
  }
 private:
  uint64_t epoch_ = 0;
};

// Resource is an immutable texture generation, retained by the command.
// Its memo is recorder-owned, like the map; no cross-thread reads/writes.
// Mark the packed source independently: a resource can first appear as
// someone else's packed source and later as a direct texture input.
template <typename Resource, typename Write>
inline void MarkNativeTextureInput(const Resource* resource, uint64_t epoch, Write&& write) {
  if (!resource) return;
  if (epoch && resource->recorder_input_scan_epoch == epoch) return;
  write(resource->generation);
  if (epoch) resource->recorder_input_scan_epoch = epoch;
}
}  // namespace rex::graphics::gta4_native
