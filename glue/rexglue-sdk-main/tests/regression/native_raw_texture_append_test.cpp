#include "native_raw_texture_append.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <string_view>
#include <xxhash.h>
using rex::graphics::gta4_native::AppendNativeRawTextureSpan;
static void Previous(std::vector<uint8_t>& payload, size_t offset,
                     const uint8_t* source, size_t bytes) {
  payload.resize(offset + bytes);
  if (bytes) std::memcpy(payload.data() + offset, source, bytes);
}
static size_t Align(size_t n) { return (n + 15) & ~size_t(15); }
int main(int argc, char** argv) {
  std::mt19937 rng(0x4a7a);
  std::vector<uint8_t> source(262144);
  for (auto& b : source) b = uint8_t(rng());
  size_t comparisons = 0;
  for (unsigned run = 0; run < 12000; ++run) {
    std::vector<uint8_t> old, next;
    if (run % 3 == 0) { old.reserve(8192); next.reserve(8192); }
    for (unsigned j = 0; j < 1 + run % 12; ++j) {
      const size_t size = (run % 4 == 0) ? ((rng() % 2048) & ~size_t(15)) : rng() % 2048;
      const size_t start = rng() % (source.size() - size);
      const size_t offset = Align(old.size());
      Previous(old, offset, source.data() + start, size);
      AppendNativeRawTextureSpan(next, offset, source.data() + start, size);
      assert(old == next);
      ++comparisons;
    }
    // Include reused capacity with bytes that must not survive in padding.
    old.clear(); next.clear();
    Previous(old, 0, source.data(), 3);
    AppendNativeRawTextureSpan(next, 0, source.data(), 3);
    Previous(old, 16, source.data()+3, 100);
    AppendNativeRawTextureSpan(next, 16, source.data()+3, 100);
    assert(old == next);
    assert(std::all_of(next.begin()+3, next.begin()+16, [](uint8_t b){return b==0;}));
    ++comparisons;
  }
  std::cout << comparisons << " exact payload comparisons passed\n";
  if (argc < 2 || std::string_view(argv[1]) != "bench") return 0;
  for (const size_t bytes : {4096u, 65536u, 262144u}) {
    for (bool reuse : {false, true}) {
      std::vector<double> before, after;
      uint64_t expected = 0;
      for (unsigned trial=0; trial<7; ++trial) for(unsigned j=0;j<2;++j) {
        const bool optimized=(trial+j)%2;
        const auto start=std::chrono::steady_clock::now();
        uint64_t checksum=0;
        std::vector<uint8_t> recycled;
        if (reuse) recycled.reserve(bytes*4);
        for (unsigned repeat=0; repeat<1024; ++repeat) {
          std::vector<uint8_t> fresh;
          auto& v=reuse?recycled:fresh;
          v.clear();
          for(unsigned mip=0;mip<4;++mip) {
            const size_t size=bytes >> (2*mip);
            const size_t offset=Align(v.size());
            if(optimized) AppendNativeRawTextureSpan(v,offset,source.data(),size);
            else Previous(v,offset,source.data(),size);
          }
          checksum += XXH3_64bits(v.data(),v.size());
        }
        if (!trial&&!j) expected=checksum;
        assert(checksum==expected);
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        (optimized?after:before).push_back(ms);
      }
      std::sort(before.begin(),before.end()); std::sort(after.begin(),after.end());
      std::cout<<bytes<<" "<<(reuse?"reused":"fresh")<<" "<<before[3]<<" -> "<<after[3]<<" ms\n";
    }
  }
}
