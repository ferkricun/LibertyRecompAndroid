#include "native_retire_enqueue.h"
#include <atomic>
#include <cassert>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>
using rex::graphics::gta4_native::EnqueueRetiredCommands;
using Batch = std::vector<std::unique_ptr<uint64_t>>;
struct Commands {
  Batch values;
  bool empty() const { return values.empty(); }
  size_t size() const { return values.size(); }
  void SwapOwners(Batch& replacement) noexcept {
    assert(replacement.empty()); values.swap(replacement);
  }
};
struct CountingMutex {
  std::mutex mutex;
  unsigned locks=0;
  void lock() { mutex.lock(); ++locks; }
  void unlock() { mutex.unlock(); }
};
int main() {
  {
    CountingMutex mutex; Batch spare; std::deque<Batch> pending; Commands commands;
    assert(!EnqueueRetiredCommands(commands,spare,pending,mutex));
    assert(mutex.locks==0);
    spare.reserve(8);
    commands.values.push_back(std::make_unique<uint64_t>(1));
    const auto* original=commands.values[0].get();
    assert(EnqueueRetiredCommands(commands,spare,pending,mutex));
    assert(mutex.locks==1 && commands.empty() && commands.values.capacity()>=8);
    assert(pending.front()[0].get()==original);
    for(unsigned i=0;i<16;++i) commands.values.push_back(std::make_unique<uint64_t>(2+i));
    assert(!EnqueueRetiredCommands(commands,spare,pending,mutex));
    assert(mutex.locks==3 && commands.empty() && commands.values.capacity()>=16);
    assert(pending.size()==2 && pending.back().size()==16);
  }
  constexpr unsigned batches=100000;
  constexpr unsigned max_batch=31;
  std::mutex mutex; std::condition_variable cv; Batch spare; std::deque<Batch> pending;
  bool stopping=false; uint64_t expected=0, total=0;
  std::thread consumer([&] {
    std::unique_lock lock(mutex);
    for (;;) {
      cv.wait(lock,[&]{return stopping || !pending.empty();});
      if(pending.empty()) break;
      Batch batch=std::move(pending.front()); pending.pop_front();
      lock.unlock();
      for(auto& p:batch) assert(p && *p==expected++);
      batch.clear();
      lock.lock();
      if(batch.capacity()>spare.capacity()) spare.swap(batch);
    }
  });
  Commands commands;
  for(unsigned i=0;i<batches;++i) {
    unsigned n=1+i%max_batch;
    for(unsigned j=0;j<n;++j) commands.values.push_back(std::make_unique<uint64_t>(total++));
    if(EnqueueRetiredCommands(commands,spare,pending,mutex)) cv.notify_one();
    assert(commands.empty() && commands.values.capacity()>=n);
    if(i%11==0) std::this_thread::yield();
  }
  { std::lock_guard lock(mutex); stopping=true; }
  cv.notify_one(); consumer.join();
  assert(expected==total && pending.empty());
  std::printf("%u FIFO batches, %llu intact owners; one lock with spare, two with reserve\n",batches,static_cast<unsigned long long>(total));
}
