#pragma once
#include <algorithm>
#include <array>
#include <cstring>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <mutex>
#include <new>
#include <vector>

#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
#include "native_idle_snapshot_slab.h"
#endif

#if defined(LIBERTY_ANDROID_ATOMIC_SNAPSHOT_POOL)
#include "native_snapshot_resource_atomic.h"
namespace rex::graphics::gta4_native {
using NativeSnapshotResource = NativeAtomicSnapshotResource;
struct NativeSnapshotReturnBatch {
  NativeSnapshotReturnBatch(NativeSnapshotResource*, NativeSnapshotResource*) {}
};
}
#elif defined(LIBERTY_ANDROID_SHARDED_SNAPSHOT_POOL)
#include "native_snapshot_resource_sharded.h"
namespace rex::graphics::gta4_native {
using NativeSnapshotResource = NativeShardedSnapshotResource;
struct NativeSnapshotReturnBatch {
  NativeSnapshotReturnBatch(NativeSnapshotResource*, NativeSnapshotResource*) {}
};
}
#else

namespace rex::graphics::gta4_native {

// One allocating worker; retirement threads return storage under mutex_.
// Small size classes use a direct index; only the allocating owner grows slabs.
class NativeSnapshotReturnBatch;
class NativeSnapshotResource final : public std::pmr::memory_resource {
 public:
  ~NativeSnapshotResource() override {
#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
    for (const auto& block : blocks_) ::operator delete(block.pointer, std::align_val_t(kAlignment));
#else
    for (void* block : blocks_) ::operator delete(block, std::align_val_t(kAlignment));
#endif
  }

#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
  // Allocating owner only. Never wait for returns, and never inspect fresh
  // chunks or storage still staged in a retirement batch.
  size_t TryTrimIdleSlab() {
    if (blocks_.empty()) return 0;
    const size_t index = trim_cursor_ % blocks_.size();
    trim_cursor_ = (index + 1) % blocks_.size();
    const auto block = blocks_[index];
    auto& size_class = *block.size_class;
    if (size_class.fresh_count && size_class.fresh == block.pointer) return 0;
    {
      std::unique_lock lock(mutex_, std::try_to_lock);
      if (!lock.owns_lock() ||
          !TryDetachIdleSnapshotSlab(size_class.local.head, size_class.returned.head,
                                     block.pointer, size_class.size))
        return 0;
      blocks_[index] = blocks_.back();
      blocks_.pop_back();
      trim_cursor_ = index;
      // An exhausted fresh cursor is never dereferenced, but don't retain
      // the address of a freed slab in that cursor.
      if (size_class.fresh == block.pointer) size_class.fresh = nullptr;
    }
    ::operator delete(block.pointer, std::align_val_t(kAlignment));
    return size_class.size * kChunksPerBlock;
  }
#endif

 private:
  friend class NativeSnapshotReturnBatch;
  struct ReturnedChunk { void* pointer; size_t bytes; size_t alignment; };
  static thread_local NativeSnapshotReturnBatch* return_batch_;
  bool StageReturn(void* pointer, size_t bytes, size_t alignment);
  void PublishReturns(ReturnedChunk* chunks, size_t count) {
    {
      std::lock_guard lock(mutex_);
      for (size_t i = 0; i < count; ++i) {
        auto& chunk = chunks[i];
        if (auto* size_class = Find(Rounded(chunk.bytes))) {
          size_class->returned.push(chunk.pointer);
          chunk.pointer = nullptr;
        }
      }
    }
    for (size_t i = 0; i < count; ++i)
      if (chunks[i].pointer)
        ::operator delete(chunks[i].pointer, std::align_val_t(chunks[i].alignment));
  }
  static constexpr size_t kAlignment = 16;
  static constexpr size_t kChunksPerBlock = 64;
  static constexpr size_t kMaximumClasses = 8;
  static constexpr size_t kIndexedClasses = 4096 / kAlignment;
  static_assert(sizeof(void*) <= kAlignment);
  struct FreeList {
    void* head = nullptr;
    bool empty() const { return head == nullptr; }
    void push(void* chunk) {
      std::memcpy(chunk, &head, sizeof(head));
      head = chunk;
    }
    void* pop() {
      void* chunk = head;
      std::memcpy(&head, chunk, sizeof(head));
      return chunk;
    }
    void adopt(FreeList& source) {
      head = source.head;
      source.head = nullptr;
    }
  };
  struct SizeClass {
    size_t size = 0;
    FreeList local;
    FreeList returned;
    std::byte* fresh = nullptr;
    size_t fresh_count = 0;
  };

  static bool Pooled(size_t bytes, size_t alignment) {
    return bytes && alignment <= kAlignment &&
           bytes <= std::numeric_limits<size_t>::max() / kChunksPerBlock - kAlignment;
  }
  static size_t Rounded(size_t bytes) { return (bytes + kAlignment - 1) & ~(kAlignment - 1); }

  // Only the allocating owner writes this table, under mutex_. Retirement
  // reads it under the same lock. Zero denotes an unregistered rounded size.
  SizeClass* Find(size_t size) {
    const size_t index = size / kAlignment - 1;
    if (index < class_index_.size()) {
      const uint8_t entry = class_index_[index];
      return entry ? &classes_[entry - 1] : nullptr;
    }
    for (size_t i = 0; i < class_count_; ++i)
      if (classes_[i].size == size) return &classes_[i];
    return nullptr;
  }

