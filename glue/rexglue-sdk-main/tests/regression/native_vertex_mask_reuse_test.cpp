#include <array>
#include <bit>
#include <cassert>
#include <cstdint>
#include <cstdio>
int main(){
 for(uint32_t required_streams=0;required_streams<65536;++required_streams){
  std::array<uint32_t,16> expected{}; unsigned count=0;
  for(uint32_t stream=0;stream<16;++stream) if(required_streams & (1u<<stream)) expected[count++]=stream;
  for(int pass=0;pass<3;++pass){unsigned i=0;
   for(uint32_t remaining=required_streams;remaining;remaining &= remaining-1){const uint32_t stream=std::countr_zero(remaining);assert(i<count && expected[i++]==stream);}
   assert(i==count);
  }
 }
 puts("196608 traversals passed (65536 masks, 3 passes each)");
}
