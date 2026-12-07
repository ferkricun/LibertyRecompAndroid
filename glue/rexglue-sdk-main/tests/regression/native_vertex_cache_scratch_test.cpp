#include "native_vertex_cache.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <random>

using namespace rex::graphics::gta4_native;

template <typename Index>
void TestReuse() {
  NativeVertexCacheScratch scratch;
  std::mt19937 rng(9812);
  for (unsigned n = 0; n < 700; ++n) {
    const unsigned count = 1 + rng() % 350;
    const unsigned span = 1 + rng() % 500;
    std::vector<Index> input(count * 3), fresh(count * 3), reused(count * 3);
    for (auto& x : input) x = Index(rng() % span + 17);
    assert(OptimizeTriangleListForVertexCache(input.data(), count, fresh.data()));
    assert(OptimizeTriangleListForVertexCache(input.data(), count, reused.data(), scratch));
    assert(fresh == reused);
    std::vector<std::array<Index, 3>> before, after;
    for (unsigned i = 0; i < count; ++i) {
      before.push_back({input[3*i], input[3*i+1], input[3*i+2]});
      after.push_back({reused[3*i], reused[3*i+1], reused[3*i+2]});
    }
    std::sort(before.begin(), before.end());
    std::sort(after.begin(), after.end());
    assert(before == after);
    if (n % 17 == 0) scratch.TrimIfOversized(0);
  }
}

int main() {
  TestReuse<uint16_t>();
  TestReuse<uint32_t>();
  NativeVertexCacheScratch scratch;
  uint32_t input[] = {0, UINT32_MAX, 1}, out[] = {9, 9, 9};
  assert(!OptimizeTriangleListForVertexCache(input, 1, out, scratch));
  assert(out[0] == 9 && out[1] == 9 && out[2] == 9);
  assert(!OptimizeTriangleListForVertexCache(input, UINT32_MAX, out, scratch));
  scratch.adjacency.resize(3000000);
  assert(scratch.RetainedBytes() > 8 * 1024 * 1024);
  scratch.TrimIfOversized();
  assert(scratch.RetainedBytes() == 0);
}
