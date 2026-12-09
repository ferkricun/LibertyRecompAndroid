#include "native_surface_extent_cache.h"
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>
#include <unordered_map>
using namespace rex::graphics::gta4_native;
struct Fixture {
  std::mutex mutex;
  std::atomic<uint64_t> revision{1};
  std::unordered_map<uint32_t, NativeSurfaceExtent> surfaces;
  NativeSurfaceExtentCache cache;
  NativeSurfaceExtentSnapshot Load(uint32_t handle, uint32_t w, uint32_t h) {
    std::lock_guard lock(mutex);
    auto found = surfaces.find(handle);
    return {revision.load(std::memory_order_relaxed), found == surfaces.end()
      ? NativeSurfaceExtent{w,h} : found->second};
  }
  void Write(uint32_t handle, NativeSurfaceExtent extent) {
    std::lock_guard lock(mutex);
    if (extent.width) surfaces[handle]=extent; else surfaces.erase(handle);
    revision.fetch_add(1,std::memory_order_release);
  }
  NativeSurfaceExtent Get(uint32_t h, uint32_t w, uint32_t v) {
    return cache.Get(revision.load(std::memory_order_acquire),h,w,v,[&]{return Load(h,w,v);});
  }
};
int main() {
  Fixture f;
  std::mt19937 rng(42);
  for (unsigned i=0;i<1000000;++i) {
    uint32_t h=(rng()%100)*16+16,w=1+rng()%1024,v=1+rng()%1024;
    if (i%9==0) f.Write(h,{i%3 ? w : 0,v});
    assert(f.Get(h,w,v)==f.Load(h,w,v).extent);
    assert(f.Get(h,w,v)==f.Load(h,w,v).extent);
  }
  // Reader may linearize before or after a concurrent mutation. A stable
  // revision across the call must agree with the independently locked value.
  std::atomic<bool> done{false};
  std::thread writer([&]{for(uint32_t i=1;i<=100000;++i) f.Write(16,{i,i+1});done.store(true,std::memory_order_release);});
  unsigned stable=0;
  while(!done.load(std::memory_order_acquire)) {
    auto a=f.revision.load(std::memory_order_acquire);
    auto got=f.Get(16,1,1); auto exact=f.Load(16,1,1);
    if(a==exact.revision){assert(got==exact.extent);++stable;}
  }
  writer.join(); assert((f.Get(16,1,1)==NativeSurfaceExtent{100000,100001}));
  printf("1000000 sequential comparisons, %u stable concurrent windows\n",stable);
  for(unsigned i=0;i<16;++i)f.Write(0x10000+i*16,{1280,720});
  for(int trial=0;trial<5;++trial) {
    auto run=[&](bool fast){uint64_t sum=0;auto begin=std::chrono::steady_clock::now();
      for(unsigned i=0;i<2000000;++i){uint32_t h=0x10000+(i%16)*16;
        auto e=fast?f.Get(h,640,480):f.Load(h,640,480).extent;sum+=e.width+e.height;}
      assert(sum==4000000000ull);return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();};
    double a,b;if(trial%2){b=run(true);a=run(false);}else{a=run(false);b=run(true);}printf("locked %.3f ms, memo %.3f ms\n",a,b);
  }
}
