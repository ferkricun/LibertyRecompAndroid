#include "native_owned_commands.h"
#include <array>
#include <random>
#include <unordered_set>
struct Command {
  std::array<std::shared_ptr<int>, 43> refs{};
  std::array<uint64_t, 260> data{};
  std::vector<uint8_t> bytes;
  int value = 0;
  Command() {}
  explicit Command(int v) : value(v) {}
  void RecycleInPlace() {
    auto kept = rex::graphics::gta4_native::KeepSmallCommandBuffer(bytes, 1024);
    std::destroy_at(this);
    std::construct_at(this);
    bytes = std::move(kept);
  }
};
using Pool=rex::graphics::gta4_native::NativeCommandPool<Command>;
int main(){
  Pool pool, other;
  std::mt19937 rng(9321);
  std::vector<Pool::Owner> batch;
  std::vector<Command*> expected;
  for(int round=0;round<80;++round){
    pool.SetRecycling(round%2);
    for(int i=0;i<4096;++i){
      auto o=pool.Make(); assert(o->value==0 && o->bytes.empty()); o->value=17; o->bytes.resize(i%2?2048:128); o->refs[0]=std::make_shared<int>(3); batch.push_back(std::move(o));
    }
    std::shuffle(batch.begin(),batch.end(),rng);
    expected.clear(); for(auto& o:batch) expected.push_back(o.get());
    batch.insert(batch.begin()+12, other.Make()); batch.insert(batch.begin()+13,Pool::Owner{});
    std::thread t([&]{pool.RetireBatch(batch);});t.join(); assert(batch.empty() && pool.GetStatistics().live==0);
    for(auto* address:expected){auto o=pool.Make();assert(o.get()==address && o->value==0);batch.push_back(std::move(o));}
    pool.RetireBatch(batch);
  }
  std::deque<Pool::Owner> q; for(int i=0;i<64;++i)q.push_back(pool.Make(i));pool.RetireBatch(q);assert(q.empty());
  std::vector<Pool::Owner> a,b;
  for(int i=0;i<8192;++i)a.push_back(pool.Make());
  std::thread t([&]{pool.RetireBatch(a);});
  for(int i=0;i<8192;++i)b.push_back(pool.Make());t.join();
  std::unordered_set<Command*> unique; for(auto& o:b)assert(unique.insert(o.get()).second);pool.RetireBatch(b);
  // Cached free slots can be counted as live until the local list drains.
  assert(pool.GetStatistics().slabs>=128);
}
