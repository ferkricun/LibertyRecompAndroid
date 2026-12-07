#include "native_constant_snapshot_prefix.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <array>
#include <chrono>
using namespace rex::graphics::gta4_native;
struct Version {
  std::shared_ptr<const std::vector<uint8_t>> data;
  size_t valid=0;
  bool shared=false;
};
struct Copy {
  size_t bytes=0, calls=0;
  auto operator()(const std::vector<uint8_t>& canonical, size_t n) {
    ++calls; bytes+=n;
    auto data=std::make_shared<std::vector<uint8_t>>(canonical.size(),0xDE);
    std::copy_n(canonical.begin(),n,data->begin());
    return data;
  }
};
static void capture(Version& v, const std::vector<uint8_t>& bank, size_t n, Copy& copy) {
  if(!v.data) {v.data=copy(bank,n);v.valid=n;}
  else ExtendConstantPrefix(v.data,v.valid,v.shared,bank,n,copy);
}
struct Retained { Version v; std::vector<uint8_t> expected; };
static void verify(const Retained& r) {
  assert(r.v.data && r.v.valid<=r.v.data->size());
  assert(std::equal(r.expected.begin(),r.expected.begin()+r.v.valid,r.v.data->begin()));
}
int main() {
  std::mt19937 rng(0x419337);
  size_t reused=0, detached=0, copies=0;
  for(size_t size : {size_t(4096),size_t(3584),size_t(17)}) {
    std::vector<uint8_t> bank(size);
    Version cur;
    Copy copy;
    std::array<Retained,32> old{};
    for(unsigned i=0;i<200000;++i) {
      size_t n=1+rng()%size;
      if(i%3==0) n=std::min(size,size_t(256));
      capture(cur,bank,n,copy);
      assert(std::equal(bank.begin(),bank.begin()+cur.valid,cur.data->begin()));
      old[i%old.size()]={cur,bank};
      if(i%7==0) { // Same version extended; no prior consumer reads the tail.
        const bool shared=cur.shared;
        const auto before=cur.valid;
        capture(cur,bank,std::min(size,cur.valid+size/4+1),copy);
        detached+=shared && before<cur.valid;
      }
      size_t first=rng()%size;
      if(i%2==0 && cur.valid<size) first=cur.valid+rng()%(size-cur.valid);
      bank[first]^=1;
      if(first+1<size) bank[first+1]^=0x80;
      Version next;
      if(CanShareConstantPrefix(cur.valid,size,first)) {
        next={cur.data,cur.valid,true}; ++reused;
      }
      cur=std::move(next);
      if(i%17==0) for(const auto& r:old) if(r.v.data) verify(r);
    }
    for(const auto& r:old) if(r.v.data) verify(r);
    copies+=copy.calls;
  }
  assert(!CanShareConstantPrefix(0,4096,4096));
  assert(!CanShareConstantPrefix(4096,4096,4096));
  assert(!CanShareConstantPrefix(256,4096,255));
  assert(CanShareConstantPrefix(256,4096,256));
  assert(reused>0 && detached>0);
  printf("600000 randomized transitions; %zu shared prefixes, %zu shared extensions detached, %zu snapshot allocations\n",reused,detached,copies);
  { // Copy-on-extension must not mutate any byte of the old allocation.
    std::vector<uint8_t> bank(32, 1); Copy copy; Version old, next;
    capture(old,bank,8,copy);
    const auto before=*old.data;
    bank[8]=7;
    next={old.data,old.valid,true};
    capture(next,bank,4,copy);
    assert(next.data==old.data && next.valid==8 && next.shared);
    capture(next,bank,16,copy);
    assert(next.data!=old.data && !next.shared && next.valid==16);
    assert(*old.data==before && (*next.data)[8]==7);
    capture(next,bank,32,copy);
    assert(next.valid==32 && std::equal(bank.begin(),bank.end(),next.data->begin()));
  }
  // Controlled workload: 1024-byte prefix, 4096-byte bank, 64 in-flight draws.
  // A tail-only write can reuse the previous partial snapshot with no copy.
  for(unsigned mode=0;mode<4;++mode) {
    std::array<double,7> oldms{},newms{};
    size_t original_bytes=0, optimized_bytes=0;
    for(unsigned trial=0;trial<7;++trial) for(unsigned pass=0;pass<2;++pass) {
      const bool optimized=(trial+pass)%2;
      std::vector<uint8_t> bank(4096); Version v; Copy copy;
      std::array<Version,64> queue{};
      auto start=std::chrono::steady_clock::now();
      for(unsigned i=0;i<200000;++i) {
        size_t first=mode==0?3072:mode==1?0:mode==2?(i%4?3072:0):3072;
        bank[first]^=1;
        Version next;
        if(optimized && v.data && CanShareConstantPrefix(v.valid,bank.size(),first)) next={v.data,v.valid,true};
        capture(next,bank,mode==3 && i%4==0?2048:1024,copy);
        if(mode==3 && i%4==1) capture(next,bank,3072,copy);
        v=std::move(next);queue[i%64]=v;
      }
      auto end=std::chrono::steady_clock::now();
      double ms=std::chrono::duration<double,std::milli>(end-start).count();
      if(optimized){newms[trial]=ms;optimized_bytes=copy.bytes;}else{oldms[trial]=ms;original_bytes=copy.bytes;}
    }
    std::sort(oldms.begin(),oldms.end());std::sort(newms.begin(),newms.end());
    printf("mode %u bytes in snapshot allocations %zu -> %zu; median %.3f -> %.3f ms\n",mode,original_bytes,optimized_bytes,oldms[3],newms[3]);
  }
}
