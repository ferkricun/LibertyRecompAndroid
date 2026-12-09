#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace rex::graphics::gta4_native {
// Recycle only storage whose resource owner is gone. No retained resource
// references, no stale guest bytes exposed, no allocation while returning.
// Contended requests/returns bypass the cache rather than wait on another core.
class NativeCapturePayloadPool {
 public:
  static constexpr size_t kMinimumCapacity = 4096;
  static constexpr size_t kMaximumCapacity = 256 * 1024;
  static constexpr size_t kSlotsPerBin = 4;
  static constexpr size_t kBinCount = 7;
  static constexpr size_t kMaximumRetainedBytes =
      kSlotsPerBin * (2 * kMaximumCapacity - kMinimumCapacity);
  using Buffer = std::vector<uint8_t>;

  Buffer Take(size_t size) {
    const size_t bin = Bin(size);
    if (bin == kBinCount) return {};
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return {};
    auto& bucket = bins_[bin];
    // Actual capacities need not be powers of two. Never take an undersized
    // allocation: the caller would have to allocate again to fill it. Limit
    // slack on live resources to 25% and 16 KiB (whichever is smaller).
    for (size_t i = bucket.count; i != 0; --i) {
      const size_t capacity = bucket.slots[i - 1].capacity();
      if (capacity < size || capacity - size > std::min(size / 4, size_t{16384})) continue;
      Buffer result;
      result.swap(bucket.slots[i - 1]);
      --bucket.count;
      if (i - 1 != bucket.count) bucket.slots[i - 1].swap(bucket.slots[bucket.count]);
      return result;
    }
    return {};
  }

  void Return(Buffer& buffer) noexcept {
    const size_t bin = Bin(buffer.capacity());
    if (bin == kBinCount) return;
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (!lock.owns_lock()) return;
    auto& bucket = bins_[bin];
    if (bucket.count == kSlotsPerBin) return;
    buffer.clear();
    // Empty slots have no storage. Ownership moves into the cache, while
    // rejected buffers remain with the caller and are normally destroyed.
    bucket.slots[bucket.count++].swap(buffer);
  }

 private:
  static size_t Bin(size_t bytes) {
    if (bytes < kMinimumCapacity || bytes > kMaximumCapacity) return kBinCount;
    return std::bit_width(bytes - 1) - std::bit_width(kMinimumCapacity - 1);
  }
  struct Bucket {
    std::array<Buffer, kSlotsPerBin> slots;
    size_t count = 0;
  };
  std::mutex mutex_;
  std::array<Bucket, kBinCount> bins_;
};

// Process lifetime: a resource may outlive the renderer and be destroyed on
// retirement threads. The only retained objects are bounded empty vectors.
inline NativeCapturePayloadPool& CapturePayloadPool() {
  static auto* const pool = new NativeCapturePayloadPool;
  return *pool;
}
}  // namespace rex::graphics::gta4_native
