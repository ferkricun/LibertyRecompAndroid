#include "native_image_reuse.h"
#include <cassert>
#include <cstdio>
#include <random>
#include <deque>
#include <set>
using namespace rex::graphics::gta4_native;
struct Allocation { uint64_t id; };
int main() {
  NativeImageReusePool<Allocation> pool(32u * 1024 * 1024, 64);
  struct Entry { NativeImageAllocationKey key; uint64_t id, bytes; uint32_t frame; };
  std::deque<Entry> model;
  std::mt19937 rng(841821);
  std::set<uint64_t> released;
  uint64_t bytes = 0, next = 0, admitted = 0, rejected = 0, reused = 0, trimmed = 0;
  uint32_t frame = 0;
  for (unsigned i = 0; i < 200000; ++i) {
    if (i % 1000 == 0) frame = 0; else frame += rng() % 4;
    bool pressure = (i / 31) % 3 == 0;
    NativeImageAllocationKey key{}; key.fields[0] = rng() % 16;
    switch (rng() % 6) {
    case 0: case 1: case 2: {
      const uint64_t n = (rng() % 12000) * 4096ull;
      const uint64_t last = rng() % 4, done = rng() % 4;
      const bool expected = !pressure && n && last <= done && model.size() < 64 && n <= 32u*1024*1024 && bytes <= 32u*1024*1024-n;
      const uint64_t id = ++next;
      assert(pool.CanRetain(n, last, done, pressure) == expected);
      assert(pool.Retain(key, Allocation{id}, n, last, done, frame, pressure) == expected);
      if (expected) { model.push_back({key,id,n,frame}); bytes += n; ++admitted; }
      else ++rejected;
      break;
    }
    case 3: {
      auto it = std::find_if(model.begin(), model.end(), [&](auto& e){return e.key==key;});
      auto found = pool.Take(key);
      assert(bool(found) == (it != model.end()));
      if (found) { assert(found->allocation.id == it->id && found->bytes == it->bytes); bytes -= it->bytes; model.erase(it); ++reused; }
      break;
    }
    default: {
      bool all = i % 197 == 0;
      size_t maximum = all ? SIZE_MAX : 4;
      std::vector<uint64_t> expected;
      for(auto it=model.begin();it!=model.end() && maximum;) {
        if (!all && !pressure && (frame < it->frame || frame-it->frame<600)) {++it;continue;}
        expected.push_back(it->id);bytes-=it->bytes;it=model.erase(it);--maximum;
      }
      std::vector<uint64_t> actual;
      pool.TrimForFrame(frame,all,pressure,[&](const Allocation& a){ assert(released.insert(a.id).second); actual.push_back(a.id); });
      assert(actual == expected); trimmed += actual.size();
      break;
    }
    }
    assert(pool.bytes() == bytes && pool.size() == model.size());
    for(size_t j=0;j<model.size();++j) assert(pool.entries()[j].allocation.id==model[j].id);
  }
  // Explicit bounds and recovery: four per pressure frame, exact-key reuse
  // remains legal, admission resumes after pressure clears.
  NativeImageReusePool<Allocation> p(32u*1024*1024,64);
  for(uint64_t i=0;i<64;++i) { NativeImageAllocationKey k{}; k.fields[0]=i; assert(p.Retain(k,{i},512*1024,5,5,100)); }
  assert(p.bytes()==32u*1024*1024);
  unsigned count=0; p.TrimForFrame(100,false,false,[&](auto&){++count;}); assert(count==0);
  p.TrimForFrame(100,false,true,[&](auto&){++count;}); assert(count==4 && p.bytes()==30u*1024*1024);
  NativeImageAllocationKey k{}; k.fields[0]=63; assert(p.Take(k));
  assert(!p.CanRetain(1,5,5,true)); assert(p.CanRetain(1,5,5,false));
  p.TrimForFrame(100,true,false,[&](auto&){++count;}); assert(p.bytes()==0 && count==63);
  printf("200000 randomized operations; admitted=%llu rejected=%llu reused=%llu trimmed=%llu\n",(unsigned long long)admitted,(unsigned long long)rejected,(unsigned long long)reused,(unsigned long long)trimmed);
}
