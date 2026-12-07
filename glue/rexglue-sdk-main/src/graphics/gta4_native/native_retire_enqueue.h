#pragma once
#include <deque>
#include <mutex>
#include <utility>

namespace rex::graphics::gta4_native {
// On the usual path, exchange the retired owner array and publish it under
// one lock. Reserve outside the lock when no sufficiently large spare exists.
// Allocate the deque node before transferring any command ownership.
// Return whether the consumer needs a wakeup (empty -> nonempty).
template <typename Commands, typename Batch, typename Mutex>
bool EnqueueRetiredCommands(Commands& commands, Batch& spare,
                            std::deque<Batch>& pending, Mutex& mutex) {
  if (commands.empty()) return false;
  Batch replacement;
  std::unique_lock lock(mutex);
  if (spare.capacity() < commands.size()) {
    replacement.swap(spare);
    lock.unlock();
    replacement.reserve(commands.size());
    lock.lock();
  } else {
    replacement.swap(spare);
  }
  const bool wake = pending.empty();
  pending.emplace_back();
  commands.SwapOwners(replacement);
  pending.back().swap(replacement);
  return wake;
}
}  // namespace rex::graphics::gta4_native
