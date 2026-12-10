#include "native_idle_snapshot_slab.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>

using rex::graphics::gta4_native::TryDetachIdleSnapshotSlab;
struct alignas(16) Chunk { std::array<unsigned char, 32> data{}; };
static void* List(const std::vector<void*>& nodes) {
  void* head = nullptr;
  for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
    std::memcpy(*it, &head, sizeof(head));
    head = *it;
  }
  return head;
}
static std::vector<void*> Read(void* head) {
  std::vector<void*> nodes;
  while (head) {
    assert(nodes.size() < 256);
    nodes.push_back(head);
    std::memcpy(&head, head, sizeof(head));
  }
  return nodes;
}
int main() {
  std::mt19937 rng(0x51ab);
  size_t accepted = 0, rejected = 0;
  for (size_t trial = 0; trial < 100000; ++trial) {
    std::array<Chunk, 192> chunks{};
    std::vector<void*> local, returned, expected_local, expected_returned;
    std::vector<size_t> order(192);
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::shuffle(order.begin(), order.end(), rng);
    size_t candidate_count = 0, other_count = 0;
    const size_t omit = trial % 5 == 0 ? rng() % 64 : 192;
    const size_t reserve = trial % 7 == 0 ? 128 : 64;
    const size_t limit = trial % 11 == 0 ? 63 : 32768;
    for (size_t i : order) {
      if (i == omit || (i >= 64 && rng() % 4 == 0)) continue;
      void* p = &chunks[i];
      bool use_local = rng() % 2;
      (use_local ? local : returned).push_back(p);
      if (i < 64) ++candidate_count;
      else {
        ++other_count;
        (use_local ? expected_local : expected_returned).push_back(p);
      }
    }
    void* l = List(local), *r = List(returned);
    const bool expected = candidate_count == 64 && other_count >= reserve &&
                          local.size() + returned.size() <= limit;
    const bool actual = TryDetachIdleSnapshotSlab(l, r, chunks.data(), sizeof(Chunk), reserve, limit);
    assert(actual == expected);
    assert(Read(l) == (expected ? expected_local : local));
    assert(Read(r) == (expected ? expected_returned : returned));
    if (actual) ++accepted; else ++rejected;
  }
  // A candidate duplicated between both heads must not be detached.
  std::array<Chunk, 64> chunks{};
  std::vector<void*> all;
  for (auto& chunk : chunks) all.push_back(&chunk);
  void* l = List(all), *r = l;
  assert(!TryDetachIdleSnapshotSlab(l, r, chunks.data(), sizeof(Chunk), 0));
  assert(Read(l) == all && Read(r) == all);
  std::printf("accepted=%zu rejected=%zu\n", accepted, rejected);
}
