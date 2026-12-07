#include "native_diagnostic_counters.h"

#include <array>
#include <cassert>
#include <thread>
#include <vector>

using rex::graphics::gta4_native::ConsumeNonzeroDiagnosticCounter;

int main() {
  std::array<std::atomic<uint32_t>, 4096> counters{};
  assert(ConsumeNonzeroDiagnosticCounter(counters[0]) == 0);
  counters[13].store(17, std::memory_order_relaxed);
  assert(ConsumeNonzeroDiagnosticCounter(counters[13]) == 17);
  assert(ConsumeNonzeroDiagnosticCounter(counters[13]) == 0);
  std::atomic<unsigned> active{4};
  std::vector<std::thread> producers;
  for (unsigned p = 0; p < 4; ++p) {
    producers.emplace_back([&, p] {
      for (unsigned i = 0; i < 100000; ++i) {
        counters[(i % 23) * 113 + p].fetch_add(1, std::memory_order_relaxed);
      }
      active.fetch_sub(1, std::memory_order_release);
    });
  }
  uint64_t sum = 0;
  while (active.load(std::memory_order_acquire)) {
    for (auto& counter : counters) sum += ConsumeNonzeroDiagnosticCounter(counter);
  }
  for (auto& t : producers) t.join();
  for (auto& counter : counters) sum += ConsumeNonzeroDiagnosticCounter(counter);
  assert(sum == 400000);
}
