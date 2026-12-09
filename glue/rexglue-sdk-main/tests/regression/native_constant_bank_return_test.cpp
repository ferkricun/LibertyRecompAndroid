#include "native_constant_snapshot_banks.h"
#include <algorithm>
#include <cassert>
#include <barrier>
#include <chrono>
#include <cstdio>
#include <thread>
#include <unordered_set>
using namespace rex::graphics::gta4_native;
using Bank=NativeConstantSnapshotBank;
using Scope=NativeConstantBankReturnScope;
void Bounds(){
  Bank a(4096),b(3584),other(16);
  {Scope scope(&a,&b);
    for(size_t i=0;i<Bank::kCapacity+129;++i)a.ReturnScoped(new Bank::Buffer(4096));
    b.ReturnScoped(new Bank::Buffer(3584));
    a.ReturnScoped(new Bank::Buffer(7));
    {Scope nested(&other,nullptr);other.ReturnScoped(new Bank::Buffer(16));b.ReturnScoped(new Bank::Buffer(3584));}
  }
  std::unordered_set<Bank::Buffer*> seen;
  for(size_t i=0;i<Bank::kCapacity;++i){auto* p=a.Take();assert(p&&p->size()==4096&&seen.insert(p).second);}
  assert(!a.Take());for(auto* p:seen)delete p;
  for(int i=0;i<2;++i){auto* p=b.Take();assert(p&&p->size()==3584);delete p;}assert(!b.Take());
  auto* p=other.Take();assert(p&&p->size()==16);delete p;assert(!other.Take());
}
double Run(bool grouped,unsigned workers,size_t n){
  Bank a(4096),b(3584);
  constexpr size_t iterations=128;
  std::vector<Bank::Buffer*> x(n),y(n);
  std::barrier sync(int(workers+1));
  std::vector<std::thread> threads;
  for(unsigned t=0;t<workers;++t)threads.emplace_back([&,t]{for(size_t i=0;i<iterations;++i){sync.arrive_and_wait();{Scope scope(grouped?&a:nullptr,grouped?&b:nullptr);for(size_t j=t;j<n;j+=workers){assert(x[j]->front()==uint8_t(j+i)&&y[j]->back()==uint8_t(j-i));if(grouped){a.ReturnScoped(x[j]);b.ReturnScoped(y[j]);}else{a.Return(x[j]);b.Return(y[j]);}}}sync.arrive_and_wait();}});
  auto start=std::chrono::steady_clock::now();
  for(size_t i=0;i<iterations;++i){std::unordered_set<Bank::Buffer*> seen;for(size_t j=0;j<n;++j){auto* p=a.TakeForOwner();auto* q=b.TakeForOwner();if(!p)p=new Bank::Buffer(4096);if(!q)q=new Bank::Buffer(3584);assert(p->size()==4096&&q->size()==3584&&seen.insert(p).second&&seen.insert(q).second);p->front()=uint8_t(j+i);q->back()=uint8_t(j-i);x[j]=p;y[j]=q;}sync.arrive_and_wait();sync.arrive_and_wait();}
  auto end=std::chrono::steady_clock::now();for(auto& t:threads)t.join();return std::chrono::duration<double,std::milli>(end-start).count();
}
int main(int argc,char**){Bounds();for(unsigned w:{1u,2u,4u}){Run(false,w,256);Run(true,w,256);}std::puts("bounds, nested scopes and 393216 checked cross-thread transfers passed");if(argc>1)for(unsigned w:{1u,2u,4u}){std::vector<double>a,b;for(int i=0;i<5;++i){if(i%2){b.push_back(Run(true,w,1024));a.push_back(Run(false,w,1024));}else{a.push_back(Run(false,w,1024));b.push_back(Run(true,w,1024));}}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());std::printf("%u threads direct %.2f ms / batched %.2f ms\n",w,a[2],b[2]);}}
