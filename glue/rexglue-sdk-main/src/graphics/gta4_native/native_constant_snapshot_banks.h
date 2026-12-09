#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace rex::graphics::gta4_native {
class NativeConstantBankReturnScope;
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

  // Only the explicitly scoped retirement path uses this. Direct callers
  // preserve the original behavior and pay no thread-local lookup cost.
  void ReturnScoped(Buffer* buffer);

 private:
  friend class NativeConstantBankReturnScope;
  void Publish(Buffer* const* buffers, size_t n) {
    size_t retained;
    {
      std::lock_guard lock(mutex_);
      retained = std::min(n, kCapacity - count_);
      std::copy_n(buffers, retained, buffers_.data() + count_);
      count_ += retained;
    }
    // Oversized cache batches are destroyed outside the shared lock.
    for (size_t i = retained; i < n; ++i) delete buffers[i];
  }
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

// Buffer ownership transfers at final shared_ptr destruction, as before.
// Delay only publication of the free storage. Named banks must outlive the
// scope. Each retirement thread has its own bounded, allocation-free batch.
class NativeConstantBankReturnScope {
 public:
  static constexpr size_t kBatchSize = 64;
  NativeConstantBankReturnScope(NativeConstantSnapshotBank* first,
                                NativeConstantSnapshotBank* second)
      : previous_(current_) {
    buckets_[0].bank = first;
    buckets_[1].bank = second;
    if (first || second) current_ = this;
  }
  ~NativeConstantBankReturnScope() {
    for (auto& bucket : buckets_) Flush(bucket);
    current_ = previous_;
  }
  NativeConstantBankReturnScope(const NativeConstantBankReturnScope&) = delete;
  NativeConstantBankReturnScope& operator=(const NativeConstantBankReturnScope&) = delete;
 private:
  friend class NativeConstantSnapshotBank;
  using Buffer = NativeConstantSnapshotBank::Buffer;
  struct Bucket {
    NativeConstantSnapshotBank* bank = nullptr;
    std::array<Buffer*, kBatchSize> buffers;
    size_t count = 0;
  };
  static void Flush(Bucket& bucket) {
    if (!bucket.count) return;
    bucket.bank->Publish(bucket.buffers.data(), bucket.count);
    bucket.count = 0;
  }
  bool Stage(NativeConstantSnapshotBank* bank, Buffer* buffer) {
    for (auto& bucket : buckets_) {
      if (bucket.bank != bank) continue;
      bucket.buffers[bucket.count++] = buffer;
      if (bucket.count == kBatchSize) Flush(bucket);
      return true;
    }
    return false;
  }
  inline static thread_local NativeConstantBankReturnScope* current_ = nullptr;
  NativeConstantBankReturnScope* previous_;
  std::array<Bucket, 2> buckets_;
};

inline void NativeConstantSnapshotBank::ReturnScoped(Buffer* buffer) {
  auto* scope = NativeConstantBankReturnScope::current_;
  if (scope && buffer->size() == size_ && scope->Stage(this, buffer)) return;
  Return(buffer);
}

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
