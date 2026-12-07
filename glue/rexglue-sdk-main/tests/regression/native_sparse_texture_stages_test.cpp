#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>
#include <chrono>
#include <algorithm>
struct Result {std::array<uint32_t,32> stages{}; unsigned n=0; bool operator==(const Result&) const = default;};
Result old(uint32_t mask, unsigned count) {Result r; for(unsigned stage=0;stage<count;++stage) if(mask&(uint32_t{1}<<stage))r.stages[r.n++]=stage;return r;}
Result next(uint32_t mask,unsigned count){Result r;for(uint32_t remaining=mask & ((uint32_t{1}<<count)-1);remaining;remaining&=remaining-1){const uint32_t stage=uint32_t(std::countr_zero(remaining));r.stages[r.n++]=stage;}return r;}
int main(){uint64_t n=0;for(unsigned c=1;c<=31;++c)for(unsigned m=0;m<65536;++m){assert(old(m,c)==next(m,c));++n;}std::mt19937 rng(0xAE01);for(unsigned i=0;i<1000000;++i){unsigned c=1+rng()%31;uint32_t m=rng();assert(old(m,c)==next(m,c));++n;}printf("%llu comparisons passed\n",(unsigned long long)n);}
