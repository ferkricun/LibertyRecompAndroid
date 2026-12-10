#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
union Reg {float f32; uint32_t u32; int64_t s64;};
struct Context {double f[14]; Reg r10,r11;};
struct CR {bool eq; template<class T> void compare(T a,T b,int){eq=a==b;}};
#define ADDR ctx.r11.u32
#define ADDR64 ctx.r11.s64
#define COUNT ctx.r10.u32
#define COUNT64 ctx.r10.s64
#define U temp.u32
#define T temp.f32
#define R(x) __builtin_bswap32(*(volatile uint32_t*)(base+uint32_t(x)))
#define W(x,y) (*(volatile uint32_t*)(base+uint32_t(x))=__builtin_bswap32(y))
#define M(a,b,c) double(float(std::fma(a,b,c)))
#define D(x) double(float(x))
#include "loops.inc"
#undef T
#undef U
#undef R
#undef W
#undef M
#undef D
using Mem = std::array<uint32_t,512>;
struct Data { Context ctx; Mem mem; uint32_t obj; };
static std::mt19937 rng(862);
Data fixture(unsigned t){Data d{}; for(auto&f:d.ctx.f)f=(int(rng()%2001)-1000)/8000.; for(auto&m:d.mem)m=__builtin_bswap32(std::bit_cast<uint32_t>(float((int(rng()%2001)-1000)/1000.))); d.ctx.r11.s64=64; d.ctx.r10.s64=32; d.obj=t%3==0?64+(rng()%256)*4-60:1500;return d;}
using Fn=void(*)(Context&,uint8_t*,uint32_t);
void run(Fn f,Data&d){f(d.ctx,reinterpret_cast<uint8_t*>(d.mem.data()),d.obj);}
void eq(const Data&a,const Data&b){assert(!memcmp(a.ctx.f,b.ctx.f,sizeof(a.ctx.f))&&a.ctx.r10.s64==b.ctx.r10.s64&&a.ctx.r11.s64==b.ctx.r11.s64&&a.mem==b.mem);}
static volatile uint64_t checksum;
double bench(Fn f,const std::vector<Data>& inputs){uint64_t sum=0;auto start=std::chrono::steady_clock::now();for(unsigned i=0;i<16384;i++){Data d=inputs[i%inputs.size()];run(f,d);sum+=d.mem[(i%256)+16];}auto end=std::chrono::steady_clock::now();checksum=sum;return std::chrono::duration<double,std::milli>(end-start).count();}
int main(int argc,char**){for(unsigned i=0;i<20000;i++){auto a=fixture(i),b=a,c=a;run(a0,a);run(a1,b);run(a2,c);eq(a,b);eq(a,c);a=fixture(i);b=c=a;run(b0,a);run(b1,b);run(b2,c);eq(a,b);eq(a,c);}puts("80000 loop state comparisons passed");if(argc==1)return 0;std::vector<Data>d;for(unsigned i=0;i<512;i++)d.push_back(fixture(i));for(auto [f,g]:{std::pair{&a0,&a1},std::pair{&b0,&b1},std::pair{&a0,&a2},std::pair{&b0,&b2}}){std::array<double,7>a{},b{};for(int i=0;i<7;i++){uint64_t x,y;if(i%2){b[i]=bench(g,d);y=checksum;a[i]=bench(f,d);x=checksum;}else{a[i]=bench(f,d);x=checksum;b[i]=bench(g,d);y=checksum;}assert(x==y);}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());printf("%.3f %.3f\n",a[3],b[3]);}}
