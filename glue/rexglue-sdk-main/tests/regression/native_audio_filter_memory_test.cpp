#include "gta4_audio_filter_memory.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
using State=gta4::audio::FilterBlockState;
using Input=std::array<uint32_t,768>;
template<bool A,bool B,bool Direct> __attribute__((noinline)) void run(State& s,uint8_t* base,uint32_t samples){
 if constexpr(Direct){auto* const words=reinterpret_cast<volatile uint32_t*>(base+samples);gta4::audio::RunContiguousFilterBlock<A,B>(s,words);}
 else gta4::audio::RunFilterBlock<A,B>(s,[&](unsigned i){return __builtin_bswap32(*reinterpret_cast<volatile uint32_t*>(base+uint32_t(samples+i*4)));},[&](unsigned i,uint32_t v){*reinterpret_cast<volatile uint32_t*>(base+uint32_t(samples+i*4))=__builtin_bswap32(v);});
}
void prepare(State& s, Input& x, std::mt19937& rng,unsigned t){auto bits=[&](bool sample){uint32_t r=rng();if(t%7==0&&(r&7)==0)return r&0x807fffff;if(t%11==0&&(r&7)==0)return r&0x80000000;return std::bit_cast<uint32_t>(float(int(r%2001)-1000)/(sample?1024.f:4096.f));};for(auto& a:s.stack)a=bits(false);for(auto& a:s.f)a=double(std::bit_cast<float>(bits(true)));for(auto& a:x)a=__builtin_bswap32(bits(true));}
template<bool A,bool B> void test(std::mt19937& rng,bool benchmark){for(unsigned t=0;t<10000;++t){State a;Input x;prepare(a,x,rng,t);State b=a;Input y=x;uint32_t off=4*(rng()%513);run<A,B,false>(a,reinterpret_cast<uint8_t*>(x.data()),off);run<A,B,true>(b,reinterpret_cast<uint8_t*>(y.data()),off);assert(x==y);assert(a.stack==b.stack);assert(!std::memcmp(a.f.data(),b.f.data(),sizeof(a.f)));}if(!benchmark)return;State a;Input x;prepare(a,x,rng,1);double ts[2][7];uint64_t sums[2];for(unsigned r=0;r<7;++r)for(unsigned k=0;k<2;++k){unsigned mode=(r+k)&1;uint64_t sum=0;auto start=std::chrono::steady_clock::now();for(unsigned t=0;t<20000;++t){Input y=x;State s=a;uint32_t off=4*(t%513);if(mode)run<A,B,true>(s,reinterpret_cast<uint8_t*>(y.data()),off);else run<A,B,false>(s,reinterpret_cast<uint8_t*>(y.data()),off);sum+=y[(off/4)+(t%256)];}ts[mode][r]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();sums[mode]=sum;}assert(sums[0]==sums[1]);for(auto& t:ts)std::sort(t,t+7);printf("%d%d %.3f -> %.3f ms\n",A,B,ts[0][3],ts[1][3]);}
int main(int argc,char**){std::mt19937 rng(4129);test<false,false>(rng,argc>1);test<true,false>(rng,argc>1);test<false,true>(rng,argc>1);test<true,true>(rng,argc>1);puts("PASS 40000 blocks");}
