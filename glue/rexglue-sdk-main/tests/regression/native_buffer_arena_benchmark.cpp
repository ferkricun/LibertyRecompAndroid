#include "native_buffer_arena.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
using namespace rex::graphics::gta4_native;
int main(int argc,char**argv){
  const unsigned active_target = argc>1 ? std::atoi(argv[1]):6000;
  const unsigned operations = 100000;
  std::mt19937 rng(54321);
  NativeBufferArena arena({16ull*1024*1024,256});
  std::vector<uint64_t> live;live.reserve(active_target+1);
  uint64_t checksum=0;unsigned peak=0;
  auto begin=std::chrono::steady_clock::now();
  for(unsigned step=0;step<operations;++step){
    if(live.empty() || (live.size()<active_target && (live.size()<active_target/2||rng()%2))){
      uint64_t size=256+(rng()% (512*1024));
      auto r=arena.Reserve(size); if(!r)return 2;
      checksum=checksum*31+r.allocation.block_id*7+r.allocation.offset;
      if(rng()%13==0){if(!arena.Cancel(r.allocation.id))return 3;}
      else {if(arena.Commit(r.allocation.id)!=NativeBufferArenaStatus::kSuccess)return 4;live.push_back(r.allocation.id);}
    }else{size_t i=rng()%live.size();if(!arena.Release(live[i]))return 5;live[i]=live.back();live.pop_back();}
    if(step%64==0){auto trimmed=arena.TrimFreeBlocks(2ull*16*1024*1024,step,120);checksum+=trimmed.size();}
    if(step%256==0)peak=std::max(peak,unsigned(arena.Snapshot().block_count));
  }
  auto end=std::chrono::steady_clock::now();
  auto s=arena.Snapshot();
  std::printf("target=%u ms=%.3f blocks_peak=%u active=%zu checksum=%llu free=%llu\n",active_target,std::chrono::duration<double,std::milli>(end-begin).count(),peak,live.size(),(unsigned long long)checksum,(unsigned long long)s.free_bytes);
}
