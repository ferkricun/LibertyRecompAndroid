#pragma once

// The owner invalidates this memo when its semantic key changes or its frame
// arena resets. Allocations are non-owning views into immutable arena storage.
template <typename Allocation>
class NativeSharedAllocationMemo {
 public:
  bool TryGet(Allocation& out) const noexcept {
    if (!valid_) return false;
    out = allocation_;
    return true;
  }
  void Remember(const Allocation& allocation) noexcept {
    allocation_ = allocation;
    valid_ = true;
  }
  void Invalidate() noexcept { valid_ = false; }

 private:
  Allocation allocation_{};
  bool valid_ = false;
};
