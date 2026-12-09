#include "native_capture_payload_pool.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <random>
#include <thread>
#include <unordered_set>
using namespace rex::graphics::gta4_native;
using Buffer=NativeCapturePayloadPool::Buffer;
void Bounds(){
  NativeCapturePayloadPool pool;
  for(size_t n:{0u,1u,4095u,262145u}){Buffer b(n);auto cap=b.capacity();pool.Return(b);assert(b.capacity()==cap);}
  for(size_t bin=0;bin<NativeCapturePayloadPool::kBinCount;++bin){
    size_t n=4096u<<bin;
    std::array<Buffer,6> buffers;
    for(auto& b:buffers)b.resize(n,0x91);
    for(auto& b:buffers)pool.Return(b);
    size_t accepted=0;
    for(auto& b:buffers)accepted+=b.capacity()==0;
    assert(accepted==4);
  }
  size_t retained=0;
  std::vector<Buffer> checked;
  for(size_t bin=0;bin<NativeCapturePayloadPool::kBinCount;++bin){
    size_t n=4096u<<bin;
    for(int j=0;j<4;++j){auto b=pool.Take(n);assert(b.empty()&&b.capacity()>=n);retained+=b.capacity();checked.push_back(std::move(b));}
    assert(pool.Take(n).capacity()==0);
  }
  assert(retained<=NativeCapturePayloadPool::kMaximumRetainedBytes);
  Buffer small(5000);pool.Return(small);assert(pool.Take(7000).capacity()==0);auto b=pool.Take(4999);assert(b.capacity()>=4999&&b.empty());
  Buffer oversized(8192);pool.Return(oversized);assert(pool.Take(4500).capacity()==0);assert(pool.Take(8192).capacity()>=8192);
  Buffer large(262144);pool.Return(large);assert(pool.Take(220000).capacity()==0);assert(pool.Take(250000).capacity()>=250000);
}
void BoundaryBestFit(){
  for(size_t n=4096;n<262144;n*=2){
    NativeCapturePayloadPool p;
    Buffer b(n+1); const auto cap=b.capacity(); p.Return(b); assert(!b.capacity());
    auto r=p.Take(n); assert(r.empty() && r.capacity()==cap);
  }
  NativeCapturePayloadPool p;
  Buffer a(6500), b(7000), c(6800); auto cap=a.capacity();
  p.Return(a);p.Return(b);p.Return(c);
  auto x=p.Take(6300); assert(x.capacity()==cap);
  NativeCapturePayloadPool q;
  Buffer big(262144); q.Return(big);
  assert(q.Take(245759).capacity()==0);
  assert(q.Take(245760).capacity()==262144);
}
void Concurrent(){
  NativeCapturePayloadPool pool;std::mutex m;std::condition_variable cv;
  std::deque<std::pair<Buffer,uint8_t>> q;bool done=false;
  std::vector<std::thread> threads;
  for(int t=0;t<3;++t)threads.emplace_back([&]{for(;;){std::pair<Buffer,uint8_t> item;{std::unique_lock l(m);cv.wait(l,[&]{return done||!q.empty();});if(q.empty())return;item=std::move(q.front());q.pop_front();}assert(std::all_of(item.first.begin(),item.first.end(),[&](uint8_t x){return x==item.second;}));pool.Return(item.first);}});
  std::mt19937 rng(196);std::vector<uint8_t> src(262144);
  for(size_t i=0;i<40000;++i){size_t n=4096+(rng()%32768);uint8_t v=uint8_t(i);std::fill_n(src.begin(),n,v);auto b=pool.Take(n);assert(b.empty());b.assign(src.begin(),src.begin()+n);{std::lock_guard l(m);q.emplace_back(std::move(b),v);}cv.notify_one();}
  {std::lock_guard l(m);done=true;}cv.notify_all();for(auto& t:threads)t.join();
}
int main(){Bounds();BoundaryBestFit();Concurrent();std::puts("capacity bounds and 40000 concurrent payload transfers passed");}
