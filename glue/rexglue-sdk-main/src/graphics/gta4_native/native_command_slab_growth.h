#pragma once
#include <memory>
#include <mutex>

namespace rex::graphics::gta4_native {

// The sole allocating owner calls this with the free-list lock held.
// Retirement threads may publish free slots while the owner allocates a
// candidate slab. They never consume slots. Recheck after reacquiring the
// lock, so a returned batch can satisfy the request instead of growing.
template <typename Slab, typename Mutex, typename NeedsGrowth, typename Publish>
void GrowNativeCommandSlab(std::unique_lock<Mutex>& lock,
                           std::unique_ptr<Slab>& candidate,
                           NeedsGrowth&& needs_growth, Publish&& publish) {
  if (!needs_growth()) return;
  lock.unlock();
  candidate.reset(new Slab);
  lock.lock();
  if (needs_growth()) publish(candidate);
  // If publication was unnecessary the caller destroys the candidate only
  // after the lock's lifetime ends. If allocation or reserve throws, the
  // unique_ptr owns the slab until the caller unwinds.
}

}  // namespace rex::graphics::gta4_native
