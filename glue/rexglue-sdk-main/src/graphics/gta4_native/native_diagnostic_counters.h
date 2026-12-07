#pragma once

#include <atomic>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Diagnostic counters do not publish renderer state. Most source-line slots
// are empty, so avoid an exclusive write on every slot in the report. A new
// increment racing an observed zero remains available for the next report.
inline uint32_t ConsumeNonzeroDiagnosticCounter(std::atomic<uint32_t>& counter) noexcept {
  if (counter.load(std::memory_order_relaxed) == 0) return 0;
  return counter.exchange(0, std::memory_order_relaxed);
}

}  // namespace rex::graphics::gta4_native
