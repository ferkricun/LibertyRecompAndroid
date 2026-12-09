#include "native_profile_shader_category.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include <string>
#include <vector>
using namespace rex::graphics::gta4_native::performance;
int main() {
  constexpr std::array<std::string_view, 18> names{
      "", "/shadowzdir/", "/shadowz/", "/shadowzspot/", "/rage_postfx",
      "/gta_postfx", "/sky", "/clouds", "/gta_im/", "/gta_particle",
      "/particle", "/gta_default/", "/gta_normal", "/gta_spec/",
      "/gta_vehicle", "/gta_ped/", "/gta_emissive", "/not_matched/"};
  struct Shader { std::string name; GpuRange vertex, pixel; };
  std::vector<Shader> shaders;
  for(auto a:names) for(auto b:names) {
    std::string s="shader/rage_shaders";
    s+=a;s+=b;s+="/shader.bin";
    shaders.push_back({s,ProfileShaderCategory(s,{}),ProfileShaderCategory({},s)});
  }
  shaders.push_back({{},GpuRange::kUnattributed,GpuRange::kUnattributed});
  size_t count=0;
  for(const auto& vs:shaders) for(const auto& ps:shaders) {
    assert(ProfileShaderCategory(vs.name,ps.name)==CombineProfileShaderCategories(vs.vertex,ps.pixel));
    ++count;
  }
  std::mt19937 rng(17);
  std::vector<std::pair<unsigned,unsigned>> inputs;
  for(unsigned i=0;i<1000000;++i)inputs.emplace_back(rng()%shaders.size(),rng()%shaders.size());
  for(const auto& [v,p]:inputs)assert(ProfileShaderCategory(shaders[v].name,shaders[p].name)==CombineProfileShaderCategories(shaders[v].vertex,shaders[p].pixel));
  printf("%zu exhaustive and %zu randomized pairs passed\n",count,inputs.size());
  uint64_t reference=0;
  for(int trial=0;trial<5;++trial){
    auto run=[&](bool memo){uint64_t sum=0;const auto begin=std::chrono::steady_clock::now();
      for(const auto& [v,p]:inputs){const auto& vs=shaders[v];const auto& ps=shaders[p];
        sum+=unsigned(memo?CombineProfileShaderCategories(vs.vertex,ps.pixel):ProfileShaderCategory(vs.name,ps.name));}
      if(!reference)reference=sum;
      assert(sum==reference);
      return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();};
    double old,fast;if(trial%2){fast=run(true);old=run(false);}else{old=run(false);fast=run(true);}
    printf("string %.3f ms, preclassified %.3f ms\n",old,fast);
  }
}
