#include "native_texture_protection.h"
#include <algorithm>
#include <cassert>
#include <random>
#include <set>

using namespace rex::graphics::gta4_native;

int main() {
  std::mt19937_64 rng(4129);
  for (int trial=0; trial<100000; ++trial) {
    std::array<uint64_t,16> a;
    uint8_t count=0;
    uint64_t seen=0;
    bool overflow=false;
    std::set<uint64_t> expected;
    std::vector<uint64_t> order, original;
    for (unsigned i=0,n=rng()%61; i<n; ++i) {
      const auto gen=trial%3==0 ? rng()%9 : trial%3==1 ? (rng()%30)*64 : rng();
      original.push_back(gen);
      if (gen && expected.insert(gen).second) order.push_back(gen);
      if (!overflow && !AppendUniqueTextureGeneration(a,count,seen,gen)) overflow=true;
    }
    assert(overflow==(expected.size()>a.size()));
    assert(count==std::min(expected.size(),a.size()));
    assert(std::equal(a.begin(),a.begin()+count,order.begin()));
    NativeTextureProtectionIndex index;
    const auto replay = [&](auto operation) {
      if (overflow) {
        for (auto gen:original) assert(operation(gen));
      } else {
        for (uint8_t i=0;i<count;++i) assert(operation(a[i]));
      }
    };
    replay([&](uint64_t gen){return index.Retain(gen);});
    // A second, overlapping command keeps its own independent reference.
    const uint64_t shared = order.empty() ? 0 : order.front();
    assert(index.Retain(shared));
    for (auto gen:expected) assert(index.Contains(gen));
    replay([&](uint64_t gen){return index.Release(gen);});
    assert(index.size()==(shared?1u:0u));
    if (shared) assert(index.Contains(shared));
    assert(index.Release(shared) && index.valid() && index.size()==0);
  }
}
