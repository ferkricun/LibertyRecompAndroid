#include "native_idle_slab_trim.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <unordered_set>
using namespace rex::graphics::gta4_native;
struct Slot { alignas(16) char storage[128]; bool constructed; };
struct Slab { Slot slots[64]; };
int main() {
  std::mt19937 rng(92317);
  std::array<std::unique_ptr<Slab>, 24> slabs;
  for(auto& s: slabs) s=std::make_unique<Slab>();
  unsigned detached=0, rejected=0;
  for(unsigned trial=0;trial<100000;++trial) {
    std::vector<Slot*> local, shared;
    const unsigned target=rng()%slabs.size();
    const bool whole=trial%3!=0;
    std::unordered_set<Slot*> wanted;
    for (auto& slot: slabs[target]->slots) wanted.insert(&slot);
    for(unsigned j=0;j<slabs.size();++j) {
      for(unsigned k=0;k<64;++k) {
        if(j==target ? (!whole && k==0) : (rng()%4==0)) continue;
        (rng()%2 ? local : shared).push_back(&slabs[j]->slots[k]);
      }
    }
    std::shuffle(local.begin(),local.end(),rng);
    std::shuffle(shared.begin(),shared.end(),rng);
    auto l=local, r=shared;
    const size_t reserve=trial%7==0 ? 2000 : 512;
    const size_t limit=trial%11==0 ? 256 : 2048;
    const bool expected=whole && l.size()+r.size()>=64+reserve && l.size()+r.size()<=limit;
    const size_t local_count=std::count_if(l.begin(),l.end(),[&](auto* p){return wanted.contains(p);});
    if(expected) {
      std::erase_if(l,[&](auto* p){return wanted.contains(p);});
      std::erase_if(r,[&](auto* p){return wanted.contains(p);});
    }
    auto result=DetachNativeIdleSlab(slabs[target]->slots,local,shared,reserve,limit);
    assert(result.has_value()==expected);
    if(result) {assert(*result==local_count); ++detached;} else ++rejected;
    assert(local==l && shared==r);
  }
  std::printf("100000 cases: detached=%u rejected=%u\n",detached,rejected);
}
