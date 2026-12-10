#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <initializer_list>

namespace rex::graphics::gta4_native {

// Caller exclusively owns both list heads. Links exist only in free chunks.
// No writes until all 64 candidate chunks have been proved free and unique.
inline bool TryDetachIdleSnapshotSlab(void*& local, void*& returned,
                                      const void* block, size_t stride,
                                      size_t reserve = 64,
                                      size_t scan_limit = 32768) noexcept {
  constexpr size_t kSlots = 64;
  if (!block || stride < sizeof(void*) ||
      stride > std::numeric_limits<size_t>::max() / kSlots)
    return false;
  const auto base = reinterpret_cast<uintptr_t>(block);
  const size_t bytes = stride * kSlots;
  auto offset = [&](const void* p) {
    return reinterpret_cast<uintptr_t>(p) - base;
  };
  auto next = [](const void* p) {
    void* link;
    std::memcpy(&link, p, sizeof(link));
    return link;
  };
  uint64_t seen = 0;
  size_t count = 0;
  for (void* head : {local, returned}) {
    for (void* p = head; p; p = next(p)) {
      if (count == scan_limit) return false;
      ++count;
      const auto delta = offset(p);
      if (delta >= bytes) continue;
      if (delta % stride) return false;
      const uint64_t bit = uint64_t{1} << (delta / stride);
      if (seen & bit) return false;
      seen |= bit;
    }
  }
  if (seen != std::numeric_limits<uint64_t>::max() ||
      count < kSlots || count - kSlots < reserve)
    return false;
  auto remove = [&](void*& head) {
    void* previous = nullptr;
    for (void* p = head; p;) {
      void* link = next(p);
      if (offset(p) < bytes) {
        if (previous) std::memcpy(previous, &link, sizeof(link));
        else head = link;
      } else {
        previous = p;
      }
      p = link;
    }
  };
  remove(local);
  remove(returned);
  return true;
}

}  // namespace rex::graphics::gta4_native
