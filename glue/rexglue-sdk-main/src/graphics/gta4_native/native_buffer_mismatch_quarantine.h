#pragma once
#include <cstdint>

namespace rex::graphics::gta4_native {

// Experimental isolation of one unexpected write. Producer-owned, never
// forget the handle/range during the session (including resource recreation).
// Compare virtual guest ranges; unrelated aliases are not proven safe.
class NativeBufferMismatchQuarantine {
 public:
  bool TryIsolate(uint32_t handle, uint32_t address, uint32_t size) noexcept {
    if (active_ || !handle || !size ||
        uint64_t(address) + size > (uint64_t{1} << 32)) return false;
    handle_ = handle;
    begin_ = address;
    end_ = uint64_t(address) + size;
    active_ = true;
    return true;
  }
  bool RequiresFullValidation(uint32_t handle, uint32_t address,
                              uint32_t size) const noexcept {
    return active_ && (handle == handle_ ||
        (size && uint64_t(address) < end_ && uint64_t(address) + size > begin_));
  }
 private:
  uint32_t handle_ = 0;
  uint32_t begin_ = 0;
  uint64_t end_ = 0;
  bool active_ = false;
};

}  // namespace rex::graphics::gta4_native
