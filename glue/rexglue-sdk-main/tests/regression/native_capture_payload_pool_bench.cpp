#include "native_capture_payload_pool.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
#include <sys/resource.h>
using namespace rex::graphics::gta4_native;
struct Result { double ms; long faults; uint64_t hash; size_t hits; };
Result Run(bool reuse, size_t depth, bool variable){
  NativeCapturePayloadPool pool;
  std::vector<NativeCapturePayloadPool::Buffer> live(depth);
  std::vector<uint8_t> guest(262144);
  std::mt19937 rng(821);
  for(auto& x:guest)x=uint8_t(rng());
  size_t hits=0; uint64_t hash=0; rusage a{},b{};
  getrusage(RUSAGE_SELF,&a);
  auto start=std::chrono::steady_clock::now();
  for(size_t i=0;i<32768;++i){
    size_t n=variable?4096+(rng()%258049):32768;
    auto& retired=live[i%depth];
    if(reuse)pool.Return(retired);
    retired={};
    auto payload=reuse?pool.Take(n):NativeCapturePayloadPool::Buffer{};
    hits+=payload.capacity()>=n;
    payload.assign(guest.begin(),guest.begin()+n);
    hash+=payload[i%n]+payload.back();
    retired=std::move(payload);
  }
  auto end=std::chrono::steady_clock::now();getrusage(RUSAGE_SELF,&b);
  return {std::chrono::duration<double,std::milli>(end-start).count(),b.ru_minflt-a.ru_minflt,hash,hits};
}
int main(){for(bool variable:{false,true})for(size_t depth:{4,32,128}){std::vector<double> a,b;std::vector<long> af,bf;size_t hits=0;for(int i=0;i<5;++i){Result x,y;if(i%2){y=Run(true,depth,variable);x=Run(false,depth,variable);}else{x=Run(false,depth,variable);y=Run(true,depth,variable);}assert(x.hash==y.hash);a.push_back(x.ms);b.push_back(y.ms);af.push_back(x.faults);bf.push_back(y.faults);hits=y.hits;}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());std::sort(af.begin(),af.end());std::sort(bf.begin(),bf.end());std::printf("%s depth=%zu direct %.2f ms (%ld faults) pool %.2f ms (%ld faults), hits=%zu/32768\n",variable?"var":"fixed",depth,a[2],af[2],b[2],bf[2],hits);}}
