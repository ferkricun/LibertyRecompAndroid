#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>

namespace rex::ui::vulkan {

// Device-owned, bounded cache of successful ordinary image-format queries.
// Dimensions, mip levels, layers and samples are checked by the caller.
// No negative caching: transient driver failures must remain retryable.
using ImageFormatQueryKey = std::array<uint32_t, 5>;

template <typename Properties, size_t Capacity = 128>
class ImageFormatPropertiesCache {
 public:
  static_assert(Capacity && !(Capacity & (Capacity - 1)));

  template <typename Query>
  bool Get(const ImageFormatQueryKey& key, Properties& out, Query&& query) {
    const size_t index = Index(key);
    {
      std::lock_guard lock(mutex_);
      const auto& slot = slots_[index];
      if (slot.valid && slot.key == key) {
        out = slot.properties;
        return true;
      }
    }
    // Do not hold the cache mutex across a driver call. Concurrent misses
    // may both query; each successful result remains correct for its key.
    Properties properties{};
    if (!query(properties)) return false;
    {
      std::lock_guard lock(mutex_);
      slots_[index] = {key, properties, true};
    }
    out = properties;
    return true;
  }

 private:
  static size_t Index(const ImageFormatQueryKey& key) {
    uint64_t hash = UINT64_C(14695981039346656037);
    for (uint32_t value : key) hash = (hash ^ value) * UINT64_C(1099511628211);
    // Fold high bits: format and usage values often differ by powers of two.
    hash ^= hash >> 32;
    hash ^= hash >> 16;
    return size_t(hash) & (Capacity - 1);
  }
  struct Slot {
    ImageFormatQueryKey key{};
    Properties properties{};
    bool valid = false;
  };
  std::array<Slot, Capacity> slots_{};
  std::mutex mutex_;
};

}  // namespace rex::ui::vulkan
