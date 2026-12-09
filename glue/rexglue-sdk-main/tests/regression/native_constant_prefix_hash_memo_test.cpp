#include "native_constant_prefix_hash_memo.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
using namespace rex::graphics::gta4_native;
static uint64_t Hash(const uint8_t* p, size_t n) {
  uint64_t h=14695981039346656037ull;
  for(size_t i=0;i<n;++i) h=(h^p[i])*1099511628211ull;
  return h;
}
int main() {
  std::mt19937 rng(532);
  unsigned inherited=0, recomputed=0;
  for(size_t bank_size:{size_t(4096),size_t(3584)}){
    std::array<uint8_t,4096> bank{};
    NativeConstantPrefixHashMemo memo;
    for(unsigned i=0;i<100000;++i){
      uint32_t n=256*(1+rng()%(bank_size/256));
      auto previous=memo;
      auto old_bank=bank;
      size_t first=bank_size;
      for(unsigned k=0;k<1+rng()%4;++k){
        size_t offset=rng()%bank_size;
        const uint8_t value=uint8_t(rng());
        if(bank[offset]!=value){bank[offset]=value;first=std::min(first,offset);}
      }
      if(first!=bank_size){
        memo={};
        memo.InheritUnchangedPrefix(previous,first);
        if(memo.bytes){++inherited;assert(memo.hash==Hash(bank.data(),memo.bytes));}
        if(previous.bytes) assert(previous.hash==Hash(old_bank.data(),previous.bytes));
      }
      unsigned calls=0;
      auto h=memo.Get(n,[&]{++calls;return Hash(bank.data(),n);});
      assert(h==Hash(bank.data(),n));
      recomputed+=calls;
      auto again=memo.Get(n,[&]{assert(false);return uint64_t(0);});
      assert(again==h);
    }
  }
  NativeConstantPrefixHashMemo zero;
  assert(zero.Get(256,[]{return uint64_t(0);})==0);
  assert(zero.Get(256,[]{assert(false);return uint64_t(1);})==0);
  NativeConstantPrefixHashMemo inherited_zero;
  inherited_zero.InheritUnchangedPrefix(zero,256);
  assert(inherited_zero.bytes==256&&inherited_zero.hash==0);
  NativeConstantPrefixHashMemo changed;
  changed.InheritUnchangedPrefix(zero,255);
  assert(!changed.bytes);
  std::printf("200000 version updates passed; %u inherited hashes; %u recomputations\n",inherited,recomputed);
}
