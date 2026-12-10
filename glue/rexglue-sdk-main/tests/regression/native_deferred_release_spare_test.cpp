#include "native_deferred_release.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>
using namespace rex::graphics::gta4_native;
struct Item {
  std::atomic<unsigned>* destroyed;
  explicit Item(std::atomic<unsigned>* counter) : destroyed(counter) {}
  ~Item() { destroyed->fetch_add(1, std::memory_order_release); }
};
using Releaser = NativeDeferredReleaser<Item>;
using Batch = Releaser::Batch;
static Batch WaitSpare(Releaser& r, size_t required) {
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  do {
    Batch b = r.TakeSpare(required);
    if (b.capacity()) return b;
    std::this_thread::yield();
  } while (std::chrono::steady_clock::now() < deadline);
  return {};
}
int main() {
  std::atomic<unsigned> destroyed{0};
  {
    Releaser r;
    Batch b;
    b.reserve(512);
    const auto capacity = b.capacity();
    for (unsigned i = 0; i < 512; ++i) b.push_back(std::make_shared<Item>(&destroyed));
    r.Release(std::move(b));
    b = WaitSpare(r, 512);
    assert(b.empty() && b.capacity() == capacity && destroyed.load(std::memory_order_acquire) == 512);
    assert(!r.TakeSpare(1).capacity());
    // Model the renderer: swap an empty replacement with the live owner array.
    Batch owners;
    owners.reserve(512);
    for (unsigned frame = 0; frame < 1000; ++frame) {
      for (unsigned i = 0; i < 512; ++i) owners.push_back(std::make_shared<Item>(&destroyed));
      b.swap(owners);
      owners.reserve(b.size());
      r.Release(std::move(b));
      b = WaitSpare(r, 512);
      assert(b.empty() && b.capacity() == capacity);
    }
    // Empty, oversized and insufficient requests do not consume the spare.
    r.Release(std::move(b));
    Batch larger; larger.reserve(1024);
    larger.push_back(std::make_shared<Item>(&destroyed));
    r.Release(std::move(larger));
    assert(!r.TakeSpare(0).capacity());
    assert(!r.TakeSpare(Releaser::kMaximumSpareOwners+1).capacity());
    b = WaitSpare(r, 1024);
    assert(b.empty() && b.capacity() >= 1024);
    Batch huge; huge.reserve(Releaser::kMaximumSpareOwners+1);
    huge.push_back(std::make_shared<Item>(&destroyed));
    r.Release(std::move(huge));
    // A later small batch proves the oversized storage was not retained.
    Batch small; small.reserve(32);
    small.push_back(std::make_shared<Item>(&destroyed));
    r.Release(std::move(small));
    b = WaitSpare(r, 32);
    assert(b.empty() && b.capacity() == 32);
    // Exercise nonblocking fallback with a producer faster than retirement.
    // No assumptions about scheduling or the percentage of successful hits.
    Batch live;
    for (unsigned frame = 0; frame < 1000; ++frame) {
      for (unsigned i = 0; i < 32; ++i) live.push_back(std::make_shared<Item>(&destroyed));
      Batch replacement = r.TakeSpare(live.size());
      replacement.swap(live);
      live.reserve(replacement.size());
      r.Release(std::move(replacement));
    }
    // Destructor drains queued releases; no owner enters the spare.
  }
  assert(destroyed.load() == 512u + 512u*1000u + 3u + 32u*1000u);
  std::puts("544515 owner destructions, 1000 paced spare round trips and 1000 backlog batches passed");
}
