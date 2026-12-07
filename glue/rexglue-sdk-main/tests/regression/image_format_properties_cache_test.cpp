#include "image_format_properties_cache.h"

#include <atomic>
#include <cassert>
#include <cstdio>
#include <random>
#include <thread>
#include <vector>

using namespace rex::ui::vulkan;
struct Properties {
  std::array<uint32_t, 5> words{};
  uint64_t device = 0;
  bool operator==(const Properties&) const = default;
};

static Properties Expected(const ImageFormatQueryKey& key, uint64_t device) {
  return {key, device};
}

int main() {
  ImageFormatPropertiesCache<Properties> cache;
  ImageFormatPropertiesCache<Properties> other_device;
  const ImageFormatQueryKey key{37, 1, 0, 4, 0};
  Properties out{};
  unsigned queries = 0;
  for (unsigned i = 0; i < 100000; ++i) {
    assert(cache.Get(key, out, [&](Properties& p) {
      ++queries; p = Expected(key, 1); return true;
    }));
    assert(out == Expected(key, 1));
  }
  assert(queries == 1);
  assert(other_device.Get(key, out, [&](Properties& p) { p = Expected(key, 2); return true; }));
  assert(out == Expected(key, 2));
  assert(cache.Get(key, out, [&](Properties&) { assert(false); return false; }));
  assert(out == Expected(key, 1));

  // Force all keys into the same slot. Failed queries may not poison either
  // the old entry or a later successful query for the failed key.
  ImageFormatPropertiesCache<Properties, 1> collision;
  for (uint32_t i = 0; i < 10000; ++i) {
    ImageFormatQueryKey a{i, 1, 2, 4, 8}, b{i, 1, 2, 4, 16};
    assert(collision.Get(a, out, [&](Properties& p) { p = Expected(a, 1); return true; }));
    assert(!collision.Get(b, out, [&](Properties&) { return false; }));
    assert(collision.Get(a, out, [&](Properties&) { assert(false); return false; }));
    assert(out == Expected(a, 1));
    assert(collision.Get(b, out, [&](Properties& p) { p = Expected(b, 1); return true; }));
    assert(out == Expected(b, 1));
  }

  // All five query dimensions, many collisions and concurrent access.
  std::atomic<unsigned> misses{0};
  std::vector<std::thread> workers;
  for (unsigned t = 0; t < 8; ++t) {
    workers.emplace_back([&, t] {
      std::mt19937 rng(0x821900u + t);
      for (unsigned i = 0; i < 125000; ++i) {
        ImageFormatQueryKey k{};
        for (auto& v : k) v = uint32_t(rng() % 7);
        Properties value{};
        assert(cache.Get(k, value, [&](Properties& p) {
          ++misses; p = Expected(k, 1); return true;
        }));
        assert(value == Expected(k, 1));
      }
    });
  }
  for (auto& worker : workers) worker.join();
  assert(misses > 0);
  std::printf("100000 identical calls: %u driver queries; 10000 collision cases; 1000000 concurrent lookups passed\n", queries);
}
