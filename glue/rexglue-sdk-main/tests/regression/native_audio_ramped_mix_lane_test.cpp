#include "gta4_audio_ramped_mix_kernel.h"
#include <immintrin.h>
#include <array>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <chrono>
struct Ops {
  using Vector=__m128;
  static inline Vector Load(const uint8_t* p) {
    return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)p),_mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12)));
  }
  static inline void Store(uint8_t* p,Vector v) { _mm_storeu_si128((__m128i*)p,_mm_shuffle_epi8(_mm_castps_si128(v),_mm_setr_epi8(3,2,1,0,7,6,5,4,11,10,9,8,15,14,13,12))); }
  static inline Vector Add(Vector a,Vector b){return _mm_add_ps(a,b);}
  static inline Vector Mul(Vector a,Vector b){return _mm_mul_ps(a,b);}
  static inline Vector ReverseLanes(Vector a){return _mm_shuffle_ps(a,a,0x1b);}
};
struct State {__m128 vectors[14];};
// Reference: existing ramped mix loop in the port, using SSE in place of SIMDe.
static State original(uint8_t* destination,const uint8_t* source,const uint8_t* initial_gain,const uint8_t* gain_step){
 const auto reverse = _mm_setr_epi8(15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0);
 const auto load=[&](const uint8_t*p){return _mm_castsi128_ps(_mm_shuffle_epi8(_mm_loadu_si128((const __m128i*)p),reverse));};
 const auto store=[&](uint8_t*p,__m128 v){_mm_storeu_si128((__m128i*)p,_mm_shuffle_epi8(_mm_castps_si128(v),reverse));};
 const auto accumulate=[](__m128 s,__m128 g,__m128 p){return _mm_add_ps(_mm_mul_ps(s,g),p);};
 State result{};auto&v=result.vectors;
 v[0]=load(gain_step);v[11]=_mm_add_ps(v[0],v[0]);v[13]=load(initial_gain);v[12]=_mm_add_ps(v[13],v[0]);v[10]=_mm_add_ps(v[11],v[0]);v[0]=_mm_add_ps(v[11],v[11]);v[11]=_mm_add_ps(v[13],v[11]);v[10]=_mm_add_ps(v[13],v[10]);
 for(uint32_t offset=0;offset<1024;offset+=64){
 v[8]=v[13];v[9]=load(destination+offset+48);v[4]=load(source+offset+48);v[3]=load(source+offset);v[7]=v[12];v[6]=v[11];v[9]=accumulate(v[4],v[10],v[9]);v[2]=load(destination+offset);v[8]=accumulate(v[3],v[8],v[2]);v[5]=load(source+offset+32);v[4]=load(source+offset+16);v[13]=_mm_add_ps(v[13],v[0]);v[1]=load(destination+offset+16);v[3]=load(destination+offset+32);v[7]=accumulate(v[4],v[7],v[1]);v[6]=accumulate(v[5],v[6],v[3]);v[12]=_mm_add_ps(v[12],v[0]);v[11]=_mm_add_ps(v[11],v[0]);v[10]=_mm_add_ps(v[10],v[0]);store(destination+offset+48,v[9]);store(destination+offset,v[8]);store(destination+offset+16,v[7]);store(destination+offset+32,v[6]);}
 return result;
}
int main(){
 std::mt19937 rng(0xBCA8); alignas(16) std::array<uint8_t,4096>a{},b{};
 unsigned count=0;
 for(unsigned mode=0;mode<2;++mode){
   _mm_setcsr((_mm_getcsr()&~0x8040u)|(mode?0x8040u:0));
   for(unsigned t=0;t<50000;++t){
    for(unsigned i=0;i<a.size();i+=4){uint32_t bits;if(t%5==0){const uint32_t specials[]={0,0x80000000,1,0x80000001,0x00800000,0x80800000,0x3f800000,0xbf800000};bits=specials[rng()%8];}else{float val=(int(rng()%2000001)-1000000)*0.000001f;std::memcpy(&bits,&val,4);}bits=__builtin_bswap32(bits);std::memcpy(a.data()+i,&bits,4);}
    b=a;const unsigned dst=1024,src=(t%3==0)?dst:(t%3==1)?unsigned(int(dst)+(int(rng()%127)-63)*16):2048;
    const unsigned gain=(t%4==0)?dst+(rng()%64)*16:0,step=(t%7==0)?src+(rng()%64)*16:16;
    const auto x=original(a.data()+dst,a.data()+src,a.data()+gain,a.data()+step);
    const auto y=gta4::audio::AccumulateRamped256NativeOrder<Ops>(b.data()+dst,b.data()+src,b.data()+gain,b.data()+step);
    assert(a==b);assert(!std::memcmp(x.vectors,y.vectors,sizeof x.vectors));++count;
   }
 }
 std::printf("%u blocks, %u output samples and %u scratch vector lanes matched\n",count,count*256,count*56);
}
