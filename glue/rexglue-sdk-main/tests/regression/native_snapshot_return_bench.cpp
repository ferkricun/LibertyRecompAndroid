#include "native_snapshot_resource.h"
#include <barrier>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>
#include <algorithm>
using namespace rex::graphics::gta4_native;
double run(bool batched, size_t batch_size) {
  NativeSnapshotResource a,b;
  std::vector<void*> p(batch_size),q(batch_size);
  const size_t iterations=65536/batch_size*16;
  std::barrier sync(2);
  std::thread retire([&] {
    for(size_t i=0;i<iterations;++i){sync.arrive_and_wait();{
      NativeSnapshotReturnBatch scope(batched?&a:nullptr,batched?&b:nullptr);
      for(size_t j=0;j<batch_size;++j){a.deallocate(p[j],64,16);b.deallocate(q[j],128,16);}
    }sync.arrive_and_wait();}
  });
  auto t=std::chrono::steady_clock::now();
  for(size_t i=0;i<iterations;++i){for(size_t j=0;j<batch_size;++j){p[j]=a.allocate(64,16);q[j]=b.allocate(128,16);}sync.arrive_and_wait();sync.arrive_and_wait();}
  auto end=std::chrono::steady_clock::now();retire.join();return std::chrono::duration<double,std::milli>(end-t).count();
}
int main(){for(size_t n:{16,64,256,1024}){std::vector<double> a,b;for(int i=0;i<5;++i){if(i%2){b.push_back(run(true,n));a.push_back(run(false,n));}else{a.push_back(run(false,n));b.push_back(run(true,n));}}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());std::printf("batch %zu: direct %.2f ms scoped %.2f ms\n",n,a[2],b[2]);}}
