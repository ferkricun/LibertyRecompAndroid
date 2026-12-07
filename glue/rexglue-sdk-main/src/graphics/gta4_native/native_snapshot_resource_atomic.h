#pragma once
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <limits>
#include <memory>
#include <memory_resource>
#include <mutex>
#include <new>
#include <vector>

namespace rex::graphics::gta4_native {

// One allocating thread; any retirement thread can return storage. Returned
// chunks themselves hold the list links, so returning a chunk never allocates.
// Producers only push; the owner detaches an entire list with exchange, never
// performs a CAS pop. No producer dereferences a previously observed head.
class NativeAtomicSnapshotResource final : public std::pmr::memory_resource {
 public:
  ~NativeAtomicSnapshotResource() override {
    for (void* block : blocks_) ::operator delete(block, std::align_val_t(kAlignment));
  }

 private:
  static constexpr size_t kAlignment = 16;
  static constexpr size_t kChunksPerBlock = 64;
  static constexpr size_t kMaximumClasses = 8;
  struct FreeNode { FreeNode* next; };
  static_assert(sizeof(FreeNode) <= kAlignment && alignof(FreeNode) <= kAlignment);
  struct SizeClass {
    size_t size = 0;
    FreeNode* local = nullptr; // Allocating thread only.
    std::atomic<FreeNode*> returned{nullptr};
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
    const size_t count = class_count_.load(std::memory_order_relaxed);
    SizeClass* size_class = Find(size, count);
    if (!size_class) {
      if (count == kMaximumClasses) return ::operator new(bytes, std::align_val_t(alignment));
      size_class = &classes_[count];
      size_class->size = size;
      // Publish the immutable size before any deallocator can find this class.
      class_count_.store(count + 1, std::memory_order_release);
    }
    if (!size_class->local) {
      size_class->local = size_class->returned.exchange(nullptr, std::memory_order_acquire);
      if (!size_class->local) {
        auto* block = static_cast<std::byte*>(
            ::operator new(size * kChunksPerBlock, std::align_val_t(kAlignment)));
        const auto deleter = [](std::byte* p) { ::operator delete(p, std::align_val_t(kAlignment)); };
        std::unique_ptr<std::byte, decltype(deleter)> pending(block, deleter);
        blocks_.push_back(block);
        pending.release();
        for (size_t i = 0; i < kChunksPerBlock; ++i)
          size_class->local = ::new (block + i * size) FreeNode{size_class->local};
      }
    }
    FreeNode* chunk = size_class->local;
    size_class->local = chunk->next;
    return chunk;
  }

  void do_deallocate(void* pointer, size_t bytes, size_t alignment) override {
    if (!Pooled(bytes, alignment)) {
      ::operator delete(pointer, std::align_val_t(alignment));
      return;
    }
    SizeClass* size_class = Find(Rounded(bytes), class_count_.load(std::memory_order_acquire));
    if (!size_class) {
      ::operator delete(pointer, std::align_val_t(alignment));
      return;
    }
    auto* node = ::new (pointer) FreeNode{nullptr};
    FreeNode* head = size_class->returned.load(std::memory_order_relaxed);
    do {
      node->next = head;
    } while (!size_class->returned.compare_exchange_weak(
        head, node, std::memory_order_release, std::memory_order_relaxed));
  }

  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  SizeClass classes_[kMaximumClasses];
  std::atomic<size_t> class_count_{0};
  std::vector<void*> blocks_; // Allocating thread only; destruction after all users.
};

}  // namespace rex::graphics::gta4_native
