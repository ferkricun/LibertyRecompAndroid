#include "native_texture_eviction_index.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <list>
#include <random>
#include <type_traits>
#include <vector>

using rex::graphics::gta4_native::NativeTextureEvictionIndex;

// Original implementation: compare exact return values and round-robin order.
class Original {
 public:
  bool Insert(uint64_t generation) {
    if (!generation || positions_.contains(generation)) return false;
    auto node = generations_.insert(generations_.end(), generation);
    positions_.emplace(generation, node);
    return true;
  }
  bool Erase(uint64_t generation) {
    auto found = positions_.find(generation);
    if (found == positions_.end()) return false;
    generations_.erase(found->second);
    positions_.erase(found);
    return true;
  }
  std::optional<uint64_t> Next() {
    if (generations_.empty()) return std::nullopt;
    const uint64_t value = generations_.front();
    generations_.splice(generations_.end(), generations_, generations_.begin());
    return value;
  }
  size_t size() const { return generations_.size(); }
  bool empty() const { return generations_.empty(); }
  void clear() { positions_.clear(); generations_.clear(); }
 private:
  std::list<uint64_t> generations_;
  std::unordered_map<uint64_t, std::list<uint64_t>::iterator> positions_;
};

static_assert(!std::is_copy_constructible_v<NativeTextureEvictionIndex>);
static_assert(!std::is_move_constructible_v<NativeTextureEvictionIndex>);

static void CheckCycle(Original& old, NativeTextureEvictionIndex& ring) {
  assert(old.size() == ring.size());
  assert(old.empty() == ring.empty());
  for (size_t i = 0; i < old.size(); ++i) assert(old.Next() == ring.Next());
  if (old.empty()) assert(old.Next() == ring.Next());
}

static void Differential() {
  Original old;
  NativeTextureEvictionIndex ring;
  assert(old.Insert(0) == ring.Insert(0));
  assert(old.Erase(0) == ring.Erase(0));
  CheckCycle(old, ring);
  // Force multiple hash table rehashes with live links and a rotated head.
  for (uint64_t i = 1; i <= 65536; ++i) {
    assert(old.Insert(i) == ring.Insert(i));
    if (i % 7 == 0) assert(old.Next() == ring.Next());
  }
  CheckCycle(old, ring);
  for (uint64_t i = 1; i <= 65536; ++i) {
    assert(old.Erase(i) == ring.Erase(i));
    if (i % 3 == 0) assert(old.Next() == ring.Next());
  }
  CheckCycle(old, ring);
  std::mt19937_64 rng(0x9f35b7);
  for (size_t i = 0; i < 2000000; ++i) {
    const uint64_t key = i % 11 == 0 ? rng() : rng() % 2048;
    switch (rng() % 16) {
      case 0: case 1: case 2: case 3: case 4: case 5:
        assert(old.Insert(key) == ring.Insert(key)); break;
      case 6: case 7: case 8: case 9: case 10: case 11:
        assert(old.Erase(key) == ring.Erase(key)); break;
      case 12: case 13: case 14:
        assert(old.Next() == ring.Next()); break;
      default:
        if (i % 113 == 0) { old.clear(); ring.clear(); }
        else assert(old.Next() == ring.Next());
    }
    assert(old.size() == ring.size());
    assert(old.empty() == ring.empty());
    if (i % 2048 == 0) CheckCycle(old, ring);
  }
  CheckCycle(old, ring);
  old.clear(); ring.clear(); CheckCycle(old, ring);
  assert(old.Insert(UINT64_MAX) == ring.Insert(UINT64_MAX));
  assert(old.Next() == ring.Next());
  assert(old.Erase(UINT64_MAX) == ring.Erase(UINT64_MAX));
  CheckCycle(old, ring);
}

template<class Index>
static double Bench(size_t live, size_t churn, size_t visits, uint64_t& checksum) {
  Index index;
  for (uint64_t i = 1; i <= live; ++i) index.Insert(i);
  uint64_t next = live + 1, erase = 1;
  const auto start = std::chrono::steady_clock::now();
  for (size_t f = 0; f < 4000; ++f) {
    for (size_t i = 0; i < churn; ++i) {
      checksum += index.Erase(erase++);
      checksum += index.Insert(next++);
    }
    for (size_t i = 0; i < visits; ++i) checksum += index.Next().value_or(0);
  }
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

int main(int argc, char**) {
  Differential();
  std::puts("exact-order differential passed");
  if (argc == 1) return 0;
  for (size_t live : {size_t(320), size_t(4096), size_t(32768)}) {
    for (size_t churn : {size_t(16), size_t(160)}) {
      for (size_t trial = 0; trial < 5; ++trial) {
        uint64_t a = 0, b = 0;
        double x, y;
        if (trial % 2) {
          y = Bench<NativeTextureEvictionIndex>(live, churn, 128, b);
          x = Bench<Original>(live, churn, 128, a);
        } else {
          x = Bench<Original>(live, churn, 128, a);
          y = Bench<NativeTextureEvictionIndex>(live, churn, 128, b);
        }
        assert(a == b);
        std::printf("%zu %zu %.3f %.3f\n", live, churn, x, y);
      }
    }
  }
}
