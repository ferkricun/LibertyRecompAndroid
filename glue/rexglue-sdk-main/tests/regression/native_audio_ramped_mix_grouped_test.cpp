#include "gta4_audio_ramped_mix_kernel.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#if defined(__aarch64__)
#include "gta4_audio_ramped_mix_neon.h"
using Single = gta4::audio::NativeRampedMixNeonOps;
using Grouped = gta4::audio::NativeRampedMixGroupedNeonOps;
static void FlushMode(bool enable) {
  uint64_t fpcr;
  asm volatile("mrs %0, fpcr" : "=r"(fpcr));
  fpcr = (fpcr & ~(uint64_t{1} << 24)) | (uint64_t(enable) << 24);
  asm volatile("msr fpcr, %0" :: "r"(fpcr) : "memory");
}
#else
#include <immintrin.h>
struct Single {
  using Vector = __m128;
  static inline Vector Load(const uint8_t* p) {
    return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(p)),
        _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12)));
  }
  static inline void Store(uint8_t* p, Vector v) {
    _mm_storeu_si128(reinterpret_cast<__m128i*>(p), _mm_shuffle_epi8(_mm_castps_si128(v),
        _mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12)));
  }
  static inline Vector Add(Vector a, Vector b) { return _mm_add_ps(a,b); }
  static inline Vector Mul(Vector a, Vector b) { return _mm_mul_ps(a,b); }
  static inline Vector ReverseLanes(Vector a) { return _mm_shuffle_ps(a,a,0x1b); }
};
struct Grouped : Single {
  struct Block { Vector val[4]; };
  static inline Block Load4(const uint8_t* p) {
    return {{Load(p),Load(p+16),Load(p+32),Load(p+48)}};
  }
  static inline void Store4(uint8_t* p, Vector a, Vector b, Vector c, Vector d) {
    Store(p,a); Store(p+16,b); Store(p+32,c); Store(p+48,d);
  }
};
static void FlushMode(bool enable) { _mm_setcsr((_mm_getcsr() & ~0x8040u) | (enable ? 0x8040u : 0)); }
#endif
int main() {
  std::mt19937 rng(0xA4D5); alignas(16) std::array<uint8_t,4096> a{}, b{};
  unsigned count=0;
  for (bool flush : {false,true}) {
    FlushMode(flush);
    for (unsigned t=0;t<50000;++t) {
      for (size_t i=0;i<a.size();i+=4) {
        uint32_t bits;
        if (t%5==0) {
          const uint32_t special[]={0,0x80000000u,1,0x80000001u,0x00800000u,0x80800000u,0x3f800000u,0xbf800000u};
          bits=special[rng()%8];
        } else {
          float value=(int(rng()%2000001)-1000000)*0.000001f;
          std::memcpy(&bits,&value,4);
        }
        bits=__builtin_bswap32(bits); std::memcpy(a.data()+i,&bits,4);
      }
      b=a;
      const unsigned dst=1024, src=t%3==0?dst:t%3==1?unsigned(int(dst)+(int(rng()%127)-63)*16):2048;
      const unsigned gain=t%4==0?dst+(rng()%64)*16:0, step=t%7==0?src+(rng()%64)*16:16;
      const auto x=gta4::audio::AccumulateRamped256NativeOrder<Single>(a.data()+dst,a.data()+src,a.data()+gain,a.data()+step);
      const auto y=gta4::audio::AccumulateRamped256NativeOrder<Grouped>(b.data()+dst,b.data()+src,b.data()+gain,b.data()+step);
      assert(a==b); assert(!std::memcmp(x.vectors,y.vectors,sizeof x.vectors)); ++count;
    }
  }
  FlushMode(false);
  std::printf("%u blocks, %u output samples and %u scratch vector lanes matched\n",count,count*256,count*56);
}
