#include "native_buffer_arena.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <random>
#include <tuple>
#include <vector>

using namespace rex::graphics::gta4_native;

int main() {
  constexpr uint64_t capacity = 4096, alignment = 16;
  NativeBufferArena arena({capacity, alignment});
  std::mt19937 rng(4129);
  struct Block { std::vector<bool> busy; bool ready = false; };
  std::map<uint64_t, Block> blocks;
  struct Live { NativeBufferArenaAllocation a; };
  std::vector<Live> live;
  for (unsigned step = 0; step < 80000; ++step) {
    if (live.empty() || (live.size() < 700 && rng() % 100 < 53)) {
      const uint64_t size = 1 + rng() % 5400;
      const uint64_t units = (size + alignment - 1) / alignment;
      auto best = std::make_tuple(UINT64_MAX, UINT64_MAX, UINT64_MAX);
      if (units <= capacity / alignment) {
        for (const auto& [id, block] : blocks) {
          if (!block.ready || block.busy.size() != capacity / alignment) continue;
          size_t i = 0;
          while (i < block.busy.size()) {
            if (block.busy[i]) { ++i; continue; }
            const size_t begin = i;
            while (i < block.busy.size() && !block.busy[i]) ++i;
            if (i - begin >= units)
              best = std::min(best, std::make_tuple(uint64_t(i-begin), id, uint64_t(begin)));
          }
        }
      }
      auto result = arena.Reserve(size);
      assert(result);
      auto a = result.allocation;
      assert(a.reserved_size == units * alignment);
      if (std::get<0>(best) == UINT64_MAX) {
        assert(a.new_block && a.offset == 0);
        assert(blocks.emplace(a.block_id, Block{std::vector<bool>(
            std::max(capacity / alignment, units), false), false}).second);
      } else {
        assert(!a.new_block && a.block_id == std::get<1>(best));
        assert(a.offset == std::get<2>(best) * alignment);
      }
      auto& block = blocks.at(a.block_id);
      const size_t first = a.offset / alignment;
      for (size_t i = first; i < first + units; ++i) {
        assert(!block.busy[i]); block.busy[i] = true;
      }
      if (rng() % 7 == 0) {
        auto released = arena.Cancel(a.id);
        assert(released && released.destroy_block == a.new_block);
        if (released.destroy_block) blocks.erase(a.block_id);
        else for (size_t i = first; i < first + units; ++i) block.busy[i] = false;
      } else {
        assert(arena.Commit(a.id) == NativeBufferArenaStatus::kSuccess);
        block.ready = true;
        live.push_back({a});
      }
    } else {
      size_t i = rng() % live.size();
      auto a = live[i].a;
      auto released = arena.Release(a.id);
      assert(released && released.destroy_block == a.dedicated);
      if (released.destroy_block) blocks.erase(a.block_id);
      else {
        auto& busy = blocks.at(a.block_id).busy;
        for (size_t j = a.offset / alignment; j < (a.offset+a.reserved_size)/alignment; ++j) {
          assert(busy[j]); busy[j] = false;
        }
      }
      live[i] = live.back(); live.pop_back();
    }
    if (step % 101 == 0) {
      auto removed = arena.TrimFreeBlocks(2 * capacity, step, 0);
      uint64_t retain = 2 * capacity;
      std::vector<uint64_t> expected;
      for (const auto& [id, block] : blocks) {
        if (!block.ready || std::any_of(block.busy.begin(), block.busy.end(), [](bool b){return b;})) continue;
        const uint64_t bytes = block.busy.size() * alignment;
        if (bytes <= retain) retain -= bytes;
        else expected.push_back(id);
      }
      assert(removed == expected);
      for (auto id : removed) blocks.erase(id);
    }
    if (step % 53 == 0) {
      auto snapshot = arena.Snapshot();
      assert(snapshot.block_count == blocks.size());
      assert(snapshot.live_allocation_count == live.size());
      uint64_t free = 0;
      for (const auto& [id, block] : blocks) {
        (void)id;
        free += std::count(block.busy.begin(), block.busy.end(), false) * alignment;
      }
      assert(snapshot.free_bytes == free);
    }
  }
}
