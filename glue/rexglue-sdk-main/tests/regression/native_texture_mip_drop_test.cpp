#include "native_texture_mip_drop.h"
#include <cassert>
#include <cstdio>
#include <random>
using namespace rex::graphics::gta4_native;
int main() {
  assert(SelectNativeTextureMipDrop(1,1024,1024,0,10,true)==1);
  assert(SelectNativeTextureMipDrop(2,1024,512,0,10,true)==2);
  assert(SelectNativeTextureMipDrop(2,512,256,0,9,true)==1);
  assert(SelectNativeTextureMipDrop(2,256,256,0,8,true)==0);
  assert(SelectNativeTextureMipDrop(2,1024,768,0,9,true)==0);
  assert(SelectNativeTextureMipDrop(2,1024,1024,1,10,true)==0);
  assert(SelectNativeTextureMipDrop(2,1024,1024,0,1,true)==0);
  assert(SelectNativeTextureMipDrop(2,1024,1024,0,10,false)==0);
  std::mt19937 rng(398);
  unsigned accepted=0;
  for(unsigned i=0;i<200000;++i) {
    uint32_t w=1u<<(rng()%14), h=1u<<(rng()%14), min=rng()%3, max=rng()%17, req=rng()%5;
    bool eligible=rng()%2;
    if(rng()%5==0) ++w;
    if(rng()%5==0) ++h;
    const auto drop=SelectNativeTextureMipDrop(req,w,h,min,max,eligible);
    uint32_t expected=0;
    auto pow2=[](uint32_t x){return x && !(x&(x-1));};
    if(eligible && min==0 && max>=2 && max<32 && pow2(w) && pow2(h) &&
       std::max(w,h)>=512 && std::min(w,h)>=256 && (std::max(w,h)>>max)>0) {
      for(uint32_t d=1; d<=req && d<=2 && d<max; ++d)
        if((std::min(w,h)>>d)>=128) expected=d;
    }
    assert(drop==expected);
    if(!drop) continue;
    ++accepted;
    const uint32_t levels=max+1-drop;
    assert(levels>=2 && (std::min(w,h)>>drop)>=128);
    for(uint32_t m=drop;m<=max;++m) {
      uint32_t rebased=RebaseNativeTextureMip(m,drop);
      assert(rebased<levels);
      assert(std::max(1u,w>>m)==std::max(1u,(w>>drop)>>rebased));
      assert(std::max(1u,h>>m)==std::max(1u,(h>>drop)>>rebased));
    }
    for(uint32_t m=0;m<=max;++m) assert(RebaseNativeTextureMip(m,drop)==(m<drop?0:m-drop));
  }
  std::printf("200000 policy/layout cases; %u reduced chains\n",accepted);
}
