#if defined(GTA4_TEST_BASELINE_SNAPSHOT)
#include "native_snapshot_resource.h"
#else
#include "native_snapshot_resource_sharded.h"
#endif
#include <array>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdint>
#include <deque>
#include <memory>
#include <thread>
#include <unordered_set>
#if defined(GTA4_TEST_BASELINE_SNAPSHOT)
using rex::graphics::gta4_native::NativeSnapshotResource;
#else
using NativeSnapshotResource = rex::graphics::gta4_native::NativeShardedSnapshotResource;
#endif
struct Item { void* p; size_t n,a; unsigned char value; };
struct Queue { std::mutex m; std::condition_variable cv; std::deque<Item> q; bool done=false; };
static void Run(size_t count, unsigned threads) {
  NativeSnapshotResource pool;
  std::array<Queue,4> queues;
  std::array<std::thread,4> workers;
  for(unsigned t=0;t<threads;++t) workers[t]=std::thread([&,t]{
    auto& q=queues[t];
    for(;;){
      std::deque<Item> batch;
      {std::unique_lock l(q.m);q.cv.wait(l,[&]{return q.done||!q.q.empty();});if(q.q.empty()&&q.done)break;batch.swap(q.q);}
      for(auto x:batch){auto* p=static_cast<unsigned char*>(x.p);for(size_t j=0;j<x.n;++j)assert(p[j]==x.value);pool.deallocate(x.p,x.n,x.a);}
    }
  });
  const size_t sizes[]={32,48,256,512,1024,160,80,96,144,13,0,64};
  for(size_t i=0;i<count;++i){size_t n=sizes[(i/16+i%3)%12], a=(i%17==0)?64:16;auto* p=static_cast<unsigned char*>(pool.allocate(n,a));assert(reinterpret_cast<uintptr_t>(p)%a==0);auto v=static_cast<unsigned char>(i);std::memset(p,v,n);auto& q=queues[i%threads];{std::lock_guard l(q.m);q.q.push_back({p,n,a,v});}q.cv.notify_one();}
  for(unsigned t=0;t<threads;++t){auto& q=queues[t];{std::lock_guard l(q.m);q.done=true;}q.cv.notify_one();workers[t].join();}
  std::unordered_set<void*> seen;std::vector<void*> live;
  for(int i=0;i<10000;++i){auto p=pool.allocate(32,16);assert(seen.insert(p).second);live.push_back(p);}for(auto p:live)pool.deallocate(p,32,16);
  std::vector<std::shared_ptr<std::array<int,64>>> objects;
  for(int i=0;i<10000;++i){auto p=std::allocate_shared<std::array<int,64>>(std::pmr::polymorphic_allocator<std::array<int,64>>(&pool));(*p)[0]=i;objects.push_back(std::move(p));}
  std::thread retire([&]{for(int i=0;i<10000;++i){assert((*objects[i])[0]==i);objects[i].reset();}});retire.join();
}
int main(){for(unsigned t:{1u,2u,4u}){auto start=std::chrono::steady_clock::now();Run(200000,t);std::printf("%u threads %.2f ms\n",t,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());}}
