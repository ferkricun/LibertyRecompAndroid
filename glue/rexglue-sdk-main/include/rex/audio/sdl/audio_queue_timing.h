#pragma once

#include <algorithm>
#include <cstdint>

namespace rex::audio::sdl {

// Externally synchronized by the driver's frame mutex. No clocks, logging,
// allocation or semaphore operations here; the caller supplies timestamps.
struct AudioQueueWindow {
  uint64_t submissions = 0;
  uint64_t callbacks = 0;
  uint64_t requested_blocks = 0;
  uint64_t max_requested = 0;
  uint64_t empty_at_entry = 0;
  uint64_t starved_callbacks = 0;
  uint64_t real_dequeued = 0;
  uint64_t silence_blocks = 0;
  uint64_t released_credits = 0;
  uint64_t max_submit_gap_us = 0;
  uint64_t max_callback_gap_us = 0;
  uint64_t max_entry_depth = 0;
  uint64_t max_submit_depth = 0;
};

class AudioQueueTiming {
 public:
  void Submit(uint64_t now, uint64_t depth) {
    ++window_.submissions;
    UpdateGap(now, last_submit_, window_.max_submit_gap_us);
    window_.max_submit_depth = std::max(window_.max_submit_depth, depth);
  }

  // Call exactly once per nonempty device request, after its existing loop.
  void Callback(uint64_t started, uint64_t requested, uint64_t entry_depth,
                uint64_t ready, uint64_t silence, uint64_t released) {
    ++window_.callbacks;
    window_.requested_blocks += requested;
    window_.max_requested = std::max(window_.max_requested, requested);
    window_.empty_at_entry += entry_depth == 0;
    window_.starved_callbacks += silence != 0;
    window_.real_dequeued += ready;
    window_.silence_blocks += silence;
    window_.released_credits += released;
    window_.max_entry_depth = std::max(window_.max_entry_depth, entry_depth);
    UpdateGap(started, last_callback_, window_.max_callback_gap_us);
  }

  AudioQueueWindow TakeWindow() {
    const auto result = window_;
    window_ = {};
    // Gaps may cross report boundaries. Preserve timestamps until flush.
    return result;
  }

  void Reset() { *this = {}; }

 private:
  static void UpdateGap(uint64_t now, uint64_t& last, uint64_t& maximum) {
    if (last && now >= last) maximum = std::max(maximum, now - last);
    last = now;
  }
  AudioQueueWindow window_{};
  uint64_t last_submit_ = 0;
  uint64_t last_callback_ = 0;
};

}  // namespace rex::audio::sdl
