#include "native_descriptor_image_runs.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using rex::graphics::gta4_native::NativeDescriptorImageChangedRuns;
struct Slot { uint64_t generation; std::array<uint64_t, 4> views; };
struct Run { uint32_t d, first, end; auto operator<=>(const Run&) const = default; };
template<class Emit> void Old(const Slot* current, const Slot* published, size_t published_size, uint32_t count, Emit&& emit) {
  for(uint32_t d=0;d<4;++d) {
    auto changed=[&](uint32_t i){return i>=published_size || published[i].generation!=current[i].generation || published[i].views[d]!=current[i].views[d];};
    for(uint32_t i=0;i<count;) {
      if(!changed(i)){++i;continue;} const auto first=i;
      do {++i;} while(i<count && changed(i));
      emit(d,first,i);
    }
  }
}
void Compare(const std::vector<Slot>& cur,const std::vector<Slot>& pub) {
  std::vector<Run> old, now;
  Old(cur.data(),pub.data(),pub.size(),cur.size(),[&](auto d,auto f,auto e){old.push_back({d,f,e});});
  NativeDescriptorImageChangedRuns(cur.data(),pub.data(),pub.size(),cur.size(),[&](auto d,auto f,auto e){now.push_back({d,f,e});});
  std::sort(now.begin(),now.end()); assert(old==now);
}
int main(int argc,char**) {
  std::mt19937_64 rng(0x4fa232); std::vector<Slot> a,b;
  for(size_t r=0;r<50000;++r) {
    a.resize(rng()%257); for(auto& s:a){s.generation=rng();for(auto& v:s.views)v=rng();} b=a;
    for(auto& s:b){if(rng()%8==0) ++s.generation; for(auto& v:s.views)if(rng()%8==0)++v;}
    b.resize(rng()%(a.size()+1)); Compare(a,b);
  }
  std::puts("differential passed"); if(argc==1)return 0;
  for(uint32_t count:{256,4096,32768})for(uint32_t mode:{0,1,2,3,4}) {
    a.resize(count);for(auto& s:a){s.generation=rng();for(auto& v:s.views)v=rng();}b=a;
    for(auto& s:b){if(mode==1 && rng()%100==0)++s.generation; if(mode==2&&rng()%4==0)++s.generation; if(mode==3)for(auto& v:s.views)if(rng()%4==0)++v; if(mode==4)++s.generation;}
    std::vector<Run> writes;writes.reserve(count*4);uint64_t sums[2]{};double times[2][5];
    for(int k=0;k<5;++k)for(int pass=0;pass<2;++pass){int impl=(k+pass)%2;auto start=std::chrono::steady_clock::now();for(int i=0;i<2000;++i){writes.clear();auto emit=[&](auto d,auto f,auto e){writes.push_back({d,f,e});};if(impl)NativeDescriptorImageChangedRuns(a.data(),b.data(),b.size(),a.size(),emit);else Old(a.data(),b.data(),b.size(),a.size(),emit);for(auto w:writes)sums[impl]+=w.d+w.first+w.end;}times[impl][k]=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();}
    assert(sums[0]==sums[1]);std::sort(times[0],times[0]+5);std::sort(times[1],times[1]+5);std::printf("%u %u %.3f %.3f\n",count,mode,times[0][2],times[1][2]);
  }
}
