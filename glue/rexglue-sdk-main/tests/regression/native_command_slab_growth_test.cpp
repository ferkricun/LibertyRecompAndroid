#include "native_command_slab_growth.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <stdexcept>
#include <thread>
using namespace rex::graphics::gta4_native;

struct Slab {
  inline static std::atomic<int> constructed{0}, destroyed{0};
  inline static std::atomic<bool> pause{false}, entered{false}, resume{false};
  inline static bool fail = false;
  Slab() {
    if (fail) throw std::bad_alloc();
    ++constructed;
    if (pause) {
      entered = true;
      while (!resume) std::this_thread::yield();
    }
  }
  ~Slab() { ++destroyed; }
};

int main() {
  std::mutex mutex;
  int free = 0;
  std::unique_ptr<Slab> published;
  auto needs = [&] { return free == 0; };
  auto publish = [&](auto& fresh) { assert(fresh); published = std::move(fresh); free = 64; };
  {
    std::unique_ptr<Slab> candidate;
    std::unique_lock lock(mutex);
    GrowNativeCommandSlab(lock, candidate, needs, publish);
    assert(lock.owns_lock() && !candidate && published && free == 64);
    GrowNativeCommandSlab(lock, candidate, needs, publish);
    assert(Slab::constructed == 1);
  }
  published.reset();
  free = 0;
  Slab::pause = true;
  std::thread retire([&] {
    while (!Slab::entered) std::this_thread::yield();
    { std::lock_guard lock(mutex); free = 7; }
    Slab::resume = true;
  });
  {
    std::unique_ptr<Slab> candidate;
    {
      std::unique_lock lock(mutex);
      GrowNativeCommandSlab(lock, candidate, needs, publish);
      assert(lock.owns_lock() && candidate && !published && free == 7);
      assert(Slab::destroyed == 1);
    }
    candidate.reset();
    assert(Slab::destroyed == 2);
  }
  retire.join();
  Slab::pause = false;
  free = 0;
  Slab::fail = true;
  {
    std::unique_ptr<Slab> candidate;
    std::unique_lock lock(mutex);
    try { GrowNativeCommandSlab(lock, candidate, needs, publish); assert(false); }
    catch (const std::bad_alloc&) { assert(!lock.owns_lock() && !candidate && free == 0); }
  }
  Slab::fail = false;
  {
    std::unique_ptr<Slab> candidate;
    try {
      std::unique_lock lock(mutex);
      GrowNativeCommandSlab(lock, candidate, needs, [](auto&) { throw std::bad_alloc(); });
      assert(false);
    } catch (const std::bad_alloc&) { assert(candidate && free == 0); }
  }
  assert(Slab::constructed == Slab::destroyed);
  for (int i = 0; i < 100000; ++i) {
    free = (i % 2) ? 1 : 0;
    std::unique_ptr<Slab> candidate;
    std::unique_lock lock(mutex);
    GrowNativeCommandSlab(lock, candidate, needs, publish);
    assert(lock.owns_lock() && free > 0 && !candidate);
  }
  published.reset();
  assert(Slab::constructed == Slab::destroyed);
  std::puts("100000 growth/reuse iterations, concurrent return, allocation/reserve failure passed");
}
