#include "native_snapshot_resource.h"
#include <array>
#include <cassert>
#include <cstring>
#include <thread>
#include <unordered_set>

using namespace rex::graphics::gta4_native;
int main() {
  NativeSnapshotResource pool;
  constexpr size_t stride = 48;
  std::array<void*, 256> p{};
  for (auto& ptr : p) {
    ptr = pool.allocate(stride, 16);
    std::memset(ptr, 0x5a, stride);
  }
  // Stage 63 chunks of the first slab: no unpublished chunk is free
  // from the producer's perspective. Keep the final slab alive.
  {
    NativeSnapshotReturnBatch batch(&pool, nullptr);
    for (size_t i = 0; i < 63; ++i) pool.deallocate(p[i], stride, 16);
    for (int i = 0; i < 8; ++i) assert(pool.TryTrimIdleSlab() == 0);
  }
  std::thread retire([&] {
    NativeSnapshotReturnBatch batch(&pool, nullptr);
    for (size_t i = 63; i < 192; ++i) pool.deallocate(p[i], stride, 16);
  });
  size_t freed = 0;
  for (int i = 0; i < 1000; ++i) freed += pool.TryTrimIdleSlab();
  retire.join();
  for (int i = 0; i < 16; ++i) freed += pool.TryTrimIdleSlab();
  assert(freed == 2 * 64 * stride);
  for (size_t i = 192; i < p.size(); ++i)
    for (size_t j = 0; j < stride; ++j)
      assert(static_cast<unsigned char*>(p[i])[j] == 0x5a);
  std::unordered_set<void*> unique(p.begin() + 192, p.end());
  for (size_t i = 0; i < 192; ++i) {
    p[i] = pool.allocate(stride, 16);
    assert(unique.insert(p[i]).second);
  }
  for (void* ptr : p) pool.deallocate(ptr, stride, 16);

  // A partially issued slab is never eligible, even if all issued
  // chunks have been returned.
  NativeSnapshotResource partial;
  void* one = partial.allocate(stride, 16);
  partial.deallocate(one, stride, 16);
  for (int i = 0; i < 10; ++i) assert(partial.TryTrimIdleSlab() == 0);
}
