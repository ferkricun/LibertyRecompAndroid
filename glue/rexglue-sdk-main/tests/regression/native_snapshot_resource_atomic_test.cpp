#include "native_snapshot_resource_atomic.h"
#include "native_snapshot_resource.h"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <memory>
#include <thread>
#include <unordered_set>
#include <vector>

using rex::graphics::gta4_native::NativeAtomicSnapshotResource;
using rex::graphics::gta4_native::NativeSnapshotResource;

struct Item {
  void* ptr;
  size_t bytes;
  size_t alignment;
  unsigned char tag;
};

// Each retirement thread receives a disjoint set. Atomics publish items
// and ensure the owner does not overwrite an unconsumed queue slot.
struct Queue {
  std::array<Item, 256> slots{};
  std::atomic<size_t> write{0}, read{0};
  void Push(Item item) {
    const size_t w = write.load(std::memory_order_relaxed);
    while (w - read.load(std::memory_order_acquire) == slots.size())
      std::this_thread::yield();
    slots[w % slots.size()] = item;
    write.store(w + 1, std::memory_order_release);
  }
  Item Pop() {
    const size_t r = read.load(std::memory_order_relaxed);
    while (r == write.load(std::memory_order_acquire)) std::this_thread::yield();
    const Item item = slots[r % slots.size()];
    read.store(r + 1, std::memory_order_release);
    return item;
  }
};

template <class Resource>
double Run(size_t count, size_t threads) {
  Resource resource;
  std::array<Queue, 4> queues;
  std::vector<std::thread> workers;
  const auto start = std::chrono::steady_clock::now();
  for (size_t t = 0; t < threads; ++t) workers.emplace_back([&, t] {
    for (size_t i = t; i < count; i += threads) {
      const auto item = queues[t].Pop();
      auto* p = static_cast<unsigned char*>(item.ptr);
      for (size_t j = 0; j < item.bytes; ++j) assert(p[j] == item.tag);
      resource.deallocate(p, item.bytes, item.alignment);
    }
  });
  constexpr size_t sizes[]{1, 32, 63, 80, 128, 256, 512, 768, 1024, 0, 19};
  for (size_t i = 0; i < count; ++i) {
    const size_t bytes = sizes[i % 11], alignment = i % 13 == 0 ? 64 : 16;
    const auto tag = static_cast<unsigned char>(i * 17 + 3);
    auto* p = resource.allocate(bytes, alignment);
    assert(reinterpret_cast<uintptr_t>(p) % alignment == 0);
    std::memset(p, tag, bytes);
    queues[i % threads].Push({p, bytes, alignment, tag});
  }
  for (auto& worker : workers) worker.join();
  // Real allocate_shared control-block lifetimes, retired by another thread.
  struct Object { std::array<int, 32> data{}; };
  std::vector<std::shared_ptr<Object>> owners;
  for (int i = 0; i < 10000; ++i) {
    auto obj = std::allocate_shared<Object>(std::pmr::polymorphic_allocator<Object>(&resource));
    obj->data.fill(i);
    owners.push_back(std::move(obj));
  }
  std::thread retire([&] {
    for (int i = 0; i < 10000; ++i) {
      assert(owners[i]->data[31] == i);
      owners[i].reset();
    }
  });
  retire.join();
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static void DistinctLiveChunks() {
  NativeAtomicSnapshotResource resource;
  std::vector<Item> live;
  std::unordered_set<void*> pointers;
  for (size_t i = 0; i < 100000; ++i) {
    const size_t bytes = (i % 12 + 1) * 17;
    const size_t alignment = i % 7 ? 16 : 64;
    auto* ptr = resource.allocate(bytes, alignment);
    assert(pointers.insert(ptr).second);
    assert(reinterpret_cast<uintptr_t>(ptr) % alignment == 0);
    live.push_back({ptr, bytes, alignment, 0});
  }
  for (const auto& item : live) resource.deallocate(item.ptr, item.bytes, item.alignment);
}

int main(int argc, char**) {
  DistinctLiveChunks();
  for (size_t threads : {1, 2, 4}) {
    if (argc == 1) {
      Run<NativeAtomicSnapshotResource>(400000, threads);
      std::printf("%zu retirement threads: passed\n", threads);
      continue;
    }
    std::array<double, 5> old{}, atomic{};
    for (size_t trial = 0; trial < old.size(); ++trial) {
      if (trial % 2) {
        atomic[trial] = Run<NativeAtomicSnapshotResource>(400000, threads);
        old[trial] = Run<NativeSnapshotResource>(400000, threads);
      } else {
        old[trial] = Run<NativeSnapshotResource>(400000, threads);
        atomic[trial] = Run<NativeAtomicSnapshotResource>(400000, threads);
      }
    }
    std::sort(old.begin(), old.end());
    std::sort(atomic.begin(), atomic.end());
    std::printf("%zu retirement threads: old %.2f ms, atomic %.2f ms\n", threads, old[2], atomic[2]);
  }
}
