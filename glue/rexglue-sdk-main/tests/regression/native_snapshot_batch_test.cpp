#include "native_snapshot_resource.h"
#include <array>
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <random>
#include <thread>
#include <unordered_set>
using rex::graphics::gta4_native::NativeSnapshotResource;
struct Item { void* p; size_t size, align; unsigned char value; };
struct Queue { std::mutex mutex; std::condition_variable cv; std::deque<Item> items; bool done=false; };
void Run(unsigned threads) {
  NativeSnapshotResource pool;
  std::array<Queue,4> queues;
  std::array<std::thread,4> workers;
  for(unsigned t=0;t<threads;++t) workers[t]=std::thread([&,t]{
    auto& q=queues[t];
    for(;;){
      std::deque<Item> batch;
      {std::unique_lock lock(q.mutex);q.cv.wait(lock,[&]{return q.done||!q.items.empty();});if(q.items.empty()&&q.done)break;batch.swap(q.items);}
      rex::graphics::gta4_native::NativeSnapshotReturnBatch returns(&pool,nullptr);
      for(auto item:batch){auto* p=static_cast<unsigned char*>(item.p);for(size_t j=0;j<item.size;++j)assert(p[j]==item.value);pool.deallocate(p,item.size,item.align);}
    }
  });
  const size_t sizes[]={1,16,17,128,511,4096,4097,8192,256,1024,0,64};
  std::mt19937 rng(127);
  for(size_t i=0;i<200000;++i){size_t n=sizes[rng()%12],a=i%19==0?64:16;auto* p=static_cast<unsigned char*>(pool.allocate(n,a));assert(reinterpret_cast<uintptr_t>(p)%a==0);auto v=static_cast<unsigned char>(i);std::memset(p,v,n);auto& q=queues[i%threads];{std::lock_guard lock(q.mutex);q.items.push_back({p,n,a,v});}q.cv.notify_one();}
  for(unsigned t=0;t<threads;++t){auto& q=queues[t];{std::lock_guard lock(q.mutex);q.done=true;}q.cv.notify_one();workers[t].join();}
  std::unordered_set<void*> seen;std::vector<void*> live;
  for(int i=0;i<10000;++i){auto* p=pool.allocate(17,16);assert(seen.insert(p).second);live.push_back(p);}for(auto p:live)pool.deallocate(p,17,16);
}
void Nested(){
  NativeSnapshotResource a,b,c;
  std::vector<void*> x,y,z;
  for(int i=0;i<1000;++i){x.push_back(a.allocate(32,16));y.push_back(b.allocate(48,16));z.push_back(c.allocate(64,16));}
  {rex::graphics::gta4_native::NativeSnapshotReturnBatch outer(&a,&b);
    for(int i=0;i<1000;++i){
      a.deallocate(x[i],32,16);
      {rex::graphics::gta4_native::NativeSnapshotReturnBatch inner(&b,nullptr);b.deallocate(y[i],48,16);c.deallocate(z[i],64,16);}
    }
  }
  std::unordered_set<void*> seen;
  for(int i=0;i<1000;++i){x[i]=a.allocate(32,16);y[i]=b.allocate(48,16);z[i]=c.allocate(64,16);assert(seen.insert(x[i]).second);assert(seen.insert(y[i]).second);assert(seen.insert(z[i]).second);}
  for(int i=0;i<1000;++i){a.deallocate(x[i],32,16);b.deallocate(y[i],48,16);c.deallocate(z[i],64,16);}
}
int main(){Nested();for(unsigned t:{1u,2u,4u})Run(t);std::puts("600000 cross-thread transfers and 30000 distinct live allocations passed");}
