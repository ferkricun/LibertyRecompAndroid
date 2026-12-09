#include "native_constant_snapshot_banks.h"
#include <array>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <thread>
#include <unordered_set>
using namespace rex::graphics::gta4_native;
using Buffer = NativeConstantSnapshotBank::Buffer;

// One producer hands exclusive buffer ownership to a separate retire thread.
struct Queue {
  std::array<Buffer*, 256> slots{};
  std::atomic<size_t> write{0}, read{0};
  void Push(Buffer* p) {
    auto w = write.load(std::memory_order_relaxed);
    while (w-read.load(std::memory_order_acquire)==slots.size()) std::this_thread::yield();
    slots[w%slots.size()]=p;
    write.store(w+1,std::memory_order_release);
  }
  Buffer* Pop() {
    auto r=read.load(std::memory_order_relaxed);
    while(r==write.load(std::memory_order_acquire))std::this_thread::yield();
    auto* p=slots[r%slots.size()];
    read.store(r+1,std::memory_order_release);
    return p;
  }
};
static void Check() {
  NativeConstantSnapshotBank bank(4096);
  assert(!bank.TakeForOwner());
  std::array<Buffer*, 100> expected{};
  for(auto& p:expected){p=new Buffer(4096);bank.Return(p);}
  for(auto i=expected.rbegin();i!=expected.rend();++i){auto* p=bank.TakeForOwner();assert(p==*i);delete p;}
  assert(!bank.TakeForOwner());
  for(size_t i=0;i<NativeConstantSnapshotBank::kCapacity+10;++i)bank.Return(new Buffer(4096));
  std::unordered_set<Buffer*> seen;
  while(auto* p=bank.TakeForOwner())assert(seen.insert(p).second);
  assert(seen.size()==NativeConstantSnapshotBank::kCapacity);
  for(auto* p:seen)delete p;
  // Mix generic and owner checkout without ever sharing the owner cache.
  for(unsigned i=0;i<64;++i)bank.Return(new Buffer(4096));
  auto* first=bank.TakeForOwner();auto* second=bank.Take();assert(first&&second&&first!=second);
  bank.Return(first);bank.Return(second); // destructor drains both lists
}
static double Run(bool batch,unsigned threads,size_t count){
  NativeConstantSnapshotBank bank(4096);
  for(unsigned i=0;i<2048;++i)bank.Return(new Buffer(4096));
  std::array<Queue,4> queues;
  std::array<std::thread,4> retire;
  const auto begin=std::chrono::steady_clock::now();
  for(unsigned t=0;t<threads;++t)retire[t]=std::thread([&,t]{
    for(size_t i=t;i<count;i+=threads){auto* p=queues[t].Pop();assert(p->size()==4096);assert((*p)[0]==uint8_t(i));assert((*p)[4095]==uint8_t(i>>8));bank.Return(p);}
  });
  for(size_t i=0;i<count;++i){auto* p=batch?bank.TakeForOwner():bank.Take();if(!p)p=new Buffer(4096);(*p)[0]=uint8_t(i);(*p)[4095]=uint8_t(i>>8);queues[i%threads].Push(p);}
  for(unsigned t=0;t<threads;++t)retire[t].join();
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
}
int main(int argc,char**){
  Check();
  for(unsigned threads:{1,2,4}){
    if(argc==1){Run(false,threads,200000);Run(true,threads,200000);printf("%u retire threads passed\n",threads);continue;}
    std::array<double,5> old{},fast{};
    for(size_t i=0;i<old.size();++i){if(i%2){fast[i]=Run(true,threads,200000);old[i]=Run(false,threads,200000);}else{old[i]=Run(false,threads,200000);fast[i]=Run(true,threads,200000);}}
    std::sort(old.begin(),old.end());std::sort(fast.begin(),fast.end());printf("%u threads: %.3f -> %.3f ms\n",threads,old[2],fast[2]);
  }
}
