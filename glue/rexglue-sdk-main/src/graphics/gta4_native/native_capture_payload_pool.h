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
    const size_t max_slack = std::min(size / 4, size_t{16384});
    // The permitted slack can cross a power-of-two boundary. Search only
    // bins that can contain eligible capacities, preferring the smallest
    // fitting allocation. Never increase the retained or live slack budget.
    const size_t last_bin = Bin(std::min(kMaximumCapacity, size + max_slack));
    for (size_t candidate = bin; candidate <= last_bin; ++candidate) {
      auto& bucket = bins_[candidate];
      std::unique_lock lock(bucket.mutex, std::try_to_lock);
      if (!lock.owns_lock()) return {};
      size_t best = bucket.count;
      size_t best_capacity = kMaximumCapacity + 1;
      for (size_t i = bucket.count; i != 0; --i) {
        const size_t capacity = bucket.slots[i - 1].capacity();
        if (capacity < size || capacity - size > max_slack || capacity >= best_capacity) continue;
        best = i - 1;
        best_capacity = capacity;
        if (capacity == size) break;
      }
      if (best == bucket.count) continue;
      Buffer result;
      result.swap(bucket.slots[best]);
      --bucket.count;
      if (best != bucket.count) bucket.slots[best].swap(bucket.slots[bucket.count]);
      return result;
    }
    return {};
  }

  void Return(Buffer& buffer) noexcept {
    const size_t bin = Bin(buffer.capacity());
    if (bin == kBinCount) return;
    auto& bucket = bins_[bin];
    std::unique_lock lock(bucket.mutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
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
  // Independent size classes need not contend on one cache-wide mutex.
  // Only one bucket is ever locked; keep the bounded nonblocking fallback.
  struct alignas(64) Bucket {
    std::mutex mutex;
    std::array<Buffer, kSlotsPerBin> slots;
    size_t count = 0;
  };
  std::array<Bucket, kBinCount> bins_;
};

// Process lifetime: a resource may outlive the renderer and be destroyed on
// retirement threads. The only retained objects are bounded empty vectors.
inline NativeCapturePayloadPool& CapturePayloadPool() {
  static auto* const pool = new NativeCapturePayloadPool;
  return *pool;
}
}  // namespace rex::graphics::gta4_native
