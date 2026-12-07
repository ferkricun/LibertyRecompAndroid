#pragma once

#include <cstdint>

namespace rex::kernel::xboxkrnl::detail {

// Called only after the uncontended acquisition has failed. Poll with reads,
// not repeated exclusive operations on an occupied word. Keep the original
// acquire CAS as the only operation that can grant ownership.
template <typename Held, typename Acquire, typename Relax, typename Yield,
          typename Backoff, typename Report>
void WaitForGuestSpinlock(uint32_t spin_rounds, bool backoff_enabled, Held held,
                          Acquire acquire, Relax relax, Yield yield,
                          Backoff backoff, Report report) {
  uint32_t rounds = 0;
  uint32_t yields = 0;
  uint32_t pending = 0;
  for (;;) {
    // Batch the diagnostic RMW, including during a long wait.
    if (++pending == 64) {
      report(pending);
      pending = 0;
    }
    if (rounds < spin_rounds) {
      ++rounds;
      for (unsigned i = 0; i < 32 && held(); ++i) relax();
    } else if (held()) {
      if (backoff_enabled && yields == 8) {
        backoff();
        yields = 0;
      } else {
        yield();
        if (backoff_enabled) ++yields;
      }
    }
    // The observation can race other waiters; the CAS must still decide.
    if (!held() && acquire()) {
      if (pending) report(pending);
      return;
    }
  }
}

}  // namespace rex::kernel::xboxkrnl::detail
