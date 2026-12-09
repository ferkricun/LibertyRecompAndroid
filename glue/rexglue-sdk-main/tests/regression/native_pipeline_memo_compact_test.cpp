#include "native_pipeline_lookup_memo_compact.h"
#define rex original_rex
#include "native_pipeline_lookup_memo_inline.h"
#undef rex
#include <cassert>
#include <random>
#include <cstdio>
#include <limits>
#include <array>
#include <chrono>
#include <vector>
#include <algorithm>
struct Fixed {
  std::array<uint32_t,64> words{};
  float alpha=0;
  bool operator==(const Fixed&) const = default;
};
using New = rex::graphics::gta4_native::NativePipelineLookupMemo<Fixed,4,uint64_t>;
using Old = original_rex::graphics::gta4_native::NativePipelineLookupMemo<Fixed,4,uint64_t>;
void diff(){
  std::mt19937 rng(0x7644); std::array<int,4> owners{}; New now; Old old;
  for(unsigned i=0;i<1000000;++i){
    const void* owner = rng()%8 ? &owners[rng()%owners.size()] : nullptr;
    Fixed fixed; fixed.words[0]=rng()%4; fixed.words[63]=rng()%4;
    fixed.alpha=rng()%16?float(rng()%4):std::numeric_limits<float>::quiet_NaN();
    New::Context n; Old::Context o; n.lifetime=o.lifetime=rng()%4; n.width=o.width=rng()%3;
    n.color_formats[3]=o.color_formats[3]=rng()%3; const uint64_t sig=rng()%6, handle=rng()%9;
    switch(rng()%8){
      case 0:case 1:case 2: now.Store(owner,fixed,n,handle,sig);old.Store(owner,fixed,o,handle,sig);break;
      case 3:assert(now.Find(owner,fixed,n)==old.Find(owner,fixed,o));break;
      case 4:assert(now.FindSigned(owner,sig,n)==old.FindSigned(owner,sig,o));break;
      case 5:{auto a=now;auto b=old;assert(a.Find(owner,fixed,n)==b.Find(owner,fixed,o));assert(a.FindSigned(owner,sig,n)==b.FindSigned(owner,sig,o));New aa;Old bb;aa=a;bb=b;assert(aa.FindSigned(owner,sig,n)==bb.FindSigned(owner,sig,o));break;}
      case 6:if(i%101==0){now=New{};old=Old{};}break;
      default:break;
    }
    assert(now.Find(owner,fixed,n)==old.Find(owner,fixed,o));assert(now.FindSigned(owner,sig,n)==old.FindSigned(owner,sig,o));
  }
}
template<class Memo> std::pair<double,uint64_t> bench(unsigned keys){
  auto start=std::chrono::steady_clock::now(); uint64_t checksum=0;
  for(int trial=0;trial<16;++trial){std::vector<Memo> memos(8192);typename Memo::Context c;c.lifetime=1;
  Fixed f; for(unsigned j=0;j<memos.size();++j){for(unsigned k=0;k<keys;++k){f.words[0]=k;c.width=k; memos[j].Store(&memos[j],f,c,j+k+1,k+1);}}
  for(unsigned j=0;j<memos.size();++j)for(unsigned k=0;k<keys;++k){c.width=k;checksum+=memos[j].FindSigned(&memos[j],k+1,c);}}
  return {std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count(),checksum};
}
int main(int argc,char**){diff();std::printf("1,000,000 operations passed. sizeof old/new %zu/%zu\n",sizeof(Old),sizeof(New));if(argc>1)for(unsigned keys:{1u,2u,4u}){std::vector<double>a,b;for(int i=0;i<5;++i){auto [x,ax]=bench<Old>(keys);auto [y,by]=bench<New>(keys);assert(ax==by);a.push_back(x);b.push_back(y);}std::sort(a.begin(),a.end());std::sort(b.begin(),b.end());std::printf("%u keys: %.3f / %.3f ms\n",keys,a[2],b[2]);}}
