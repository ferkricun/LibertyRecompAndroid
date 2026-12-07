#include "native_producer_shader_masks.h"
#include <array>
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
using namespace rex::graphics::gta4_native;
enum class Stage { Pixel, Vertex };
using Cache = NativeProducerShaderMasks<Stage, Stage::Pixel, Stage::Vertex>;
struct Reference {
  std::unordered_map<uint32_t,Cache::Metadata> metadata;
  std::unordered_map<uint32_t,std::array<uint32_t,2>> devices;
  void Register(uint32_t h, Cache::Metadata m) { metadata[h]=m; }
  void EraseShader(uint32_t h) { metadata.erase(h); }
  void SetShader(uint32_t d, Stage s, uint32_t h) { devices[d][unsigned(s)]=h; }
  void EraseDevice(uint32_t d) { devices.erase(d); }
  void Clear() { metadata.clear(); devices.clear(); }
  bool Resolve(uint32_t d, Cache::Masks& out) {
    Cache::Masks m{};
    auto state=devices.find(d);
    if(state!=devices.end()) for(unsigned i=0;i<2;++i) {
      const auto h=state->second[i];
      if(!h) continue;
      auto it=metadata.find(h);
      if(it==metadata.end()||unsigned(it->second.stage)!=i) return false;
      m.used|=it->second.used_texture_mask;
      if(i==1) m.vertex|=it->second.used_texture_mask;
    }
    out=m; return true;
  }
};
static void compare(Cache& c, Reference& r, uint32_t d) {
  Cache::Masks a{123,456}, b{123,456};
  assert(c.Resolve(d,a)==r.Resolve(d,b));
  assert(a.used==b.used && a.vertex==b.vertex);
  const auto hashes = c.DiagnosticHashes(d);
  const auto state = r.devices.find(d);
  const auto hash = [&](unsigned slot) -> uint64_t {
    if (state == r.devices.end()) return 0;
    const auto entry = r.metadata.find(state->second[slot]);
    return entry == r.metadata.end() ? uint64_t{} : entry->second.hash;
  };
  assert(hashes.vertex == hash(1) && hashes.pixel == hash(0));
}
template<class T> static void setup(T& t) {
  for(unsigned i=1;i<=256;++i) t.Register(i,{i&1?Stage::Pixel:Stage::Vertex,i,i*123u});
  for(unsigned i=0;i<64;++i) {t.SetShader(i,Stage::Pixel,2*i+1);t.SetShader(i,Stage::Vertex,2*i+2);}
  t.SetShader(0,Stage::Pixel,1); t.SetShader(0,Stage::Vertex,2);
}
static volatile uint64_t sink;
template<class T> static double bench(unsigned mode) {
  T t; setup(t); uint64_t sum=0;
  const auto start=std::chrono::steady_clock::now();
  for(unsigned i=0;i<2000000;++i) {
    unsigned device=mode==0?0:mode==1?((i/16)%64):i%64;
    if(mode==3) {device=0;t.SetShader(device,Stage::Pixel,2*(i%128)+1);}
    Cache::Masks m; bool ok=t.Resolve(device,m); assert(ok); sum+=m.used+m.vertex;
  }
  sink=sum;
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
}
int main(int argc,char**) {
  Cache c;Reference r;std::mt19937 rng(0x12345678);
  for(unsigned i=0;i<2000000;++i) {
    uint32_t d=rng()%32,h=rng()%64;Stage stage=Stage(rng()%2);
    switch(rng()%12) {
      case 0: case 1: {Cache::Metadata m{stage,rng(),uint32_t(rng())}; c.Register(h,m);r.Register(h,m);break;}
      case 2: c.EraseShader(h);r.EraseShader(h);break;
      case 3: case 4: c.SetShader(d,stage,h);r.SetShader(d,stage,h);break;
      case 5: c.EraseDevice(d);r.EraseDevice(d);break;
      case 6: if(i%997==0){c.Clear();r.Clear();}break;
      default:break;
    }
    compare(c,r,d);compare(c,r,d);compare(c,r,0);
  }
  // Force device-map rehash while keeping the cache valid, then erase and
  // recreate its target. Re-register and erase each stage's current handle.
  c.Clear(); r.Clear(); setup(c); setup(r);
  compare(c,r,0);
  for (uint32_t d=64;d<100064;++d) {
    c.SetShader(d,Stage::Pixel,1); r.SetShader(d,Stage::Pixel,1);
  }
  compare(c,r,100063); compare(c,r,0);
  c.EraseDevice(100063); r.EraseDevice(100063); compare(c,r,100063);
  c.SetShader(0,Stage::Pixel,1); r.SetShader(0,Stage::Pixel,1); compare(c,r,0);
  c.Register(1,{Stage::Vertex,42,99});r.Register(1,{Stage::Vertex,42,99});compare(c,r,0);
  c.Register(1,{Stage::Pixel,43,101});r.Register(1,{Stage::Pixel,43,101});compare(c,r,0);
  c.EraseShader(2);r.EraseShader(2);compare(c,r,0);
  c.Clear();r.Clear();compare(c,r,0);
  puts("6000000 differential mask and diagnostic hash resolutions plus map growth and invalidation cases passed");
  if(argc<2) return 0;
  for(unsigned mode=0;mode<4;++mode) {
    std::array<double,7> a{},b{};
    for(unsigned i=0;i<7;++i) {
      if(i%2==0){a[i]=bench<Reference>(mode);auto s=sink;b[i]=bench<Cache>(mode);assert(s==sink);}
      else{b[i]=bench<Cache>(mode);auto s=sink;a[i]=bench<Reference>(mode);assert(s==sink);}
    }
    std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
    printf("mode %u: %.3f -> %.3f ms\n",mode,a[3],b[3]);
  }
}
