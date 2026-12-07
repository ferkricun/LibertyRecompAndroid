#include "native_last_device_map.h"
#include <cassert>
#include <cstdio>
#include <random>

using rex::graphics::gta4_native::NativeLastDeviceMap;
struct Value {
  explicit Value(uint64_t x) : value(x) {}
  uint64_t value;
};

int main() {
  NativeLastDeviceMap<Value> actual;
  std::unordered_map<uint32_t, Value> expected;
  auto* zero = &actual.GetOrCreate(0, 17);
  for (uint32_t i = 1; i < 100000; ++i) actual.GetOrCreate(i, i);
  assert(&actual.GetOrCreate(0, 99) == zero && zero->value == 17);
  actual.erase(0);
  assert(actual.GetOrCreate(0, 99).value == 99);
  actual.clear();
  assert(actual.GetOrCreate(0, 100).value == 100);
  actual.clear();
  std::mt19937_64 rng(9473);
  uint32_t last = 0;
  for (uint32_t i = 0; i < 2000000; ++i) {
    const uint32_t key = (rng() % 4) ? last : uint32_t(rng() % 4096);
    switch (rng() % 64) {
      case 0: actual.clear(); expected.clear(); break;
      case 1: case 2: actual.erase(key); expected.erase(key); break;
      default: {
        auto& a = actual.GetOrCreate(key, i);
        auto& b = expected.try_emplace(key, i).first->second;
        assert(a.value == b.value);
        a.value += i; b.value += i;
        last = key;
        break;
      }
    }
    if ((i & 4095) == 0) {
      size_t count = 0;
      for (const auto& [k,v] : actual) {
        assert(expected.at(k).value == v.value);
        ++count;
      }
      assert(count == expected.size());
    }
  }
  std::puts("2 million lifecycle/lookup operations and 100000-entry rehash passed");
}
