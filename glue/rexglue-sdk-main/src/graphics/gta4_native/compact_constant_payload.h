#pragma once

#include <bit>
#include <cstdint>
#include <limits>
#include <span>

#include "native_dirty_bit_runs.h"

namespace rex::graphics::gta4_native {

// Capture a validated compact semantic mask directly, without allocating or
// walking a separate list of dirty element ranges. Delta owns the bytes.
// The generic capture remains available for arbitrary layouts.
template <typename Delta>
bool CaptureCompactConstantPayload(std::span<const uint8_t> source,
                                   uint64_t bits, uint32_t bytes_per_element,
                                   Delta& result) {
  result.ranges.clear();
  result.payload.clear();
  result.complete_snapshot = false;
  if (!bytes_per_element || source.size() > std::numeric_limits<uint32_t>::max())
    return false;
  if (!bits) return true;
  const size_t groups = source.size() / bytes_per_element;
  if (groups < 64 && (bits >> groups)) return false;
  const uint64_t run_starts = bits & ~(bits << 1);
  if (std::has_single_bit(run_starts)) {
    const uint32_t offset = std::countr_zero(run_starts) * bytes_per_element;
    const uint32_t length = std::popcount(bits) * bytes_per_element;
    result.ranges.push_back({offset, 0, length});
    result.payload.assign(source.begin() + offset, source.begin() + offset + length);
    return true;
  }
  const size_t payload_size = size_t(std::popcount(bits)) * bytes_per_element;
  const size_t run_count = std::popcount(run_starts);
  result.payload.reserve(payload_size);
  result.ranges.reserve(run_count);
  dirty_state_delta_internal::ForEachCompactDirtyRun(bits, [&](uint32_t first, uint32_t count) {
    const uint32_t offset = first * bytes_per_element;
    const uint32_t length = count * bytes_per_element;
    result.ranges.push_back({offset, static_cast<uint32_t>(result.payload.size()), length});
    result.payload.insert(result.payload.end(), source.begin() + offset,
                          source.begin() + offset + length);
  });
  return true;
}

}  // namespace rex::graphics::gta4_native
