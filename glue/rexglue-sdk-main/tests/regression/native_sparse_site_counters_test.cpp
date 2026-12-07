#include "native_sparse_site_counters.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <string_view>
#include <thread>
#include <vector>
using rex::graphics::gta4_native::NativeSparseSiteCounters;

template <size_t N> struct Previous {
  std::array<std::atomic<uint32_t>, N> counts{};
  void Increment(size_t i) { counts[i].fetch_add(1, std::memory_order_relaxed); }
  template <typename Emit> void Drain(Emit&& emit) {
    for (size_t i = 0; i < N; ++i) {
      if (!counts[i].load(std::memory_order_relaxed)) continue;
      auto n = counts[i].exchange(0, std::memory_order_relaxed);
      if (n) emit(i, n);
    }
  }
};
static void Test() {
  constexpr size_t N = 40003;
  NativeSparseSiteCounters<N> sparse;
  Previous<N> previous;
  std::mt19937 rng(42);
  using Entry = std::pair<size_t, uint32_t>;
  std::vector<Entry> a, b;
  for (int round = 0; round < 2000; ++round) {
    const unsigned count = rng() % 2500;
    for (unsigned i = 0; i < count; ++i) {
      const size_t site = i % 5 == 0 ? N - 1 : rng() % N;
      previous.Increment(site); sparse.Increment(site);
    }
    a.clear(); b.clear();
    previous.Drain([&](size_t i, uint32_t n) { a.emplace_back(i, n); });
    sparse.Drain([&](size_t i, uint32_t n) { b.emplace_back(i, n); });
    assert(a == b);
    sparse.Drain([](size_t, uint32_t) { assert(false); });
  }
  std::array<uint64_t, N> expected{}, actual{};
  constexpr unsigned Writers = 4, Iterations = 400000;
  std::array<std::thread, Writers> writers;
  std::atomic<unsigned> done{0};
  auto site_for = [](unsigned w, unsigned i) -> size_t {
    return i % 3 == 0 ? N - 1 : (i % 3 == 1 ? (i + w) % 65 : (i * 127u + w) % N);
  };
  for (unsigned w = 0; w < Writers; ++w) {
    for (unsigned i = 0; i < Iterations; ++i) ++expected[site_for(w, i)];
    writers[w] = std::thread([&, w] {
      for (unsigned i = 0; i < Iterations; ++i) sparse.Increment(site_for(w, i));
      done.fetch_add(1, std::memory_order_release);
    });
  }
  auto collect = [&](size_t i, uint32_t n) { assert(i < N); actual[i] += n; };
  while (done.load(std::memory_order_acquire) != Writers) sparse.Drain(collect);
  for (auto& w : writers) w.join();
  sparse.Drain(collect);
  sparse.Drain([](size_t, uint32_t) { assert(false); });
  assert(actual == expected);
  std::cout << "2000 differential windows and " << Writers * Iterations << " concurrent increments passed\n";
}
template <class Counters> static double Bench(const std::vector<size_t>& sites, unsigned count, unsigned windows, uint64_t& sum) {
  Counters c;
  sum = 0;
  auto start = std::chrono::steady_clock::now();
  for (unsigned w = 0; w < windows; ++w) {
    for (unsigned i = 0; i < count; ++i) c.Increment(sites[i]);
    c.Drain([&](size_t i, uint32_t n) { sum += (i+1)*uint64_t(n); });
  }
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-start).count();
}
int main(int argc, char** argv) {
  Test();
  if (argc < 2 || std::string_view(argv[1]) != "bench") return 0;
  constexpr size_t N = 65536;
  std::mt19937 rng(123);
  for (unsigned distinct : {16u, 128u, 4096u, 65536u}) {
    const unsigned count = distinct == 65536 ? 65536 : 8192;
    std::vector<size_t> sites(count);
    for (auto& i : sites) i = (rng() % distinct) * (N / distinct);
    std::vector<double> old, next;
    uint64_t reference = 0;
    for (unsigned trial = 0; trial < 7; ++trial) for (unsigned j = 0; j < 2; ++j) {
      uint64_t checksum;
      bool optimized = (trial+j)%2;
      double time = optimized ? Bench<NativeSparseSiteCounters<N>>(sites,count,256,checksum) : Bench<Previous<N>>(sites,count,256,checksum);
      if (!trial && !j) reference = checksum;
      assert(checksum == reference);
      (optimized ? next : old).push_back(time);
    }
    std::sort(old.begin(),old.end()); std::sort(next.begin(),next.end());
    std::cout << distinct << " potential sites: " << old[3] << " -> " << next[3] << " ms\n";
  }
}
