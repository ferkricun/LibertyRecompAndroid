#pragma once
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

  explicit NativeConstantSnapshotBank(size_t size) : size_(size) {}
  NativeConstantSnapshotBank(const NativeConstantSnapshotBank&) = delete;
  NativeConstantSnapshotBank& operator=(const NativeConstantSnapshotBank&) = delete;
  ~NativeConstantSnapshotBank() {
    for (size_t i = 0; i < count_; ++i) delete buffers_[i];
  }

  Buffer* Take() {
    std::lock_guard lock(mutex_);
    return count_ ? buffers_[--count_] : nullptr;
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
