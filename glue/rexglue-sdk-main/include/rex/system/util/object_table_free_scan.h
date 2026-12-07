#pragma once

#include <algorithm>
#include <cstdint>

namespace rex::system::util {

// A lower bound in the original circular scan order. All earlier entries
// are known occupied. The caller holds the global critical region and fills
// the returned slot before releasing it. Slot zero is skipped on wrap,
// matching the legacy scan (including an initial anchor of zero on restore).
class ObjectTableFreeScan {
 public:
  void Reset() { prefix_ = 0; }

  template <typename IsOccupied>
  bool Find(uint32_t capacity, uint32_t anchor, IsOccupied occupied,
            uint32_t* out_slot) {
    if (!capacity) return false;
    const uint32_t first_count = capacity - anchor;
    for (uint32_t i = std::min(prefix_, first_count); i < first_count; ++i) {
      if (!occupied(anchor + i)) {
        prefix_ = i + 1;
        *out_slot = anchor + i;
        return true;
      }
    }
    const uint32_t second_count = anchor ? anchor - 1 : 0;
    const uint32_t second_start = prefix_ > first_count ? prefix_ - first_count : 0;
    for (uint32_t i = second_start; i < second_count; ++i) {
      if (!occupied(i + 1)) {
        prefix_ = first_count + i + 1;
        *out_slot = i + 1;
        return true;
      }
    }
    prefix_ = first_count + second_count;
    return false;
  }

  void Freed(uint32_t capacity, uint32_t anchor, uint32_t slot) {
    if (slot >= anchor) {
      prefix_ = std::min(prefix_, slot - anchor);
    } else if (slot != 0) {
      prefix_ = std::min(prefix_, capacity - anchor + slot - 1);
    }
  }

 private:
  uint32_t prefix_ = 0;
};

}  // namespace rex::system::util
