#include "native_draw_descriptor_inputs.h"
#include <array>
#include <bit>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace rex::graphics::gta4_native;
template<size_t N> struct Key {
  std::array<uint64_t,N> images_2d{},images_2d_array{},images_3d{},images_cube{},samplers{},image_lifetimes{};
  uint64_t layout_epoch=0;
  bool operator==(const Key&)const=default;
};
template<size_t N> void Realize(Key<N>& k,unsigned i,uint64_t value){
  switch(value%5){case 0:k.images_2d[i]=value;break;case 1:k.images_2d_array[i]=value;break;case 2:k.images_3d[i]=value;break;case 3:k.images_cube[i]=value;break;default:break;}
  if(value%5!=4){k.samplers[i]=value*2;k.image_lifetimes[i]=value*3;}
}
template<size_t N> void Test(){
  std::mt19937_64 rng(8854+N);
  for(unsigned i=0;i<100000;++i){uint64_t a=rng(),b=rng(),c=rng(),d=rng(),s=rng();uint32_t mask=rng();std::array<uint64_t,N> values;for(auto& v:values)v=rng();
    Key<N> old{}; auto next=MakeNativeNullDrawDescriptorKey<N,Key<N>>(a,b,c,d,s);
    unsigned old_visits=0,new_visits=0;
    for(unsigned j=0;j<N;++j){SetNativeNullDrawDescriptorStage(old,j,a,b,c,d,s);if(mask&(uint32_t(1)<<j)){Realize(old,j,values[j]);++old_visits;}}
    for(uint32_t pending=NativeDrawDescriptorStageMask<N>(mask,true);pending;pending&=pending-1){unsigned j=std::countr_zero(pending);Realize(next,j,values[j]);++new_visits;}
    assert(old==next&&old_visits==new_visits);
    assert(std::popcount(NativeDrawDescriptorStageMask<N>(mask,false))==N);
  }
}
int main(){Test<1>();Test<16>();Test<32>();std::puts("300,000 descriptor-key comparisons passed");}