  void* do_allocate(size_t bytes, size_t alignment) override {
    if (!Pooled(bytes, alignment)) return ::operator new(bytes, std::align_val_t(alignment));
#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
    if (++allocations_until_trim_ == 4096) {
      allocations_until_trim_ = 0;
      TryTrimIdleSlab();
    }
#endif
    const size_t size = Rounded(bytes);
    SizeClass* size_class = Find(size);
    if (!size_class) {
      if (class_count_ == kMaximumClasses)
        return ::operator new(bytes, std::align_val_t(alignment));
      std::lock_guard lock(mutex_);
      size_class = &classes_[class_count_];
      size_class->size = size;
      ++class_count_;
      const size_t index = size / kAlignment - 1;
      if (index < class_index_.size()) class_index_[index] = uint8_t(class_count_);
    }
    if (size_class->fresh_count)
      return size_class->fresh + --size_class->fresh_count * size;
    if (size_class->local.empty()) {
      {
        std::lock_guard lock(mutex_);
        size_class->local.adopt(size_class->returned);
      }
      if (size_class->local.empty()) {
        // No retirement thread accesses blocks_ or fresh storage. Growing the
        // slab outside the shared lock avoids blocking unrelated returns.
        if (blocks_.size() == blocks_.capacity())
          blocks_.reserve(blocks_.size() ? blocks_.size() * 2 : 1);
        auto* block = static_cast<std::byte*>(
            ::operator new(size * kChunksPerBlock, std::align_val_t(kAlignment)));
#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
        blocks_.push_back({block, size_class});
#else
        blocks_.push_back(block);
#endif
        size_class->fresh = block;
        size_class->fresh_count = kChunksPerBlock;
        return size_class->fresh + --size_class->fresh_count * size;
      }
    }
    return size_class->local.pop();
  }

  void do_deallocate(void* pointer, size_t bytes, size_t alignment) override {
    if (!Pooled(bytes, alignment)) {
      ::operator delete(pointer, std::align_val_t(alignment));
      return;
    }
    if (StageReturn(pointer, bytes, alignment)) return;
    {
      std::lock_guard lock(mutex_);
      if (auto* size_class = Find(Rounded(bytes))) {
        size_class->returned.push(pointer);
        return;
      }
    }
    // Classes are never removed; unregistered sizes use the heap.
    ::operator delete(pointer, std::align_val_t(alignment));
  }

  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  std::mutex mutex_;
  SizeClass classes_[kMaximumClasses];
  std::array<uint8_t, kIndexedClasses> class_index_{};
  size_t class_count_ = 0;
#if defined(LIBERTY_ANDROID_TRIM_IDLE_SNAPSHOT_SLABS)
  struct Block { std::byte* pointer; SizeClass* size_class; };
  std::vector<Block> blocks_;  // Allocating owner only.
  size_t trim_cursor_ = 0;
  unsigned allocations_until_trim_ = 0;
#else
  std::vector<void*> blocks_;  // Allocating owner only.
#endif
};

// Scope the batching to the explicitly named, long-lived resources. No
// allocation or additional ownership is introduced. The caller must keep both
// resources alive until this scope ends; a nested scope has its own buckets.
class NativeSnapshotReturnBatch {
 public:
  NativeSnapshotReturnBatch(NativeSnapshotResource* first, NativeSnapshotResource* second)
      : previous_(NativeSnapshotResource::return_batch_) {
    buckets_[0].resource = first;
    buckets_[1].resource = second;
    if (first || second) NativeSnapshotResource::return_batch_ = this;
  }
  ~NativeSnapshotReturnBatch() {
    for (auto& bucket : buckets_) Flush(bucket);
    NativeSnapshotResource::return_batch_ = previous_;
  }
  NativeSnapshotReturnBatch(const NativeSnapshotReturnBatch&) = delete;
  NativeSnapshotReturnBatch& operator=(const NativeSnapshotReturnBatch&) = delete;

 private:
  friend class NativeSnapshotResource;
  using Chunk = NativeSnapshotResource::ReturnedChunk;
  struct Bucket {
    NativeSnapshotResource* resource = nullptr;
    std::array<Chunk, 64> chunks;
    size_t count = 0;
  };
  static void Flush(Bucket& bucket) {
    if (!bucket.count) return;
    bucket.resource->PublishReturns(bucket.chunks.data(), bucket.count);
    bucket.count = 0;
  }
  bool Stage(NativeSnapshotResource* resource, Chunk chunk) {
    for (auto& bucket : buckets_) {
      if (bucket.resource != resource) continue;
      bucket.chunks[bucket.count++] = chunk;
      if (bucket.count == bucket.chunks.size()) Flush(bucket);
      return true;
    }
    return false;
  }
  NativeSnapshotReturnBatch* previous_;
  std::array<Bucket, 2> buckets_;
};

inline thread_local NativeSnapshotReturnBatch* NativeSnapshotResource::return_batch_ = nullptr;
inline bool NativeSnapshotResource::StageReturn(void* pointer, size_t bytes, size_t alignment) {
  return return_batch_ && return_batch_->Stage(this, {pointer, bytes, alignment});
}

}  // namespace rex::graphics::gta4_native

#endif  // LIBERTY_ANDROID_ATOMIC_SNAPSHOT_POOL
