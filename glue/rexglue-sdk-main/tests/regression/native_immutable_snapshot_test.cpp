#include "native_immutable_snapshot.h"
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <thread>
#include <unordered_map>
#include <vector>
#include <algorithm>
using namespace rex::graphics::gta4_native;
using Data = std::array<uint64_t, 66>;
using Snapshot = NativeImmutableSnapshot<Data>;
using Map = std::unordered_map<uint32_t, Snapshot>;
static uint64_t Hash(const Data& d) {
  uint64_t h = 14695981039346656037ull;
  for (auto x : d) h = (h ^ x) * 1099511628211ull;
  return h;
}
static void Check() {
  Map live, recording;
  std::unordered_map<uint32_t, Data> reference, reference_recording;
  std::vector<Snapshot> retained;
  std::vector<Data> expected;
  std::mt19937_64 rng(4191);
  for (unsigned i = 0; i < 300000; ++i) {
    const uint32_t device = rng() % 8;
    switch (rng() % 8) {
      case 0: case 1: {
        Data d; for (auto& x : d) x = rng();
        live[device] = Snapshot::Capture(d, Hash(d)); reference[device] = d;
        d.fill(0); break;
      }
      case 2: live.erase(device); reference.erase(device); break;
      case 3: recording = live; reference_recording = reference; break;
      case 4: if (i % 127 == 0) { live.clear(); reference.clear(); } break;
      default: {
        const bool recorded = rng() & 1;
        const auto& map = recorded ? recording : live;
        const auto& ref = recorded ? reference_recording : reference;
        const auto it = map.find(device); const auto ri = ref.find(device);
        assert((it == map.end()) == (ri == ref.end()));
        if (it == map.end()) break;
        assert(*it->second.data == ri->second && it->second.hash == Hash(ri->second));
        retained.push_back(it->second); expected.push_back(ri->second);
      }
    }
  }
  live.clear(); recording.clear();
  std::thread reader([&] {
    for (size_t i = 0; i < retained.size(); ++i) {
      assert(*retained[i].data == expected[i]); assert(retained[i].hash == Hash(expected[i]));
    }
  });
  reader.join();
  auto first = Snapshot::Capture(Data{}, 0); auto second = first;
  assert(first.data == second.data);
  puts("300000 map operations, retained revisions and cross-thread reads passed");
}
static volatile uint64_t sink;
template<bool Shared> static double Bench(unsigned draws) {
  std::vector<std::shared_ptr<const Data>> commands; commands.reserve(draws);
  const auto begin = std::chrono::steady_clock::now(); uint64_t sum=0;
  for (unsigned i=0; i<100000; ++i) {
    Data d{}; d[0]=i;
    if constexpr (Shared) {
      auto current=Snapshot::Capture(d, i);
      for(unsigned j=0;j<draws;++j) commands.push_back(current.data);
    } else {
      for(unsigned j=0;j<draws;++j) commands.push_back(std::make_shared<const Data>(d));
    }
    for (const auto& p:commands) sum+=(*p)[0];
    commands.clear();
  }
  sink=sum;
  return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
}
int main(int argc,char**) {
  Check(); if(argc<2)return 0;
  for(unsigned draws:{1u,2u,4u,16u}) {
    std::array<double,7>a{},b{};
    for(unsigned i=0;i<7;++i) {
      if(i&1){b[i]=Bench<true>(draws);auto s=sink;a[i]=Bench<false>(draws);assert(s==sink);}
      else{a[i]=Bench<false>(draws);auto s=sink;b[i]=Bench<true>(draws);assert(s==sink);}
    }
    std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());
    printf("%u draws: %.3f -> %.3f ms\n",draws,a[3],b[3]);
  }
}
