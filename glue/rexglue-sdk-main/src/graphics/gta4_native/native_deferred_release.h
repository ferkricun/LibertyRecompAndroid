#pragma once
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#if defined(__ANDROID__)
#include <pthread.h>
#endif

namespace rex::graphics::gta4_native {

// Drops batches of shared_ptr owners on a background thread. Used for frame
// state the render worker no longer reads (its release cost - atomic
// decrements and frees - is pure overhead on the frame's critical path).
template <typename T>
class NativeDeferredReleaser {
 public:
  using Batch = std::vector<std::shared_ptr<const T>>;
  // Retain at most one empty owner vector, independently of pending batches.
  static constexpr size_t kMaximumSpareOwners = 32768;
  Batch TakeSpare(size_t required) {
    Batch replacement;
    if (!required || required > kMaximumSpareOwners) return replacement;
    std::unique_lock lock(mutex_, std::try_to_lock);
    if (lock.owns_lock() && spare_.capacity() >= required)
      replacement.swap(spare_);
    return replacement;
  }
  NativeDeferredReleaser() : thread_([this] { Run(); }) {}
  ~NativeDeferredReleaser() {
    {
      std::lock_guard lock(mutex_);
      stopping_ = true;
    }
    condition_.notify_one();
    thread_.join();
  }
  NativeDeferredReleaser(const NativeDeferredReleaser&) = delete;
  NativeDeferredReleaser& operator=(const NativeDeferredReleaser&) = delete;
  void Release(Batch&& batch) {
    if (batch.empty()) return;
    {
      std::lock_guard lock(mutex_);
      pending_.push_back(std::move(batch));
    }
    condition_.notify_one();
  }

 private:
  void Run() {
#if defined(__ANDROID__)
    pthread_setname_np(pthread_self(), "GtaConstFree");
#endif
    for (;;) {
      Batch batch;
      {
        std::unique_lock lock(mutex_);
        condition_.wait(lock, [this] { return stopping_ || !pending_.empty(); });
        if (pending_.empty()) return;
        batch.swap(pending_.front());
        pending_.pop_front();
      }
      // Destroy owners outside the mutex and before making storage reusable.
      batch.clear();
      if (batch.capacity() && batch.capacity() <= kMaximumSpareOwners) {
        std::lock_guard lock(mutex_);
        if (batch.capacity() > spare_.capacity()) batch.swap(spare_);
      }
      // Uncached storage (or the displaced spare) is freed outside the lock.
    }
  }
  std::mutex mutex_;
  std::condition_variable condition_;
  std::deque<Batch> pending_;
  Batch spare_;
  bool stopping_ = false;
  std::thread thread_;
};

}  // namespace rex::graphics::gta4_native
