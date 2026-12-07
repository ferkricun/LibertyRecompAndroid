#include "gta4_native_hot_math.h"
#include <cassert>
#include <random>
#include <limits>
int main() {
  using namespace gta4::hot_math;
  std::mt19937 rng(0x82935BD0u);
  for (unsigned i=0;i<1000000;++i) {
    const uint32_t d=rng(), n=rng();
    assert(RingQuotient(n,d)==(d?n/d:0));
  }
  for (uint32_t d : {1116u,1188u,1276u,1356u,1424u,1492u,1556u,1616u,556u,440u,340u,224u})
    for (uint32_t n=0;n<d*3;++n) assert(RingQuotient(n,d)==n/d);
  for (uint32_t d : {0u,1u,2u,0x80000000u,0xFFFFFFFFu})
    for (uint32_t n : {0u,1u,2u,0x7FFFFFFFu,0x80000000u,0xFFFFFFFFu})
      assert(RingQuotient(n,d)==(d?n/d:0));
  assert(PlaneRange(0x10000,5)); assert(PlaneRange(0x10000,14));
  assert(!PlaneRange(0x10000,4)); assert(!PlaneRange(0x10000,15));
  assert(!PlaneRange(0x10004,5)); assert(!PlaneRange(0x7EFFFFF0,5));
  assert(!PlaneRange(0xA0000000,5)); assert(!PlaneRange(0xFFFFFFF0,5));
#if defined(__aarch64__) && defined(__ARM_NEON)
  // Compare directly with the original pinned SIMDe A64 operation's
  // vmul + vaddvq sequence, including exact reduction order.
  for (unsigned i=0;i<100000;++i) {
    alignas(16) float a[4],b[4],c[4],d[4],x[4];
    for (auto* p : {a,b,c,d,x}) for (unsigned j=0;j<4;++j)
      p[j]=float(int32_t(rng()%200001)-100000)/128;
    auto av=vld1q_f32(a),bv=vld1q_f32(b),cv=vld1q_f32(c),dv=vld1q_f32(d),xv=vld1q_f32(x);
    float actual[4]; vst1q_f32(actual,FourDot4(av,bv,cv,dv,xv));
    assert(actual[0]==vaddvq_f32(vmulq_f32(av,xv)));
    assert(actual[1]==vaddvq_f32(vmulq_f32(bv,xv)));
    assert(actual[2]==vaddvq_f32(vmulq_f32(cv,xv)));
    assert(actual[3]==vaddvq_f32(vmulq_f32(dv,xv)));
    alignas(16) uint8_t raw[64];
    unsigned pos=0;
    for (auto* p : {a,b,c,d}) {
      auto bytes=reinterpret_cast<const uint8_t*>(p);
      for (unsigned j=0;j<16;++j) raw[pos++]=bytes[15-j];
    }
    float t=float(int32_t(rng()%200001)-100000)/64;
    bool pass=true;
    for (auto p : {av,bv,cv,dv}) {
      float dot=vaddvq_f32(vsetq_lane_f32(0,vmulq_f32(p,xv),0));
      if (dot-vgetq_lane_f32(p,0)>t) pass=false;
    }
    assert(FourPlanesAllPass(raw,xv,vdupq_n_f32(t))==pass);
  }
#endif
}
