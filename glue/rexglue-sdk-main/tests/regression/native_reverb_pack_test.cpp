#include "gta4_reverb_pack.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
using namespace gta4::hot_math;
using Words = std::array<uint32_t,4>;
using Bytes = std::array<uint8_t,16>;
static Words permute(const Words& a,const Words& b,const Words& mask) {
  Bytes aa,bb,mm,out;
  std::memcpy(aa.data(),a.data(),16);std::memcpy(bb.data(),b.data(),16);std::memcpy(mm.data(),mask.data(),16);
  for(unsigned i=0;i<16;++i) out[i]=(mm[i]&16?bb:aa)[15-(mm[i]&15)];
  Words result;std::memcpy(result.data(),out.data(),16);return result;
}
static Words splat(uint32_t a){return {a,a,a,a};}
int main(){
  const Words a{0,0,0x1C1D1E1Fu,0x04050607u},b{0,0,0x18191A1Bu,0x00010203u};
  assert(ReverbPackMasks(a.data(),b.data()));
  for(unsigned i=0;i<8;++i)for(unsigned bit=0;bit<32;++bit){auto aa=a,bb=b;(i<4?aa[i]:bb[i-4])^=1u<<bit;assert(!ReverbPackMasks(aa.data(),bb.data()));}
  std::mt19937 rng(9041);
  for(unsigned i=0;i<1000000;++i){
    Words dots;for(auto& x:dots)x=rng();
    const auto p=permute(splat(dots[1]),splat(dots[0]),a);
    const auto q=permute(splat(dots[3]),splat(dots[2]),b);
    const Words expected{p[2],q[2],p[3],q[3]};
    const Words actual{dots[0],dots[2],dots[1],dots[3]};
    assert(expected==actual);
#if defined(__aarch64__) && defined(__ARM_NEON)
    Words native;vst1q_u32(native.data(),vreinterpretq_u32_f32(ReverbPackedDots(vreinterpretq_f32_u32(vld1q_u32(dots.data())))));
    assert(expected==native);
#endif
  }
  puts("1000000 raw-bit lane comparisons and 256 mask mutations passed");
}
