#include "native_owned_commands.h"

#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>

using namespace rex::graphics::gta4_native;

struct Command {
  std::vector<uint8_t> bytes;
  int value = 0;
  void RecycleInPlace() {
    auto kept = KeepSmallCommandBuffer(bytes, 1024);
    std::destroy_at(this);
    std::construct_at(this);
    bytes = std::move(kept);
  }
};

int main() {
  {
    std::vector<uint32_t> small(64, 7), large(4096, 8);
    const auto small_capacity = small.capacity();
    auto kept = KeepSmallCommandBuffer(small, 1024);
    assert(kept.empty() && kept.capacity() == small_capacity);
    auto dropped = KeepSmallCommandBuffer(large, 1024);
    assert(dropped.empty() && dropped.capacity() == 0);
    assert(large.size() == 4096 && large[0] == 8);
  }
  NativeCommandPool<Command> pool;
  using Owner = NativeCommandPool<Command>::Owner;
  std::vector<Owner> batch;
  batch.reserve(4096);
  for (int round = 0; round < 4; ++round) {
    for (unsigned i = 0; i < 4096; ++i) {
      auto item = pool.Make();
      assert(item->value == 0 && item->bytes.empty() && item->bytes.capacity() <= 1024);
      item->value = 10;
      item->bytes.resize(i % 2 ? 4096 : 256);
      batch.push_back(std::move(item));
    }
    assert(pool.GetStatistics().slabs == 64);
    std::thread retire([&] { pool.RetireBatch(batch); });
    retire.join();
    assert(batch.empty() && pool.GetStatistics().live == 0);
  }
  pool.SetRecycling(false);
  for (int i = 0; i < 4096; ++i) batch.push_back(pool.Make());
  std::thread retire([&] { pool.RetireBatch(batch); });
  retire.join();
  assert(pool.GetStatistics().live == 0);
  for (int i = 0; i < 4096; ++i) batch.push_back(pool.Make());
  batch.clear();
  assert(pool.GetStatistics().live == 0);
}
