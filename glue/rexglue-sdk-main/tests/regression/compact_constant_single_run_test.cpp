#include "compact_constant_payload.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace rex::graphics::gta4_native;
template <typename Delta>
bool CaptureOld(std::span<const uint8_t> source,
                                   uint64_t bits, uint32_t bytes_per_element,
                                   Delta& result) {
  result.ranges.clear();
  result.payload.clear();
  result.complete_snapshot = false;
  if (!bytes_per_element || source.size() > std::numeric_limits<uint32_t>::max())
    return false;
  if (!bits) return true;
  const size_t groups = source.size() / bytes_per_element;
  if (groups < 64 && (bits >> groups)) return false;
  const size_t payload_size = size_t(std::popcount(bits)) * bytes_per_element;
  const size_t run_count = std::popcount(bits & ~(bits << 1));
  result.payload.reserve(payload_size);
  result.ranges.reserve(run_count);
  dirty_state_delta_internal::ForEachCompactDirtyRun(bits, [&](uint32_t first, uint32_t count) {
    const uint32_t offset = first * bytes_per_element;
    const uint32_t length = count * bytes_per_element;
    result.ranges.push_back({offset, static_cast<uint32_t>(result.payload.size()), length});
    result.payload.insert(result.payload.end(), source.begin() + offset,
                          source.begin() + offset + length);
  });
  return true;
}

struct Range {uint32_t destination_offset,payload_offset,byte_count;bool operator==(const Range&) const=default;};
struct Delta {std::vector<Range> ranges; std::vector<uint8_t> payload; bool complete_snapshot=false;};
static uint64_t run(unsigned start,unsigned count){return (count==64?~uint64_t{0}:((uint64_t{1}<<count)-1))<<start;}
static void compare(std::span<const uint8_t> s,uint64_t mask,unsigned width,Delta& a,Delta& b){a.complete_snapshot=b.complete_snapshot=true;assert(CaptureOld(s,mask,width,a)==CaptureCompactConstantPayload(s,mask,width,b));assert(a.ranges==b.ranges&&a.payload==b.payload&&a.complete_snapshot==b.complete_snapshot);}
volatile uint64_t sink;
template<bool New> double bench(const std::vector<uint64_t>& masks,const std::array<uint8_t,4096>& data,bool fresh){Delta reused;uint64_t sum=0;auto t=std::chrono::steady_clock::now();for(unsigned rep=0;rep<256;++rep)for(auto m:masks){Delta tmp;auto& d=fresh?tmp:reused;if constexpr(New)CaptureCompactConstantPayload(data,m,64,d);else CaptureOld(data,m,64,d);sum+=d.payload.size()+d.ranges.size();if(!d.payload.empty())sum+=d.payload.front()+d.payload.back();}sink=sum;return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();}
int main(int argc,char**){std::mt19937_64 rng(93741);std::array<uint8_t,4096> data;for(auto& b:data)b=rng();Delta a,b;unsigned n=0;for(unsigned width:{1u,7u,64u})for(unsigned groups=0;groups<=64;++groups){auto s=std::span<const uint8_t>(data).first(width*groups);for(unsigned start=0;start<64;++start)for(unsigned count=1;count<=64-start;++count){compare(s,run(start,count),width,a,b);++n;}}for(unsigned i=0;i<300000;++i){unsigned w=rng()%65,g=rng()%65;compare(std::span<const uint8_t>(data).first(w*g),rng(),w,a,b);++n;}printf("%u comparisons passed\n",n);if(argc<2)return 0;for(unsigned mode=0;mode<4;++mode){std::vector<uint64_t> masks(4096);for(auto& m:masks){unsigned st=rng()%64,c=1+rng()%(64-st);m=mode==0?run(st,c):mode==1?rng():mode==2?(rng()%4?run(st,c):rng()):(rng()&rng()&rng());}for(bool fresh:{false,true}){std::array<double,7>x{},y{};for(unsigned i=0;i<7;++i){if(i%2==0){x[i]=bench<false>(masks,data,fresh);auto v=sink;y[i]=bench<true>(masks,data,fresh);assert(v==sink);}else{y[i]=bench<true>(masks,data,fresh);auto v=sink;x[i]=bench<false>(masks,data,fresh);assert(v==sink);}}std::sort(x.begin(),x.end());std::sort(y.begin(),y.end());printf("mode %u fresh %d %.3f -> %.3f ms\n",mode,fresh,x[3],y[3]);}}}
