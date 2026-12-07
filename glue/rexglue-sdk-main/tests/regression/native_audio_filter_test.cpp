#include "gta4_audio_filter_block.h"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <cstring>
#include <limits>

using namespace gta4::audio;
union Register { uint64_t u64; int64_t s64; uint32_t u32; float f32; double f64; };
struct Condition {
  bool eq{};
  template<typename T> void compare(T a, T b, int) { eq = a == b; }
};
struct Context {
  Register r1{}, r10{}, r11{}, f0{}, f1{}, f2{}, f3{}, f4{}, f5{}, f6{}, f7{}, f8{}, f9{}, f10{}, f11{}, f12{}, f13{};
  struct { void disableFlushMode() {} } fpscr;
  std::array<Register*, 14> registers() {
    return {&f0,&f1,&f2,&f3,&f4,&f5,&f6,&f7,&f8,&f9,&f10,&f11,&f12,&f13};
  }
};
constexpr uint32_t kSP=256, kSamples=1024;
using Memory=std::array<uint32_t, 768>;
#define REX_LOAD_U32(addr) __builtin_bswap32(*reinterpret_cast<volatile uint32_t*>(base+(addr)))
#define REX_STORE_U32(addr, val) (*reinterpret_cast<volatile uint32_t*>(base+(addr))=__builtin_bswap32(val))

void Reference(Context& ctx, uint8_t* base, bool a, bool b) {
  Register temp{}, r30{}, r27{};
  r30.u64=a; r27.u64=b;
  Condition cr6;
  int xer=0;
#include "audio_filter_reference.inc"
}

void Optimized(Context& ctx,uint8_t* base,bool a,bool b) {
  FilterBlockState state;
  const auto regs=ctx.registers();
  for(unsigned i=0;i<regs.size();++i)state.f[i]=regs[i]->f64;
  const uint32_t sp=ctx.r1.u32, samples=ctx.r11.u32-8;
  for(unsigned off=96;off<=128;off+=4)state.stack[(off-96)/4]=REX_LOAD_U32(sp+off);
  for(unsigned off=144;off<=176;off+=4)state.stack[(off-96)/4]=REX_LOAD_U32(sp+off);
  const auto read=[&](unsigned i){return REX_LOAD_U32(samples+i*4);};
  const auto write=[&](unsigned i,uint32_t v){REX_STORE_U32(samples+i*4,v);};
  if(a&&b)RunFilterBlock<true,true>(state,read,write);
  else if(a)RunFilterBlock<true,false>(state,read,write);
  else if(b)RunFilterBlock<false,true>(state,read,write);
  else RunFilterBlock<false,false>(state,read,write);
  if(a)for(unsigned off=164;off<=176;off+=4)REX_STORE_U32(sp+off,state.stack[(off-96)/4]);
  if(b)for(unsigned off=116;off<=128;off+=4)REX_STORE_U32(sp+off,state.stack[(off-96)/4]);
  for(unsigned i=0;i<regs.size();++i)regs[i]->f64=state.f[i];
  ctx.r10.u64=0;
  ctx.r11.u64+=1024;
}

void Prepare(Context& ctx, Memory& mem, std::mt19937& rng, unsigned trial) {
  auto* base=reinterpret_cast<uint8_t*>(mem.data());
  for(auto& w:mem)w=rng();
  ctx.r1.u64=kSP;ctx.r10.u64=32;ctx.r11.u64=kSamples+8;
  auto bits=[&](bool sample){
    uint32_t r=rng();
    if(trial%7==0 && (r&7)==0)return (r&0x807fffff); // subnormals, both signs
    if(trial%11==0 && (r&7)==0)return (r&0x80000000); // signed zero
    return std::bit_cast<uint32_t>(float(int(r%2001)-1000)/(sample?1024.f:4096.f));
  };
  for(unsigned off=96;off<=128;off+=4)REX_STORE_U32(kSP+off,bits(false));
  for(unsigned off=144;off<=176;off+=4)REX_STORE_U32(kSP+off,bits(false));
  for(unsigned i=0;i<256;++i)REX_STORE_U32(kSamples+4*i,bits(true));
  auto regs=ctx.registers();
  for(auto* r:regs)r->f64=double(std::bit_cast<float>(bits(true)));
  for(unsigned i=0;i<5;++i)regs[7+i]->f64=double(std::bit_cast<float>(REX_LOAD_U32(kSP+96+4*i)));
}

int main(int argc,char**) {
  std::mt19937 rng(4129);
  for(unsigned t=0;t<20000;++t){
    Context x;Memory m;Prepare(x,m,rng,t);
    Context y=x;Memory n=m;
    bool a=t&1,b=t&2;
    Reference(x,reinterpret_cast<uint8_t*>(m.data()),a,b);
    Optimized(y,reinterpret_cast<uint8_t*>(n.data()),a,b);
    assert(m==n);
    auto xr=x.registers(),yr=y.registers();
    for(unsigned i=0;i<xr.size();++i)assert(std::bit_cast<uint64_t>(xr[i]->f64)==std::bit_cast<uint64_t>(yr[i]->f64));
    assert(x.r10.u64==y.r10.u64 && x.r11.u64==y.r11.u64 && x.r1.u64==y.r1.u64);
  }
  assert(FilterBlockAddressDomain(0x40001000,0x40002008,32));
  assert(FilterBlockAddressDomain(0x40001000,0xA0001008,32));
  assert(!FilterBlockAddressDomain(0x40001000,0x40001068,32));
  assert(!FilterBlockAddressDomain(0x40001000,0x7EFFFF08,32));
  assert(!FilterBlockAddressDomain(0x40001000,0xFFFFFF08,32));
  assert(!FilterBlockAddressDomain(0xA0001000,0xC0002008,32));
  assert(!FilterBlockAddressDomain(0x40001000,0x40002008,31));
  std::puts("20000 original-loop comparisons: complete memory, all 14 FP registers and GPRs matched bit-for-bit");
  if(argc>1){
    Context original;Memory initial;Prepare(original,initial,rng,1);
    for(unsigned mode=1;mode<=3;++mode){
      for(auto fn:{Reference,Optimized}){
        uint64_t checksum=0;
        auto begin=std::chrono::steady_clock::now();
        for(unsigned i=0;i<100000;++i){
          Context ctx=original;Memory mem=initial;
          fn(ctx,reinterpret_cast<uint8_t*>(mem.data()),mode&1,mode&2);
          checksum+=mem[(kSamples/4)+(i%256)];
        }
        auto end=std::chrono::steady_clock::now();
        std::printf("mode=%u %s %.3f ms checksum=%llu\n",mode,fn==Reference?"original":"native",std::chrono::duration<double,std::milli>(end-begin).count(),(unsigned long long)checksum);
      }
    }
  }
}
