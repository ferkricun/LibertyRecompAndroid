#pragma once
#include <stdint.h>
#include <cstring>
#include <type_traits>
template<class T,int N> struct Vec { T v[N]; };
using uint8x8_t=Vec<uint8_t,8>; using uint8x16_t=Vec<uint8_t,16>;
using int8x16_t=Vec<int8_t,16>; using uint16x8_t=Vec<uint16_t,8>; using uint32x4_t=Vec<uint32_t,4>;
struct uint8x16x4_t { uint8x16_t val[4]; };
template<class T,int N> Vec<T,N> load(const T* p) { Vec<T,N> x; std::memcpy(&x,p,sizeof x); return x; }
template<class T,int N> Vec<T,N> dup(T t) { Vec<T,N> x; for(auto& y:x.v)y=t;return x; }
inline auto vld1_u8(const uint8_t* p){return load<uint8_t,8>(p);} inline auto vld1q_u8(const uint8_t* p){return load<uint8_t,16>(p);} inline auto vld1q_s8(const int8_t* p){return load<int8_t,16>(p);}
inline auto vdup_n_u8(uint8_t x){return dup<uint8_t,8>(x);} inline auto vdupq_n_u8(uint8_t x){return dup<uint8_t,16>(x);} inline auto vdupq_n_s8(int8_t x){return dup<int8_t,16>(x);} inline auto vdupq_n_u32(uint32_t x){return dup<uint32_t,4>(x);}
inline uint8x16_t vcombine_u8(uint8x8_t a,uint8x8_t b){uint8x16_t x;std::memcpy(x.v,a.v,8);std::memcpy(x.v+8,b.v,8);return x;}
inline uint8x16_t vqtbl1q_u8(uint8x16_t a,uint8x16_t b){uint8x16_t x;for(int i=0;i<16;++i)x.v[i]=b.v[i]<16?a.v[b.v[i]]:0;return x;}
inline uint8x16_t vshlq_u8(uint8x16_t a,int8x16_t b){uint8x16_t x;for(int i=0;i<16;++i){int s=b.v[i];x.v[i]=(s>=8||s<=-8)?0:s>=0?uint8_t(unsigned(a.v[i])<<s):uint8_t(a.v[i]>>-s);}return x;}
inline auto vshlq_n_u8(uint8x16_t a,int b){return vshlq_u8(a,vdupq_n_s8(b));} inline auto vshrq_n_u8(uint8x16_t a,int b){return vshlq_u8(a,vdupq_n_s8(-b));}
inline uint8x16_t vaddq_u8(uint8x16_t a,uint8x16_t b){for(int i=0;i<16;++i)a.v[i]+=b.v[i];return a;} inline int8x16_t vaddq_s8(int8x16_t a,int8x16_t b){for(int i=0;i<16;++i)a.v[i]+=b.v[i];return a;}
inline uint8x16_t vandq_u8(uint8x16_t a,uint8x16_t b){for(int i=0;i<16;++i)a.v[i]&=b.v[i];return a;} inline uint8x16_t vorrq_u8(uint8x16_t a,uint8x16_t b){for(int i=0;i<16;++i)a.v[i]|=b.v[i];return a;}
template<class To,class From> To bits(From a){static_assert(sizeof(To)==sizeof(From));To x;std::memcpy(&x,&a,sizeof x);return x;}
inline auto vreinterpretq_u32_u8(uint8x16_t a){return bits<uint32x4_t>(a);} inline auto vreinterpretq_u8_u32(uint32x4_t a){return bits<uint8x16_t>(a);} inline auto vreinterpretq_u16_u8(uint8x16_t a){return bits<uint16x8_t>(a);} inline auto vreinterpretq_u8_u16(uint16x8_t a){return bits<uint8x16_t>(a);}
inline uint32_t vgetq_lane_u32(uint32x4_t a,int i){return a.v[i];}
inline void vst1q_u8(uint8_t* p,uint8x16_t a){std::memcpy(p,a.v,16);} inline void vst1_u8(uint8_t* p,uint8x8_t a){std::memcpy(p,a.v,8);}
inline auto vget_low_u8(uint8x16_t a){return load<uint8_t,8>(a.v);} inline auto vget_high_u8(uint8x16_t a){return load<uint8_t,8>(a.v+8);}
template<class T,int N> Vec<T,N> zip(Vec<T,N> a,Vec<T,N> b,int offset){Vec<T,N> x;for(int i=0;i<N/2;++i){x.v[2*i]=a.v[offset+i];x.v[2*i+1]=b.v[offset+i];}return x;}
inline auto vzip1q_u8(uint8x16_t a,uint8x16_t b){return zip(a,b,0);} inline auto vzip2q_u8(uint8x16_t a,uint8x16_t b){return zip(a,b,8);} inline auto vzip1q_u16(uint16x8_t a,uint16x8_t b){return zip(a,b,0);} inline auto vzip2q_u16(uint16x8_t a,uint16x8_t b){return zip(a,b,4);}
inline void vst4q_u8(uint8_t* p,uint8x16x4_t x){for(int i=0;i<16;++i)for(int j=0;j<4;++j)p[4*i+j]=x.val[j].v[i];}
