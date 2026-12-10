#include "native_owned_commands.h"
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>
#include <vector>
using namespace rex::graphics::gta4_native;
struct Command {
  inline static std::atomic<unsigned> alive{0};
  unsigned id=0;
  std::vector<unsigned char> payload;
  Command() {++alive;}
  ~Command() {--alive;}
  void RecycleInPlace() { id=0; payload.clear(); }
};
int main() {
  using Pool=NativeCommandPool<Command>;
  using Owner=Pool::Owner;
  {
    Pool pool;
    std::vector<Owner> keep, batch;
    for(unsigned i=0;i<8192;++i) {
      auto p=pool.Make(); p->id=i+1; p->payload.resize(128,42);
      (i%128==0?keep:batch).push_back(std::move(p));
    }
    auto initial=pool.TryGetProducerStatistics();
    assert(initial && initial->live==8192 && initial->slabs==128);
    std::thread retire([&]{pool.RetireBatch(batch);});
    for(unsigned i=0;i<512;++i) pool.TryTrimIdleSlab();
    retire.join();
    size_t trimmed=0;
    for(unsigned i=0;i<512;++i) trimmed+=pool.TryTrimIdleSlab();
    auto stats=pool.TryGetProducerStatistics();
    assert(stats && stats->live==keep.size() && stats->free>=2048 && stats->slabs<128);
    for(unsigned i=0;i<keep.size();++i) assert(keep[i]->id==i*128+1 && keep[i]->payload[0]==42);
    // Force regrowth and exercise both destructor and recycled returns.
    pool.SetRecycling(false);
    for(unsigned i=0;i<8192;++i) {auto p=pool.Make();p->id=i+1;batch.push_back(std::move(p));}
    pool.RetireBatch(batch);
    keep.clear();
    for(unsigned i=0;i<512;++i) trimmed+=pool.TryTrimIdleSlab();
    stats=pool.TryGetProducerStatistics();
    assert(stats && stats->live==0 && stats->free==2048 && trimmed>0);
    std::printf("fully idle pool retains %zu slabs, reclaimed %zu slab bytes\n",stats->slabs,trimmed);
  }
  assert(Command::alive==0);
}
