#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace rex::graphics::gta4_native {
// Recorder-owned value cache. The producer publishes a new revision whenever
// registration/removal can change a surface's physical extent. Never cache a
// registry pointer: the producer may rehash or erase records concurrently.
struct NativeSurfaceExtent {
  uint32_t width = 0;
  uint32_t height = 0;
  constexpr bool operator==(const NativeSurfaceExtent&) const = default;
};
struct NativeSurfaceExtentSnapshot {
  uint64_t revision;
  NativeSurfaceExtent extent;
};
class NativeSurfaceExtentCache {
 public:
  template <typename Load>
  NativeSurfaceExtent Get(uint64_t revision, uint32_t handle, uint32_t width,
                          uint32_t height, Load&& load) {
    auto& slot = slots_[((handle >> 4) ^ (handle >> 12) ^ (handle >> 20)) & (slots_.size()-1)];
    if (revision != 0 && revision != std::numeric_limits<uint64_t>::max() &&
        slot.revision == revision && slot.handle == handle &&
        slot.width == width && slot.height == height) {
      return slot.extent;
    }
    // The loader reads both the registry value and its revision under the
    // same registry lock. A mutation after unlock invalidates this entry.
    const auto snapshot = load();
    slot = {snapshot.revision, handle, width, height, snapshot.extent};
    return snapshot.extent;
  }
 private:
  struct Slot {
    uint64_t revision = 0;
    uint32_t handle = 0, width = 0, height = 0;
    NativeSurfaceExtent extent{};
  };
  std::array<Slot, 64> slots_{};
};
}  // namespace rex::graphics::gta4_native
