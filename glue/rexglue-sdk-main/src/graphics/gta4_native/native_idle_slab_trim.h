#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace rex::graphics::gta4_native {
// Caller owns the producer-local list and holds the shared return-list lock.
// Both lists contain unique free slots. Never remove a partially live slab.
// Preserve the order of all remaining free slots and a warm reserve.
template <typename Slot, size_t N>
std::optional<size_t> DetachNativeIdleSlab(Slot (&slots)[N],
    std::vector<Slot*>& local, std::vector<Slot*>& shared,
    size_t reserve, size_t scan_limit) {
  const size_t total = local.size() + shared.size();
  if (total < N || total - N < reserve || total > scan_limit)
    return std::nullopt;
  const auto begin = reinterpret_cast<uintptr_t>(&slots[0]);
  const auto contains = [begin](const Slot* slot) {
    const auto address = reinterpret_cast<uintptr_t>(slot);
    return address >= begin && address - begin < sizeof(Slot) * N;
  };
  const size_t local_count = size_t(std::count_if(local.begin(), local.end(), contains));
  const size_t shared_count = size_t(std::count_if(shared.begin(), shared.end(), contains));
  if (local_count + shared_count != N) return std::nullopt;
  local.erase(std::remove_if(local.begin(), local.end(), contains), local.end());
  shared.erase(std::remove_if(shared.begin(), shared.end(), contains), shared.end());
  return local_count;
}
}  // namespace rex::graphics::gta4_native
