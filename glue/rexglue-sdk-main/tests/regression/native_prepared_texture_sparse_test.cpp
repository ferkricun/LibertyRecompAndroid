#include "native_prepared_bindings.h"
#include <array>
#include <cassert>
#include <cstdio>
#include <random>
#include <memory>
struct Pipeline { std::array<uint64_t,16> textures{}; };
struct Command {
  bool bindings_prepared=true;
  uint32_t failed_texture_mask=0,used_texture_mask=0;
  const Pipeline* pipeline_state=nullptr;
  std::array<const int*,16> textures{};
  std::array<std::array<uint32_t,6>,16> texture_fetches{};
};
static bool reference(const Command& a,const Command& b){
  if(!a.bindings_prepared||a.failed_texture_mask||!a.pipeline_state||!b.pipeline_state||a.used_texture_mask!=b.used_texture_mask)return false;
  for(size_t i=0;i<a.textures.size();++i)if((b.used_texture_mask&(uint32_t{1}<<i))&&(a.pipeline_state->textures[i]!=b.pipeline_state->textures[i]||a.textures[i]!=b.textures[i]||a.texture_fetches[i]!=b.texture_fetches[i]))return false;
  return true;
}
int main(){
  std::mt19937 rng(5342);int objects[16]{};
  for(unsigned i=0;i<500000;++i){
    Pipeline a{},b{}; Command x{},y{};
    x.pipeline_state=&a; y.pipeline_state=&b;
    x.used_texture_mask=y.used_texture_mask=rng();
    for(size_t j=0;j<16;++j){a.textures[j]=b.textures[j]=rng();x.textures[j]=y.textures[j]=&objects[rng()%16];for(size_t k=0;k<6;++k)x.texture_fetches[j][k]=y.texture_fetches[j][k]=rng();}
    const auto stage=rng()%16;switch(i%10){case 0:++b.textures[stage];break;case 1:y.textures[stage]=nullptr;break;case 2:++y.texture_fetches[stage][rng()%6];break;case 3:x.bindings_prepared=false;break;case 4:x.failed_texture_mask=1;break;case 5:x.pipeline_state=nullptr;break;case 6:y.pipeline_state=nullptr;break;case 7:y.used_texture_mask^=1u<<stage;break;case 8:x.used_texture_mask=y.used_texture_mask=0xffff0000u;break;default:break;}
    assert(reference(x,y)==rex::graphics::gta4_native::NativePreparedTextureInputsEqual(x,y));
  }
  std::puts("PASS 500000 exact comparisons, including inactive stages and invalid states");
}
