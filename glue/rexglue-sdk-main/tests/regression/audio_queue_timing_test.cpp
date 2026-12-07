#include "audio_queue_timing.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <algorithm>
using namespace rex::audio::sdl;
int main() {
  AudioQueueTiming timing;
  timing.Submit(100, 1);
  timing.Submit(200, 2);
  timing.Callback(250, 4, 2, 2, 2, 2);
  timing.Callback(400, 2, 0, 0, 2, 0);
  auto w = timing.TakeWindow();
  assert(w.submissions == 2 && w.callbacks == 2 && w.requested_blocks == 6);
  assert(w.max_requested == 4 && w.empty_at_entry == 1 && w.starved_callbacks == 2);
  assert(w.real_dequeued == 2 && w.silence_blocks == 4 && w.released_credits == 2);
  assert(w.max_submit_gap_us == 100 && w.max_callback_gap_us == 150);
  assert(w.max_entry_depth == 2 && w.max_submit_depth == 2);
  assert(timing.TakeWindow().submissions == 0);
  timing.Submit(700, 1);
  timing.Callback(800, 1, 1, 1, 0, 1);
  w = timing.TakeWindow();
  assert(w.max_submit_gap_us == 500 && w.max_callback_gap_us == 400);
  timing.Reset();
  timing.Submit(10000, 1);
  timing.Callback(11000, 1, 1, 1, 0, 1);
  w = timing.TakeWindow();
  assert(!w.max_submit_gap_us && !w.max_callback_gap_us);
  std::mt19937 rng(18);
  timing.Reset();
  uint64_t now = 1, prev_submit = 0, prev_callback = 0;
  for (unsigned interval = 0; interval < 1000; ++interval) {
    AudioQueueWindow expected;
    for (unsigned i = 0; i < 1000; ++i) {
      now += 1 + rng() % 100000;
      const uint64_t depth = rng() % 65;
      if (rng() & 1) {
        timing.Submit(now, depth);
        ++expected.submissions;
        if (prev_submit) expected.max_submit_gap_us = std::max(expected.max_submit_gap_us, now - prev_submit);
        prev_submit = now;
        expected.max_submit_depth = std::max(expected.max_submit_depth, depth);
      } else {
        const uint64_t demand = 1 + rng() % 32;
        const uint64_t ready = std::min(depth, demand);
        const uint64_t silence = demand - ready;
        const uint64_t released = (rng() % 19 == 0) ? 0 : ready;
        timing.Callback(now, demand, depth, ready, silence, released);
        ++expected.callbacks;
        expected.requested_blocks += demand;
        expected.max_requested = std::max(expected.max_requested, demand);
        if (!depth) ++expected.empty_at_entry;
        if (silence) ++expected.starved_callbacks;
        expected.real_dequeued += ready;
        expected.silence_blocks += silence;
        expected.released_credits += released;
        if (prev_callback) expected.max_callback_gap_us = std::max(expected.max_callback_gap_us, now - prev_callback);
        prev_callback = now;
        expected.max_entry_depth = std::max(expected.max_entry_depth, depth);
      }
    }
    w = timing.TakeWindow();
#define CHECK(field) assert(w.field == expected.field)
    CHECK(submissions); CHECK(callbacks); CHECK(requested_blocks); CHECK(max_requested);
    CHECK(empty_at_entry); CHECK(starved_callbacks); CHECK(real_dequeued); CHECK(silence_blocks);
    CHECK(released_credits); CHECK(max_submit_gap_us); CHECK(max_callback_gap_us);
    CHECK(max_entry_depth); CHECK(max_submit_depth);
#undef CHECK
  }
  puts("PASS 1000000 queue events and window/reset boundaries");
}
