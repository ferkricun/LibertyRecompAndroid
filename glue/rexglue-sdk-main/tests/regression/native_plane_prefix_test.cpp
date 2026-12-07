#include "gta4_native_hot_math.h"
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <random>

// Model only the control flow of the generated function. The NEON arithmetic
// is independently checked on AArch64 by the existing native_hot_math_test.
struct State { unsigned r10, r11, r8, r6, scalar; };
static State scan(uint32_t mask, unsigned count, bool optimized) {
  unsigned i=0, scalar=0;
  while (count-i>=5) {
    unsigned prefix=0;
    while (prefix<4 && !(mask & (1u << (i+prefix)))) ++prefix;
    if (optimized) i+=prefix;
    else if (prefix==4) i+=4;
    if (prefix!=4) break;
  }
  for (; i<count;) {
    ++scalar;
    if (mask & (1u<<i)) return {i, i*16, 128, 1, scalar};
    ++i;
  }
  return {i, i*16, 0, 0, scalar};
}
int main() {
  unsigned cases=0, prior=0, updated=0, improved=0;
  for(unsigned n=5;n<=14;++n) for(uint32_t m=0;m<(1u<<n);++m) {
    auto a=scan(m,n,false), b=scan(m,n,true);
    assert(a.r10==b.r10 && a.r11==b.r11 && a.r8==b.r8 && a.r6==b.r6);
    assert(b.scalar<=a.scalar);
    prior+=a.scalar; updated+=b.scalar; improved+=(b.scalar<a.scalar); ++cases;
  }
  std::printf("%u exhaustive cases; %u -> %u original scalar plane evaluations; %u improved cases\n",cases,prior,updated,improved);
#if defined(__aarch64__) && defined(__ARM_NEON)
  std::mt19937 rng(0x822A22C0u);
  for(unsigned i=0;i<100000;++i) {
    alignas(16) float planes[4][4], x[4];
    for(auto& plane:planes) for(float& v:plane) v=float(int(rng()%20001)-10000)/128;
    for(float& v:x) v=float(int(rng()%20001)-10000)/128;
    alignas(16) uint8_t raw[64];
    for(unsigned j=0;j<4;++j) for(unsigned k=0;k<16;++k)
      raw[j*16+k]=reinterpret_cast<const uint8_t*>(planes[j])[15-k];
    const float t=float(int(rng()%20001)-10000)/64;
    const auto xv=vld1q_f32(x);
    unsigned expected=4;
    for(unsigned j=0;j<4;++j) {
      const auto p=vld1q_f32(planes[j]);
      const float dot=vaddvq_f32(vsetq_lane_f32(0,vmulq_f32(p,xv),0));
      if(dot-vgetq_lane_f32(p,0)>t) {expected=j;break;}
    }
    assert(gta4::hot_math::FourPlanePrefix(raw,xv,vdupq_n_f32(t))==expected);
  }
  puts("100000 native NEON first-hit comparisons");
#endif
}
