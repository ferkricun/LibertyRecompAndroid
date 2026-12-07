#include "native_index_conversion.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <iostream>
#include <random>
#include <vector>
using rex::graphics::gta4_native::CopyNativeIndicesWithoutTrace;
constexpr uint32_t Mask = 0xffffff;
static std::atomic<bool> trace_enabled{false};
static std::atomic<uint64_t> diagnostics{0};
[[gnu::noinline]] static void TraceMasked() {
  if (trace_enabled.load(std::memory_order_relaxed)) diagnostics.fetch_add(1, std::memory_order_relaxed);
}
[[gnu::noinline]] static void Previous(uint8_t* dst, const uint8_t* src, size_t size, bool index32) {
  const size_t step = index32 ? 4 : 2;
  size_t off = 0;
  while (size - off >= step) {
    if (index32) {
      uint32_t value;
      std::memcpy(&value, src + off, 4);
      value = __builtin_bswap32(value);
      if (value != (value & Mask)) TraceMasked();
      value &= Mask;
      std::memcpy(dst + off, &value, 4);
    } else {
      uint16_t value;
      std::memcpy(&value, src + off, 2);
      value = __builtin_bswap16(value);
      std::memcpy(dst + off, &value, 2);
    }
    off += step;
  }
  if (off != size) std::memcpy(dst + off, src + off, size - off);
}
[[gnu::noinline]] static void Next(uint8_t* dst, const uint8_t* src, size_t size, bool index32) {
  CopyNativeIndicesWithoutTrace<Mask>(dst, src, size, index32);
}
int main(int argc, char**) {
  std::mt19937 rng(123456);
  std::vector<uint8_t> source(65568), a(source.size()), b(source.size());
  for (auto& x : source) x = uint8_t(rng());
  for (unsigned i = 0; i < 100000; ++i) {
    const size_t len = i % 3 ? rng() % 1024 : i % 257;
    const size_t src = rng() % 32, dst = rng() % 32;
    std::fill(a.begin(), a.begin()+1100, 0xa5);
    std::fill(b.begin(), b.begin()+1100, 0xa5);
    for (bool wide : {false, true}) {
      Previous(a.data()+dst, source.data()+src, len, wide);
      Next(b.data()+dst, source.data()+src, len, wide);
      assert(std::equal(a.begin(), a.begin()+1100, b.begin()));
    }
  }
  std::cout << "200000 exact comparisons passed\n";
  if (argc < 2) return 0;
  for (bool dirty : {false, true}) for (bool wide : {false, true}) {
    for (size_t i=0;i<source.size();++i) source[i] = !dirty && i%4==0 ? 0 : uint8_t(rng());
    constexpr size_t n=65536;
    std::vector<double> old, next;
    uint64_t expected=0;
    for(unsigned trial=0;trial<7;++trial) for(unsigned j=0;j<2;++j) {
      const bool opt=(trial+j)%2;
      const auto start=std::chrono::steady_clock::now();
      uint64_t sum=0;
      for(unsigned rep=0;rep<4096;++rep) {
        if(opt) Next(b.data(),source.data(),n,wide); else Previous(b.data(),source.data(),n,wide);
        sum+=b[(rep*17)%n];
      }
      if(!trial&&!j) expected=sum;
      assert(sum==expected);
      const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
      (opt?next:old).push_back(ms);
    }
    std::sort(old.begin(),old.end()); std::sort(next.begin(),next.end());
    std::cout<<"dirty="<<dirty<<" wide="<<wide<<": "<<old[3]<<" -> "<<next[3]<<" ms\n";
  }
}
