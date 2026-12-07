#include "native_snapshot_resource.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>
#include <unordered_set>

namespace rex::graphics::gta4_native {

// Pipeline and shader-state snapshots are allocated by the render worker for
// nearly every draw and released on the retirement threads. A synchronized
// pool took its mutex on both sides of every allocation. Here the single
// allocating thread pops from a private free list and takes the lock only to
// adopt everything returned since (or to grow); releases from any thread
// take it once each. Memory is kept for reuse until the resource dies.
class OldSnapshotResource final : public std::pmr::memory_resource {
 public:
  ~OldSnapshotResource() override {
    for (void* block : blocks_) ::operator delete(block, std::align_val_t(kAlignment));
  }

 private:
  static constexpr size_t kAlignment = 16;
  static constexpr size_t kChunksPerBlock = 64;
  static constexpr size_t kMaximumClasses = 8;
  struct SizeClass {
    size_t size = 0;
    std::vector<void*> local;     // Allocating thread only.
    std::vector<void*> returned;  // Under mutex_.
  };

  static size_t Rounded(size_t bytes) { return (bytes + kAlignment - 1) & ~(kAlignment - 1); }

  SizeClass* Find(size_t size) {
    for (size_t i = 0; i < class_count_; ++i)
      if (classes_[i].size == size) return &classes_[i];
    return nullptr;
  }

  void* do_allocate(size_t bytes, size_t alignment) override {
    if (alignment > kAlignment || !bytes) return ::operator new(bytes, std::align_val_t(alignment));
    const size_t size = Rounded(bytes);
    SizeClass* size_class = Find(size);
    if (!size_class) {
      std::lock_guard lock(mutex_);
      if (class_count_ == kMaximumClasses) {
        return ::operator new(bytes, std::align_val_t(alignment));
      }
      size_class = &classes_[class_count_];
      size_class->size = size;
      ++class_count_;  // Published to this thread; other threads look up under mutex_.
    }
    if (size_class->local.empty()) {
      std::lock_guard lock(mutex_);
      size_class->local.swap(size_class->returned);
      if (size_class->local.empty()) {
        auto* block = static_cast<std::byte*>(
            ::operator new(size * kChunksPerBlock, std::align_val_t(kAlignment)));
        blocks_.push_back(block);
        size_class->local.reserve(kChunksPerBlock);
        for (size_t i = 0; i < kChunksPerBlock; ++i) size_class->local.push_back(block + i * size);
      }
    }
    void* chunk = size_class->local.back();
    size_class->local.pop_back();
    return chunk;
  }

  void do_deallocate(void* pointer, size_t bytes, size_t alignment) override {
    if (alignment > kAlignment || !bytes) {
      ::operator delete(pointer, std::align_val_t(alignment));
      return;
    }
    const size_t size = Rounded(bytes);
    std::lock_guard lock(mutex_);
    for (size_t i = 0; i < class_count_; ++i) {
      if (classes_[i].size == size) {
        classes_[i].returned.push_back(pointer);
        return;
      }
    }
    // Allocated after the class table filled up.
    ::operator delete(pointer, std::align_val_t(alignment));
  }

  bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
    return this == &other;
  }

  std::mutex mutex_;
  SizeClass classes_[kMaximumClasses];
  size_t class_count_ = 0;
  std::vector<void*> blocks_;  // Under mutex_.
};

}  // namespace rex::graphics::gta4_native


using namespace rex::graphics::gta4_native;
using Clock = std::chrono::steady_clock;
constexpr size_t N = 1024;
struct Item { void* p; size_t bytes, align; };

template<class Pool> double Run(unsigned rounds, bool threaded) {
  Pool pool;
  std::array<Item,N> items;
  std::atomic<unsigned> published{0}, done{0};
  auto release = [&](unsigned worker) {
    for (unsigned r = 1; r <= rounds; ++r) {
      while (published.load(std::memory_order_acquire) < r) std::this_thread::yield();
      for (size_t i = worker; i < N; i += 2) {
        auto x = items[i];
        assert(static_cast<unsigned char*>(x.p)[0] == uint8_t(i));
        pool.deallocate(x.p, x.bytes, x.align);
      }
      done.fetch_add(1, std::memory_order_release);
    }
  };
  std::thread a, b;
  if (threaded) { a = std::thread(release, 0); b = std::thread(release, 1); }
  const auto start = Clock::now();
  for (unsigned r = 1; r <= rounds; ++r) {
    for (size_t i = 0; i < N; ++i) {
      size_t bytes = 64 + 64 * (i % 8), align = 16;
      if (i % 31 == 0) { bytes = 1024; align = 32; }
      else if (i % 37 == 0) { bytes = 777; align = 8; }
      void* p = pool.allocate(bytes, align);
      assert(reinterpret_cast<uintptr_t>(p) % align == 0);
      static_cast<unsigned char*>(p)[0] = uint8_t(i);
      items[i] = {p, bytes, align};
    }
    if (r == 1) {
      std::unordered_set<void*> unique;
      for (auto x : items) assert(unique.insert(x.p).second);
    }
    if (threaded) {
      published.store(r, std::memory_order_release);
      while (done.load(std::memory_order_acquire) < 2 * r) std::this_thread::yield();
    } else {
      for (auto x : items) pool.deallocate(x.p, x.bytes, x.align);
    }
  }
  auto elapsed = std::chrono::duration<double,std::milli>(Clock::now() - start).count();
  if (threaded) { a.join(); b.join(); }
  return elapsed;
}

int main(int argc, char**) {
  if (argc == 1) {
    Run<NativeSnapshotResource>(1000, false);
    Run<NativeSnapshotResource>(1000, true);
    puts("PASS 2,048,000 allocations");
    return 0;
  }
  for (bool threaded : {false, true}) {
    double times[2][7];
    for (unsigned i = 0; i < 7; ++i) {
      if (i % 2) {
        times[1][i] = Run<NativeSnapshotResource>(500, threaded);
        times[0][i] = Run<OldSnapshotResource>(500, threaded);
      } else {
        times[0][i] = Run<OldSnapshotResource>(500, threaded);
        times[1][i] = Run<NativeSnapshotResource>(500, threaded);
      }
    }
    for (auto& t : times) std::sort(t, t + 7);
    printf("%s %.3f -> %.3f ms\n", threaded ? "threaded" : "same thread", times[0][3], times[1][3]);
  }
}
