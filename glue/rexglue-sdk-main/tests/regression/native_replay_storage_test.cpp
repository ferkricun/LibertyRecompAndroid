#include "gta4_replay_storage.h"
#include <algorithm>
#include <cassert>
#include <random>
#include <vector>

using namespace gta4::replay;

template <size_t N>
void TestRegion(std::mt19937& rng) {
  for (unsigned i = 0; i < 2000; ++i) {
    std::array<uint8_t, N> live, captured;
    for (auto& byte : live) byte = uint8_t(rng());
    captured = live;
    if (i % 3) captured[rng() % N] ^= 0xFF;
    auto reference = live;
    StateRegion<N> region;
    region.Apply(live.data(), captured);
    assert(live == captured);
    assert(std::memcmp(region.original(), reference.data(), N) == 0);
    if (i % 2) live[rng() % N] ^= 1;
    assert(region.Changed() == (live != reference));
    region.Restore();
    assert(live == reference);
  }
}
int main() {
  std::mt19937 rng(2026);
  TestRegion<4>(rng);
  TestRegion<0x270>(rng);
  TestRegion<0x1E00>(rng);
  TestRegion<0x8FC>(rng);
  for (size_t n : {size_t(0), size_t(1), size_t(128), size_t(512), size_t(513), size_t(4800)}) {
    std::vector<uint8_t> data(n);
    for (auto& x : data) x = uint8_t(rng());
    CommandCopy copy(data);
    assert(copy.size() == n);
    assert(std::equal(copy.bytes().begin(), copy.bytes().end(), data.begin()));
    if (n) {
      copy.bytes()[0] ^= 1;
      assert(copy.data()[0] != data[0]);
      CommandCopy nested(data);
      assert(nested.data()[0] == data[0]);
      assert(copy.data()[0] != nested.data()[0]);
    }
  }
}
