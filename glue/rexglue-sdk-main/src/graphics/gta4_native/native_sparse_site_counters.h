#pragma once
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {
// Diagnostic counters only: the bit marks work for the next report, not a
// synchronization event for rendering. Publish after the zero-to-one count.
// A mark delayed past a drain is consumed on the next drain; racing increments
// are either included in the exchange or publish their own new mark.
template <size_t Count>
class NativeSparseSiteCounters {
 public:
  static_assert(Count > 0);
  static constexpr size_t size() { return Count; }
  void Increment(size_t site) {
    if (counts_[site].fetch_add(1, std::memory_order_relaxed) == 0) {
      pending_[site / 64].fetch_or(uint64_t{1} << (site % 64), std::memory_order_release);
    }
  }
  template <typename Emit>
  void Drain(Emit&& emit) {
    for (size_t word = 0; word < pending_.size(); ++word) {
      auto& pending = pending_[word];
      if (!pending.load(std::memory_order_relaxed)) continue;
      uint64_t bits = pending.exchange(0, std::memory_order_acquire);
      while (bits) {
        const size_t site = word * 64 + std::countr_zero(bits);
        bits &= bits - 1;
        const uint32_t count = counts_[site].exchange(0, std::memory_order_relaxed);
        if (count) emit(site, count);
      }
    }
  }
 private:
  std::array<std::atomic<uint32_t>, Count> counts_{};
  std::array<std::atomic<uint64_t>, (Count + 63) / 64> pending_{};
};
}  // namespace rex::graphics::gta4_native
