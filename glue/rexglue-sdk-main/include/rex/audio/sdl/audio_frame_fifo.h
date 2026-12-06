#pragma once
#include <array>
#include <cstddef>
#include <deque>

namespace rex::audio::sdl {
// Externally synchronized FIFO. Normal producer credits fit the fixed ring;
// preserve FIFO even if an unexpected guest submits more than its credits.
template <typename T, size_t Capacity>
class AudioFrameFifo {
 public:
  static_assert(Capacity > 0);
  bool empty() const { return size() == 0; }
  size_t size() const { return count_ + overflow_.size(); }
  T front() const { return ring_[head_]; }
  void push(T item) {
    if (count_ == Capacity) {
      overflow_.push_back(item);
      return;
    }
    ring_[(head_ + count_) % Capacity] = item;
    ++count_;
  }
  void pop() {
    head_ = (head_ + 1) % Capacity;
    --count_;
    if (!overflow_.empty()) {
      ring_[(head_ + count_) % Capacity] = overflow_.front();
      overflow_.pop_front();
      ++count_;
    }
  }
 private:
  std::array<T, Capacity> ring_{};
  size_t head_ = 0, count_ = 0;
  std::deque<T> overflow_;
};
}  // namespace rex::audio::sdl
