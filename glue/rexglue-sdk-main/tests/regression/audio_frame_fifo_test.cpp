#include "rex/audio/sdl/audio_frame_fifo.h"
#include <cassert>
#include <deque>
#include <random>

int main() {
  rex::audio::sdl::AudioFrameFifo<unsigned, 64> fifo;
  std::deque<unsigned> reference;
  std::mt19937 rng(9876);
  unsigned next = 1;
  for (unsigned i = 0; i < 200000; ++i) {
    if (reference.empty() || (reference.size() < 160 && rng() % 2)) {
      fifo.push(next);
      reference.push_back(next++);
    } else {
      assert(fifo.front() == reference.front());
      fifo.pop(); reference.pop_front();
    }
    assert(fifo.size() == reference.size());
    assert(fifo.empty() == reference.empty());
  }
  while (!reference.empty()) {
    assert(fifo.front() == reference.front());
    fifo.pop(); reference.pop_front();
  }
  assert(fifo.empty());
  for (unsigned i = 0; i < 130; ++i) fifo.push(i);
  for (unsigned i = 0; i < 130; ++i) {
    assert(fifo.front() == i); fifo.pop();
  }
  assert(fifo.empty());
}
