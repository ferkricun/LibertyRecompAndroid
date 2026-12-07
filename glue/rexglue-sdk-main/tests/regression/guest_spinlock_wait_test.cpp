#include "guest_spinlock_wait.h"

#include <atomic>
#include <cassert>
#include <thread>
#include <vector>

using rex::kernel::xboxkrnl::detail::WaitForGuestSpinlock;

int main() {
  // A lock released during the short spin does not call the scheduler.
  {
    int polls = 0, cas = 0, relaxes = 0, reports = 0;
    WaitForGuestSpinlock(64, true, [&] { return ++polls <= 3; },
                         [&] { ++cas; return true; }, [&] { ++relaxes; },
                         [] { assert(false); }, [] { assert(false); },
                         [&](unsigned n) { reports += n; });
    assert(cas == 1 && relaxes == 3 && reports == 1);
  }
  // A prolonged wait must not issue CAS on an occupied word, and publishes
  // counters even before acquisition. The backoff is only after eight yields.
  {
    bool held = true;
    unsigned yields = 0, sleeps = 0, cas = 0, reports = 0, batches = 0;
    WaitForGuestSpinlock(0, true, [&] { return held; },
                         [&] { assert(!held); ++cas; return true; },
                         [] { assert(false); }, [&] { ++yields; }, [&] {
                           assert(yields == (sleeps + 1) * 8);
                           if (++sleeps == 10) held = false;
                         }, [&](unsigned n) { reports += n; ++batches; });
    assert(yields == 80 && sleeps == 10 && cas == 1);
    assert(reports == 90 && batches == 2);
  }
  // A racing acquisition must retry even when the read observed a free lock.
  {
    unsigned attempts = 0, reports = 0;
    WaitForGuestSpinlock(0, false, [] { return false; },
                         [&] { return ++attempts == 3; },
                         [] { assert(false); }, [] { assert(false); },
                         [] { assert(false); }, [&](unsigned n) { reports += n; });
    assert(attempts == 3 && reports == 3);
  }
  // Disabling backoff preserves scheduler yields without sleep.
  {
    unsigned yields = 0, reports = 0;
    WaitForGuestSpinlock(0, false, [&] { return yields < 100; }, [] { return true; },
                         [] { assert(false); }, [&] { ++yields; },
                         [] { assert(false); }, [&](unsigned n) { reports += n; });
    assert(yields == 100 && reports == 100);
  }
  // Real contention: acquire/release ordering and exclusive ownership.
  std::atomic<unsigned> lock{0};
  unsigned total = 0;
  std::vector<std::thread> workers;
  for (unsigned id = 1; id <= 6; ++id) {
    workers.emplace_back([&, id] {
      auto acquire = [&] {
        unsigned expected = 0;
        return lock.compare_exchange_strong(expected, id, std::memory_order_acquire,
                                             std::memory_order_relaxed);
      };
      for (unsigned i = 0; i < 20000; ++i) {
        if (!acquire()) {
          WaitForGuestSpinlock(8, true, [&] { return lock.load(std::memory_order_relaxed) != 0; },
                               acquire, [] {}, [] { std::this_thread::yield(); },
                               [] { std::this_thread::yield(); }, [](unsigned) {});
        }
        assert(lock.load(std::memory_order_relaxed) == id);
        ++total;
        lock.store(0, std::memory_order_release);
      }
    });
  }
  for (auto& t : workers) t.join();
  assert(total == 120000 && lock.load() == 0);
}
