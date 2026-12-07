#include "native_pipeline_lookup_memo.h"
#include "baseline_renamed.h"
#include <cassert>
#include <random>
#include <cstdio>
#include <limits>
#include <array>
#include <bit>

struct Fixed {
  std::array<uint32_t, 64> words{};
  float alpha = 0;
  bool operator==(const Fixed&) const = default;
};
using New = rex::graphics::gta4_native::NativePipelineLookupMemo<Fixed,4,uint64_t>;
using Old = original::NativePipelineLookupMemo<Fixed,4,uint64_t>;

int main() {
  std::mt19937 rng(0x7644);
  std::array<int,4> owners{};
  New now; Old old;
  for (unsigned i=0;i<1000000;++i) {
    const void* owner = rng()%8 ? &owners[rng()%owners.size()] : nullptr;
    Fixed fixed; fixed.words[0]=rng()%4; fixed.words[63]=rng()%4;
    fixed.alpha = rng()%16 ? float(rng()%4) : std::numeric_limits<float>::quiet_NaN();
    New::Context n; Old::Context o;
    n.lifetime=o.lifetime=rng()%4; n.width=o.width=rng()%3;
    n.color_formats[3]=o.color_formats[3]=rng()%3;
    const uint64_t sig=rng()%6, handle=rng()%9;
    switch(rng()%8) {
      case 0: case 1: case 2: now.Store(owner,fixed,n,handle,sig); old.Store(owner,fixed,o,handle,sig); break;
      case 3: assert(now.Find(owner,fixed,n)==old.Find(owner,fixed,o)); break;
      case 4: assert(now.FindSigned(owner,sig,n)==old.FindSigned(owner,sig,o)); break;
      case 5: { auto a=now; auto b=old; assert(a.Find(owner,fixed,n)==b.Find(owner,fixed,o)); assert(a.FindSigned(owner,sig,n)==b.FindSigned(owner,sig,o)); break; }
      case 6: if(i%101==0) { now=New{}; old=Old{}; } break;
      default: break;
    }
    assert(now.Find(owner,fixed,n)==old.Find(owner,fixed,o));
    assert(now.FindSigned(owner,sig,n)==old.FindSigned(owner,sig,o));
  }
  std::puts("1,000,000 differential memo operations passed");
}
