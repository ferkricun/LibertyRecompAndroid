#include "native_linear_texture_append.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
using namespace rex::graphics::gta4_native;
using Buffer=std::vector<uint8_t>;
int main(int argc,char**){
  std::mt19937 rng(2467);Buffer source(262144);for(auto& b:source)b=uint8_t(rng());
  for(size_t i=0;i<50000;++i){
    uint32_t w=1+rng()%64,h=1+rng()%64,d=1+rng()%4,bb=1u<<(rng()%5);
    size_t n=size_t(w)*h*d*bb,off=rng()%17;Buffer a(off,0x42),b=a;
    if(i%2){a.reserve(off+n);b.reserve(off+n);}
    a.resize(off+n,0);std::memcpy(a.data()+off,source.data(),n);
    assert(TryAppendContiguousLinearTexture(b,off,n,source.data(),w,h,d,0,0,w,h,w,h,bb));assert(a==b);
    auto old=b;
    assert(!TryAppendContiguousLinearTexture(b,b.size(),n,source.data(),w,h,d,1,0,w,h,w,h,bb));
    assert(!TryAppendContiguousLinearTexture(b,b.size(),n,source.data(),w,h,d,0,0,w+1,h,w,h,bb));
    assert(!TryAppendContiguousLinearTexture(b,b.size(),n,source.data(),w,h,d,0,0,w,h,w,h+1,bb));
    assert(!TryAppendContiguousLinearTexture(b,b.size()+1,n,source.data(),w,h,d,0,0,w,h,w,h,bb));
    assert(!TryAppendContiguousLinearTexture(b,b.size(),n-1,source.data(),w,h,d,0,0,w,h,w,h,bb));
    assert(!TryAppendContiguousLinearTexture(b,b.size(),n,source.data(),UINT32_MAX,h,d,0,0,UINT32_MAX,h,UINT32_MAX,h,bb));
    assert(b==old);
  }
  puts("50000 exact contiguous copies and rejection cases passed");
  if(argc<2)return 0;
  double times[2][5];
  for(int trial=0;trial<5;++trial){uint64_t sums[2]{};for(int j=0;j<2;++j){int mode=(trial+j)%2;Buffer p;auto start=std::chrono::steady_clock::now();for(int i=0;i<20000;++i){p.clear();uint32_t w=(i%4+1)*32,h=128,bb=4;size_t n=size_t(w)*h*bb;if(mode){bool ok=TryAppendContiguousLinearTexture(p,0,n,source.data(),w,h,1,0,0,w,h,w,h,bb);assert(ok);}else{p.resize(n,0);std::memcpy(p.data(),source.data(),n);}sums[mode]+=p[i%n]+p.back();}times[mode][trial]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}assert(sums[0]==sums[1]);}for(auto& t:times)std::sort(t,t+5);printf("old %.3f ms new %.3f ms\n",times[0][2],times[1][2]);
}
