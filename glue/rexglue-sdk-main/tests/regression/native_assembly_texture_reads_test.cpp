#include "native_assembly_texture_reads.h"
#include <array>
#include <cassert>
#include <memory>
#include <random>
#include <thread>
#include <vector>

using namespace rex::graphics::gta4_native;
struct Resource {
  uint64_t generation = 0;
  mutable uint32_t assembly_read_epoch = 0;
  std::shared_ptr<Resource> packed_depth_source;
};
struct Command {
  std::array<std::shared_ptr<Resource>, 26> textures{};
  std::shared_ptr<Resource> postfx_half_scene, depth_handoff_source;
};
static void Reference(const Command& command, std::vector<uint64_t>& aliases, uint32_t epoch) {
  for (const auto& texture : command.textures)
    if (texture && texture->packed_depth_source &&
        std::find(aliases.begin(), aliases.end(), texture->generation) == aliases.end())
      aliases.push_back(texture->generation);
  auto mark = [epoch](const Resource* r) {
    if (r) std::atomic_ref(r->assembly_read_epoch).store(epoch, std::memory_order_relaxed);
  };
  for (const auto& texture : command.textures) {
    if (!texture) continue;
    mark(texture.get()); mark(texture->packed_depth_source.get());
  }
  mark(command.postfx_half_scene.get()); mark(command.depth_handoff_source.get());
}
int main() {
  std::mt19937 rng(921);
  std::array<std::shared_ptr<Resource>, 64> a{}, b{};
  for (size_t i=1;i<a.size();++i) {
    a[i]=std::make_shared<Resource>(); b[i]=std::make_shared<Resource>();
    a[i]->generation=b[i]->generation=i;
    if(i%3==0) { const size_t j=rng()%i; a[i]->packed_depth_source=a[j]; b[i]->packed_depth_source=b[j]; }
  }
  std::vector<uint64_t> old_aliases, new_aliases;
  std::atomic<bool> stop=false;
  std::thread recorder([&]{
    std::array<uint32_t,64> previous{};
    while(!stop.load(std::memory_order_acquire)) for(size_t i=1;i<b.size();++i) {
      auto epoch=std::atomic_ref(b[i]->assembly_read_epoch).load(std::memory_order_relaxed);
      assert(epoch>=previous[i]); previous[i]=epoch;
    }
  });
  for(uint32_t epoch=1;epoch<=1000;++epoch) {
    old_aliases.clear(); new_aliases.clear();
    for(unsigned draw=0;draw<100;++draw) {
      Command old_cmd,new_cmd;
      for(size_t j=0;j<old_cmd.textures.size();++j) {
        const size_t i=(rng()%3==0)?rng()%a.size():0;
        old_cmd.textures[j]=a[i];new_cmd.textures[j]=b[i];
      }
      size_t i=rng()%a.size();old_cmd.postfx_half_scene=a[i];new_cmd.postfx_half_scene=b[i];
      i=rng()%a.size();old_cmd.depth_handoff_source=a[i];new_cmd.depth_handoff_source=b[i];
      Reference(old_cmd,old_aliases,epoch);CollectAssemblyTextureReads(new_cmd,new_aliases,epoch);
      assert(old_aliases==new_aliases);
      for(size_t j=1;j<a.size();++j)assert(a[j]->assembly_read_epoch==std::atomic_ref(b[j]->assembly_read_epoch).load());
    }
  }
  stop.store(true,std::memory_order_release);recorder.join();
}
