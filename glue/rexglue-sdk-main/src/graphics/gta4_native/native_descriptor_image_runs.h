#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Publish the same maximal changed runs for each of the four independent
// image bindings. Cross-binding write order is immaterial (disjoint slots).
// An absent published slot or a new lifetime changes all four bindings.
template <typename Slot, typename Emit>
void NativeDescriptorImageChangedRuns(const Slot* current, const Slot* published,
                                      size_t published_size, uint32_t count, Emit&& emit) {
  std::array<uint32_t, 4> first{};
  uint32_t open = 0;
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t changed = 15;
    if (i < published_size && current[i].generation == published[i].generation) {
      changed = uint32_t(current[i].views[0] != published[i].views[0]) |
                (uint32_t(current[i].views[1] != published[i].views[1]) << 1) |
                (uint32_t(current[i].views[2] != published[i].views[2]) << 2) |
                (uint32_t(current[i].views[3] != published[i].views[3]) << 3);
    }
    for (uint32_t transitions = open ^ changed; transitions; transitions &= transitions - 1) {
      const uint32_t d = std::countr_zero(transitions);
      if (open & (uint32_t{1} << d)) emit(d, first[d], i);
      else first[d] = i;
    }
    open = changed;
  }
  for (; open; open &= open - 1) {
    const uint32_t d = std::countr_zero(open);
    emit(d, first[d], count);
  }
}

}  // namespace rex::graphics::gta4_native
