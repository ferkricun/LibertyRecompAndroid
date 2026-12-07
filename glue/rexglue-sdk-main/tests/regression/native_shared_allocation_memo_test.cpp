#include "native_shared_allocation_memo.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <unordered_map>

struct Allocation {
  uint64_t buffer = 0, offset = 0, address = 0;
  const uint8_t* mapping = nullptr;
  const uint8_t* host_data = nullptr;
  bool operator==(const Allocation&) const = default;
};
struct Arena {
  std::unordered_map<unsigned, uint64_t> keys;
  std::unordered_map<uint64_t, Allocation> allocations;
  uint64_t identity = 0, next = 1, generation = 1;
  unsigned last_key = 0;
  NativeSharedAllocationMemo<Allocation> memo;
  unsigned lookups = 0, uploads = 0;
  std::array<uint8_t, 256> storage{};
  void reset() {
    keys.clear(); allocations.clear(); identity = 0; next = 1;
    ++generation; memo.Invalidate();
  }
  bool bind(unsigned key, bool enabled, bool fail, bool optimized, Allocation& out) {
    const bool hit = identity && enabled && key == last_key;
    uint64_t id = identity;
    if (!hit) {
      auto [i, inserted] = keys.try_emplace(key, next);
      if (inserted) ++next;
      id = i->second;
      last_key = key; identity = id; memo.Invalidate();
    }
    const bool allocation_hit = optimized && hit && memo.TryGet(out);
    if (!allocation_hit) {
      ++lookups;
      const auto i = allocations.find(id);
      if (i != allocations.end()) out = i->second;
      else {
        if (fail) return false;
        ++uploads;
        out = {generation, id, generation * 1000 + id, &storage[id], &storage[id]};
        allocations.emplace(id, out);
      }
      if (optimized) memo.Remember(out);
    }
    return true;
  }
};
int main() {
  Arena before, after;
  std::mt19937 rng(4812);
  unsigned key = 0, checks = 0;
  for (unsigned i=0; i<1000000; ++i) {
    if (rng()%101==0) { before.reset(); after.reset(); }
    if (rng()%4==0) key = rng()%64;
    const bool enabled = rng()%10!=0, fail = rng()%7==0;
    Allocation a{}, b{};
    const bool x = before.bind(key, enabled, fail, false, a);
    const bool y = after.bind(key, enabled, fail, true, b);
    assert(x==y);
    if(x) {
      assert(a.buffer==b.buffer && a.offset==b.offset && a.address==b.address);
      assert(a.mapping-before.storage.data()==b.mapping-after.storage.data());
      assert(a.host_data-before.storage.data()==b.host_data-after.storage.data());
    }
    assert(before.identity==after.identity && before.next==after.next);
    assert(before.uploads==after.uploads);
    ++checks;
  }
  assert(after.lookups<before.lookups);
  std::printf("%u comparisons, original lookups %u, memo lookups %u, identical uploads %u\n",
              checks,before.lookups,after.lookups,after.uploads);
}
