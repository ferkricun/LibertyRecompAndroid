#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <type_traits>
#include <vector>

namespace rex::graphics::gta4_native {
// Complete guest-endian shader captures currently use these two sizes. Keep
// retired storage, not state or resource owners, in bounded exact-size banks.
// This is independent of the worker's materialized constant snapshot pool.
class NativeConstantCapturePayloadPool {
 public:
  static constexpr size_t kVertexBytes = 4096;
  static constexpr size_t kPixelBytes = 3584;
  static constexpr size_t kSlotsPerBank = 128;
  static constexpr size_t kMaximumRetainedBytes =
      kSlotsPerBank * (kVertexBytes + kPixelBytes);
  using Buffer = std::vector<uint8_t>;
  static constexpr bool IsBankSize(size_t bytes) {
    return bytes == kVertexBytes || bytes == kPixelBytes;
  }

  bool TakeInto(Buffer& target, size_t bytes) {
    if (target.capacity() >= bytes) return false;
    Bank* bank = Find(bytes);
    if (!bank) return false;
    Buffer recycled;
    {
      std::unique_lock lock(bank->mutex, std::try_to_lock);
      if (!lock.owns_lock() || !bank->count) return false;
      recycled.swap(bank->slots[--bank->count]);
    }
    // The destination's old allocation, if any, is freed outside the lock.
    target.swap(recycled);
    return true;
  }

  void Return(Buffer& buffer) noexcept {
    Bank* bank = Find(buffer.capacity());
    if (!bank) return;
    std::unique_lock lock(bank->mutex, std::try_to_lock);
    if (!lock.owns_lock() || bank->count == kSlotsPerBank) return;
    buffer.clear();
    bank->slots[bank->count++].swap(buffer);
  }

 private:
  struct Bank {
    std::mutex mutex;
    std::array<Buffer, kSlotsPerBank> slots;
    size_t count = 0;
  };
  Bank* Find(size_t bytes) {
    if (bytes == kVertexBytes) return &vertex_;
    if (bytes == kPixelBytes) return &pixel_;
    return nullptr;
  }
  Bank vertex_, pixel_;
};

inline NativeConstantCapturePayloadPool& ConstantCapturePayloadPool() {
  // Process lifetime without heap allocation on the noexcept retirement path.
  // Do not register a destructor: retirement may occur during static teardown.
  static_assert(std::is_nothrow_default_constructible_v<NativeConstantCapturePayloadPool>);
  alignas(NativeConstantCapturePayloadPool) static std::byte storage[
      sizeof(NativeConstantCapturePayloadPool)];
  static auto* const pool =
      ::new (static_cast<void*>(storage)) NativeConstantCapturePayloadPool;
  return *pool;
}
}  // namespace rex::graphics::gta4_native
