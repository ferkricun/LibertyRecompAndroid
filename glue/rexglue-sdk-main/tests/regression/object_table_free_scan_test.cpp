#include "object_table_free_scan.h"

#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

using rex::system::util::ObjectTableFreeScan;

static bool Original(const std::vector<uint8_t>& entries, uint32_t anchor,
                     uint32_t* out, uint64_t& probes) {
  const uint32_t capacity = static_cast<uint32_t>(entries.size());
  uint32_t slot = anchor, count = 0;
  while (count < capacity) {
    ++probes;
    if (!entries[slot]) {
      *out = slot;
      return true;
    }
    ++count;
    slot = (slot + 1) % capacity;
    if (slot == 0) {
      ++count;
      ++slot;
    }
  }
  return false;
}

int main() {
  std::mt19937 rng(123456);
  uint64_t old_probes = 0, new_probes = 0;
  for (uint32_t trial = 0; trial < 200; ++trial) {
    const uint32_t capacity = 1 + rng() % 512;
    uint32_t anchor = rng() % capacity;
    std::vector<uint8_t> entries(capacity);
    ObjectTableFreeScan scan;
    for (uint32_t step = 0; step < 10000; ++step) {
      const uint32_t slot = rng() % capacity;
      switch (rng() % 10) {
        case 0: case 1: case 2:
          entries[slot] = 0;
          scan.Freed(capacity, anchor, slot);
          break;
        case 3:
          // RestoreHandle occupies entries without freeing any.
          entries[slot] = 1;
          break;
        case 4:
          if ((rng() & 127) == 0) {
            // Bulk purge / restore / resize invalidates the known prefix.
            for (auto& e : entries) e = rng() & 1;
            anchor = rng() % capacity;
            scan.Reset();
          }
          break;
        default: {
          uint32_t a = UINT32_MAX, b = UINT32_MAX;
          const bool original = Original(entries, anchor, &a, old_probes);
          const bool optimized = scan.Find(capacity, anchor, [&](uint32_t i) {
            ++new_probes;
            return entries[i] != 0;
          }, &b);
          assert(original == optimized && a == b);
          if (optimized) entries[b] = 1;
          break;
        }
      }
    }
  }
  std::printf("2 million randomized operations: old probes=%llu new probes=%llu\n",
              static_cast<unsigned long long>(old_probes),
              static_cast<unsigned long long>(new_probes));
  for (uint32_t anchor : {0u, 1u, 8192u, 16383u}) {
    std::vector<uint8_t> entries(16384);
    ObjectTableFreeScan scan;
    uint64_t old_count = 0, new_count = 0;
    for (;;) {
      uint32_t a = UINT32_MAX, b = UINT32_MAX;
      const bool original = Original(entries, anchor, &a, old_count);
      const bool optimized = scan.Find(16384, anchor, [&](uint32_t i) {
        ++new_count;
        return entries[i] != 0;
      }, &b);
      assert(original == optimized && a == b);
      if (!optimized) break;
      entries[b] = 1;
    }
    std::printf("full table, anchor=%u: old probes=%llu new probes=%llu\n", anchor,
                static_cast<unsigned long long>(old_count),
                static_cast<unsigned long long>(new_count));
    assert(new_count <= 16384);
  }
}
