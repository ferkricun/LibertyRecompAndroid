#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>

constexpr unsigned kStreams=16;
constexpr uint32_t kInvalid=UINT32_MAX-1;
struct Input {uint32_t mask; bool direct; std::array<uint32_t,kStreams> strides;};
bool old_get(uint32_t mask,std::array<bool,kStreams>& out){out.fill(false);if(mask==kInvalid)return false;while(mask){out[std::countr_zero(mask)]=true;mask&=mask-1;}return true;}
bool new_get(uint32_t mask,uint32_t& out){if(mask==kInvalid)return false;out=mask;return true;}
uint64_t old_plan(const Input& in){std::array<bool,kStreams> required{};if(!in.direct&&!old_get(in.mask,required))return UINT64_MAX;uint64_t sum=0;for(unsigned s=0;s<kStreams;++s){if(in.direct||!required[s])continue;sum=sum*37+in.strides[s];}return sum;}
uint64_t new_plan(const Input& in){uint32_t required=0;if(!in.direct&&!new_get(in.mask,required))return UINT64_MAX;uint64_t sum=0;for(;required;required&=required-1){const unsigned s=std::countr_zero(required);sum=sum*37+in.strides[s];}return sum;}
int main(){
  Input in{};std::mt19937 rng(918);for(auto& s:in.strides)s=rng();
  for(unsigned mask=0;mask<65536;++mask){in.mask=mask;for(bool direct:{false,true}){in.direct=direct;assert(old_plan(in)==new_plan(in));}}
  in.mask=kInvalid;for(bool direct:{false,true}){in.direct=direct;assert(old_plan(in)==new_plan(in));}
  puts("131074 cases matched");
}
