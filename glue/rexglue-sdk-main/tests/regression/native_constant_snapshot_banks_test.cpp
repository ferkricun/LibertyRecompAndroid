#include "native_constant_snapshot_banks.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>
#include <unordered_set>
#include <utility>
using namespace rex::graphics::gta4_native;
using Buffer = NativeConstantSnapshotBank::Buffer;

// Original global lock and size-list search, without the identical payload
// copy/control block allocation shared by both implementations.
class OldPool {
 public:
  ~OldPool() { for (auto& entry : lists_) for (auto* p : entry.second) delete p; }
  Buffer* Take(size_t size) {
    std::lock_guard lock(mutex_);
    auto& list = Get(size);
    if (list.empty()) return nullptr;
    auto* p = list.back(); list.pop_back(); return p;
  }
  void Return(Buffer* p) {
    std::lock_guard lock(mutex_);
    auto& list = Get(p->size());
    if (list.size() < 8192) list.push_back(p); else delete p;
  }
 private:
  std::vector<Buffer*>& Get(size_t size) {
    for (auto& [s, list] : lists_) if (s == size) return list;
    lists_.emplace_back(size, std::vector<Buffer*>{}); return lists_.back().second;
  }
  std::mutex mutex_;
  std::vector<std::pair<size_t, std::vector<Buffer*>>> lists_;
};
struct NewPool {
  NativeConstantSnapshotBank vertex{4096}, pixel{3584};
  Buffer* Take(size_t size) { return (size == 4096 ? vertex : pixel).Take(); }
  void Return(Buffer* p) { (p->size() == 4096 ? vertex : pixel).Return(p); }
};

static void Check() {
  assert(FindNativeConstantSnapshotBank(4096) != FindNativeConstantSnapshotBank(3584));
  assert(FindNativeConstantSnapshotBank(4096) == FindNativeConstantSnapshotBank(4096));
  assert(!FindNativeConstantSnapshotBank(17));
  for (size_t size : {size_t(4096), size_t(3584)}) {
    NativeConstantSnapshotBank bank(size);
    assert(!bank.Take());
    std::vector<Buffer*> expected;
    for (size_t i = 0; i < NativeConstantSnapshotBank::kCapacity + 9; ++i) {
      auto* p = new Buffer(size);
      if (i < NativeConstantSnapshotBank::kCapacity) expected.push_back(p);
      bank.Return(p);
    }
    while (!expected.empty()) {
      auto* p = bank.Take(); assert(p == expected.back()); expected.pop_back(); delete p;
    }
    assert(!bank.Take());
    bank.Return(new Buffer(17)); assert(!bank.Take());
  }
  // Exercise true concurrent checkout/return with checked exclusive ownership.
  NewPool pool;
  std::mutex owned_mutex;
  std::unordered_set<Buffer*> owned;
  std::array<std::thread, 4> threads;
  for (unsigned t = 0; t < threads.size(); ++t) threads[t] = std::thread([&, t] {
    std::mt19937 rng(1234 + t);
    std::vector<Buffer*> live;
    for (unsigned i = 0; i < 100000; ++i) {
      if (live.empty() || (live.size() < 32 && (rng() & 1))) {
        size_t size = rng() & 1 ? 4096 : 3584;
        auto* p = pool.Take(size); if (!p) p = new Buffer(size);
        assert(p->size() == size);
        { std::lock_guard lock(owned_mutex); assert(owned.insert(p).second); }
        std::fill(p->begin(), p->end(), uint8_t(t)); live.push_back(p);
      } else {
        auto* p = live.back(); live.pop_back();
        assert(std::all_of(p->begin(), p->end(), [&](uint8_t v) {return v == t;}));
        { std::lock_guard lock(owned_mutex); assert(owned.erase(p) == 1); }
        pool.Return(p);
      }
    }
    for (auto* p : live) {
      { std::lock_guard lock(owned_mutex); assert(owned.erase(p) == 1); }
      pool.Return(p);
    }
  });
  for (auto& t : threads) t.join();
  assert(owned.empty());
  puts("Capacity, LIFO, size routing and 400000 concurrent operations passed");
}

template<class Pool> double Bench(unsigned mode) {
  Pool pool;
  for (size_t size : {size_t(4096), size_t(3584)})
    for (unsigned i = 0; i < 64; ++i) pool.Return(new Buffer(size));
  const auto start = std::chrono::steady_clock::now();
  auto run = [&](unsigned t) {
    for (unsigned i = 0; i < 250000; ++i) {
      size_t size = mode == 1 ? (t ? 3584 : 4096) : (i & 1 ? 4096 : 3584);
      auto* p = pool.Take(size); assert(p); pool.Return(p);
    }
  };
  if (!mode) run(0);
  else { std::thread a(run,0), b(run,1); a.join(); b.join(); }
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
}
int main(int argc, char**) {
  Check();
  if (argc < 2) return 0;
  for (unsigned mode = 0; mode < 3; ++mode) {
    std::array<double,7> a{}, b{};
    for (unsigned i = 0; i < a.size(); ++i) {
      if (i&1) {b[i]=Bench<NewPool>(mode);a[i]=Bench<OldPool>(mode);}
      else {a[i]=Bench<OldPool>(mode);b[i]=Bench<NewPool>(mode);}
    }
    std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
    printf("mode %u: %.3f -> %.3f ms\n",mode,a[3],b[3]);
  }
}
