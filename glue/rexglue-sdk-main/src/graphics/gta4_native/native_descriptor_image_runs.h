#pragma once

#include <algorithm>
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
  const uint32_t shared = uint32_t(std::min<size_t>(published_size, count));
  for (uint32_t i = 0; i < shared; ++i) {
    uint32_t changed = 15;
    if (current[i].generation == published[i].generation) {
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
  // Unpublished slots change every binding. Extend any open runs and
  // start the remaining runs at the first unpublished slot, in O(1).
  if (shared < count) {
    for (uint32_t pending = open ^ 15u; pending; pending &= pending - 1)
      first[std::countr_zero(pending)] = shared;
    open = 15;
  }
  for (; open; open &= open - 1) {
    const uint32_t d = std::countr_zero(open);
    emit(d, first[d], count);
  }
}

// The unpublished sampler tail is also unconditionally changed. Keep the
// original maximal contiguous runs, merging the tail with a changed suffix.
template <typename Slot, typename Emit>
void NativeDescriptorSamplerChangedRuns(const Slot* current, const Slot* published,
                                        size_t published_size, uint32_t count, Emit&& emit) {
  const uint32_t shared = uint32_t(std::min<size_t>(published_size, count));
  const auto changed = [&](uint32_t i) {
    return published[i].generation != current[i].generation ||
           published[i].sampler != current[i].sampler;
  };
  uint32_t i = 0;
  while (i < shared) {
    if (!changed(i)) { ++i; continue; }
    const uint32_t first = i;
    do { ++i; } while (i < shared && changed(i));
    if (i == shared) {
      emit(4, first, count);
      return;
    }
    emit(4, first, i);
  }
  if (shared < count) emit(4, shared, count);
}

}  // namespace rex::graphics::gta4_native
