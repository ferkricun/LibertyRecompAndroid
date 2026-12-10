#include "native_texture_duplicate_probe.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
using namespace rex::graphics::gta4_native;
int main() {
  std::mt19937 rng(1204);
  for (unsigned trial = 0; trial < 20000; ++trial) {
    std::vector<std::vector<uint8_t>> storage;
    std::vector<NativeTexturePayloadView> views;
    const unsigned count = 2 + rng() % 40;
    storage.reserve(count);
    for (unsigned i = 0; i < count; ++i) {
      const unsigned group = rng() % 5;
      const size_t size = 1 + group * 7;
      storage.emplace_back(size, uint8_t(group));
      views.push_back({group, storage.back().data(), size});
      if (rng() % 3 == 0) views.push_back(views.back());
    }
    std::shuffle(views.begin(), views.end(), rng);
    uint64_t bytes = 0, dup = 0;
    size_t groups = 0;
    bool seen[5]{};
    for (const auto& v : storage) {
      bytes += v.size();
      if (seen[v.front()]) dup += v.size();
      else { seen[v.front()] = true; ++groups; }
    }
    auto full = ProbeNativeTextureDuplicates(views, UINT64_MAX);
    assert(full.unique_storage == count && full.sampled_bytes == bytes);
    assert(full.duplicate_count == count - groups && full.duplicate_bytes == dup);
    assert(full.compared_bytes == dup && !full.skipped_budget);
    const uint64_t budget = rng() % 200;
    auto bounded = ProbeNativeTextureDuplicates(views, budget);
    assert(bounded.unique_storage == count && bounded.sampled_bytes == bytes);
    assert(bounded.duplicate_bytes <= dup && bounded.compared_bytes <= budget);
    assert(bounded.duplicate_count + bounded.skipped_budget == count - groups);
  }
  uint8_t a[] = {1,2,3}, b[] = {1,2,4};
  NativeTexturePayloadView collision[] = {{3,a,3},{3,b,3},{3,a,3},{3,nullptr,0}};
  auto stats = ProbeNativeTextureDuplicates(collision, 100);
  assert(stats.unique_storage == 2 && stats.duplicate_bytes == 0 && stats.compared_bytes == 3);
  std::puts("20000 duplicate/alias/budget cases and collision check passed");
}
