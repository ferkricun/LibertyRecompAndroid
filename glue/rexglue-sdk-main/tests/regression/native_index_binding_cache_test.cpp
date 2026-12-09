#include "native_draw_state_cache.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
using rex::graphics::gta4_native::NativeDrawStateCache;
int main() {
  NativeDrawStateCache<2> cache;
  assert(cache.UpdateIndexBuffer(1, 2, 0, 0));
  assert(!cache.UpdateIndexBuffer(1, 2, 0, 0));
  assert(cache.UpdateIndexBuffer(1, 2, 0, 1));
  assert(cache.UpdateIndexBuffer(1, 2, 4, 1));
  assert(cache.UpdateIndexBuffer(1, 3, 4, 1));
  assert(cache.UpdateIndexBuffer(2, 3, 4, 1));
  assert(cache.UpdatePipeline(9));
  assert(!cache.UpdateIndexBuffer(2, 3, 4, 1));
  cache.Reset();
  assert(cache.UpdateIndexBuffer(2, 3, 4, 1));
  std::mt19937 rng(84);
  std::array<uint64_t, 4> expected{};
  bool valid = false;
  cache.Reset();
  for (int i = 0; i < 100000; ++i) {
    if (rng()%13 == 0) { cache.Reset(); valid = false; }
    auto key = expected;
    if (rng()%2 == 0) key[rng()%4] = rng()%100;
    bool enabled = rng()%2 == 0;
    bool changed = cache.UpdateIndexBuffer(key[0], key[1], key[2], uint32_t(key[3]));
    bool emit = changed || !enabled;
    assert(emit == (!valid || key != expected || !enabled));
    expected = key; valid = true;
  }
  std::puts("100000 index binding cache transitions passed");
}
