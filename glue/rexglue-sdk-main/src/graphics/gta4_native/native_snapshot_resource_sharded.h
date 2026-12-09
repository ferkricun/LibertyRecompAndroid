#pragma once
#include <algorithm>
#include <atomic>
#include <cstring>
#include <cstddef>
#include <limits>
#include <memory_resource>
#include <mutex>
#include <new>
#include <vector>

namespace rex::graphics::gta4_native {

// One allocating worker, any retirement threads. Size classes are immutable
// after publication. Return lists have independent locks; the allocating
// worker owns all fresh slabs and never holds a return lock while growing.
class NativeShardedSnapshotResource final : public std::pmr::memory_resource {
 public:
  ~NativeShardedSnapshotResource() override {
    for (void* block : blocks_) ::operator delete(block, std::align_val_t(kAlignment));
  }

 private:
  static constexpr size_t kAlignment = 16;
  static constexpr size_t kChunksPerBlock = 64;
  static constexpr size_t kMaximumClasses = 8;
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
  // Separate producer-only data from return locks to avoid false sharing.
  struct alignas(64) SizeClass {
    size_t size = 0;
    FreeList local;
    std::byte* fresh = nullptr;
    size_t fresh_count = 0;
    alignas(64) std::mutex return_mutex;
    FreeList returned;
  };

  static bool Pooled(size_t bytes, size_t alignment) {
    return bytes && alignment <= kAlignment &&
           bytes <= std::numeric_limits<size_t>::max() / kChunksPerBlock - kAlignment;
  }
  static size_t Rounded(size_t bytes) { return (bytes + kAlignment - 1) & ~(kAlignment - 1); }

  SizeClass* Find(size_t size, size_t count) {
    for (size_t i = 0; i < count; ++i)
      if (classes_[i].size == size) return &classes_[i];
    return nullptr;
  }

  void* do_allocate(size_t bytes, size_t alignment) override {
    if (!Pooled(bytes, alignment)) return ::operator new(bytes, std::align_val_t(alignment));
    const size_t size = Rounded(bytes);
    SizeClass* size_class = last_class_;
    if (!size_class || size_class->size != size) {
      const size_t count = class_count_.load(std::memory_order_relaxed);
      size_class = Find(size, count);
      if (!size_class) {
        if (count == kMaximumClasses) return ::operator new(bytes, std::align_val_t(alignment));
        size_class = &classes_[count];
        size_class->size = size;
        class_count_.store(count + 1, std::memory_order_release);
      }
      last_class_ = size_class;
    }
    if (size_class->fresh_count)
      return size_class->fresh + --size_class->fresh_count * size;
    if (size_class->local.empty()) {
      {
        std::lock_guard lock(size_class->return_mutex);
        size_class->local.adopt(size_class->returned);
      }
      if (size_class->local.empty()) {
        if (blocks_.size() == blocks_.capacity())
          blocks_.reserve(blocks_.size() ? blocks_.size() * 2 : 1);
        auto* block = static_cast<std::byte*>(
            ::operator new(size * kChunksPerBlock, std::align_val_t(kAlignment)));
        blocks_.push_back(block);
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
    auto* size_class = Find(Rounded(bytes), class_count_.load(std::memory_order_acquire));
    if (size_class) {
      std::lock_guard lock(size_class->return_mutex);
      size_class->returned.push(pointer);
      return;
    }
    // Allocated after the immutable class table filled up.
    ::operator delete(pointer, std::align_val_t(alignment));
  }

  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  SizeClass classes_[kMaximumClasses];
  std::atomic<size_t> class_count_{0};
  SizeClass* last_class_ = nullptr;  // Allocating worker only.
  std::vector<void*> blocks_;  // Allocating worker only.
};

}  // namespace rex::graphics::gta4_native

