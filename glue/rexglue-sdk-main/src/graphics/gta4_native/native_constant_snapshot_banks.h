#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace rex::graphics::gta4_native {
// Only the two fixed GTA IV shader-bank sizes use separate bounded caches.
// The pool retains raw pointers exclusively after their final owner releases
// them; checkout transfers ownership before any payload is modified.
class NativeConstantSnapshotBank {
 public:
  using Buffer = std::vector<uint8_t>;
  static constexpr size_t kCapacity = 8192;
  static constexpr size_t kOwnerBatch = 32;

  explicit NativeConstantSnapshotBank(size_t size) : size_(size) {}
  NativeConstantSnapshotBank(const NativeConstantSnapshotBank&) = delete;
  NativeConstantSnapshotBank& operator=(const NativeConstantSnapshotBank&) = delete;
  ~NativeConstantSnapshotBank() {
    for (size_t i = 0; i < count_; ++i) delete buffers_[i];
    for (size_t i = 0; i < owner_count_; ++i) delete owner_buffers_[i];
  }

  Buffer* Take() {
    std::lock_guard lock(mutex_);
    return count_ ? buffers_[--count_] : nullptr;
  }

  // Single allocating worker only (same ownership contract as the version
  // memory resource). Return and the generic Take remain multi-thread safe.
  // Transfer a bounded batch of exclusively free pointers under one lock;
  // a hit then needs no synchronization or shared-cache-line write.
  Buffer* TakeForOwner() {
    if (!owner_count_) {
      std::lock_guard lock(mutex_);
      const size_t n = std::min(count_, kOwnerBatch);
      count_ -= n;
      std::copy_n(buffers_.data() + count_, n, owner_buffers_.data());
      owner_count_ = n;
    }
    return owner_count_ ? owner_buffers_[--owner_count_] : nullptr;
  }

  void Return(Buffer* buffer) {
    if (buffer->size() == size_) {
      std::lock_guard lock(mutex_);
      if (count_ < kCapacity) {
        buffers_[count_++] = buffer;
        return;
      }
    }
    delete buffer;
  }

 private:
  const size_t size_;
  std::mutex mutex_;
  // No vector capacity growth on a releasing thread. Only occupied entries
  // are read. Destruction requires all users to have stopped.
  std::array<Buffer*, kCapacity> buffers_;
  size_t count_ = 0;
  // At most kOwnerBatch-1 extra retained buffers per bank between calls.
  // Isolate owner-only mutable data from the shared count cache line.
  alignas(64) size_t owner_count_ = 0;
  std::array<Buffer*, kOwnerBatch> owner_buffers_;
};

inline NativeConstantSnapshotBank* FindNativeConstantSnapshotBank(size_t size) {
  // Deliberately process-lifetime, like ConstantVersionResource: a final
  // shared_ptr may run its deleter during static teardown.
  if (size == 4096) {
    static auto* bank = new NativeConstantSnapshotBank(4096);
    return bank;
  }
  if (size == 3584) {
    static auto* bank = new NativeConstantSnapshotBank(3584);
    return bank;
  }
  return nullptr;
}
}  // namespace rex::graphics::gta4_native
