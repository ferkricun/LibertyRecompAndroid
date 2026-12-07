#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Only the assembly worker writes these stamps. The recorder observes them
// atomically, and a stamp from a newer frame is deliberately conservative.
// Avoid requesting write ownership of the resource's cache line again when
// a previous draw in this assembly already published the same epoch.
template <typename Resource>
inline void MarkAssemblyTextureRead(const Resource* resource, uint32_t epoch) {
  if (!resource) return;
  std::atomic_ref stamp(resource->assembly_read_epoch);
  if (stamp.load(std::memory_order_relaxed) != epoch)
    stamp.store(epoch, std::memory_order_relaxed);
}

// Combine the alias census and read stamps in a single traversal. The
// first-seen ordering of alias generations and the implicit reads are kept.
// No changes to the separate texture protection set or resource ownership.
template <typename Command, typename Generations>
inline void CollectAssemblyTextureReads(const Command& command, Generations& aliases,
                                        uint32_t epoch) {
  for (const auto& texture : command.textures) {
    if (!texture) continue;
    const auto* packed = texture->packed_depth_source.get();
    if (packed && std::find(aliases.begin(), aliases.end(), texture->generation) == aliases.end())
      aliases.push_back(texture->generation);
    MarkAssemblyTextureRead(texture.get(), epoch);
    MarkAssemblyTextureRead(packed, epoch);
  }
  MarkAssemblyTextureRead(command.postfx_half_scene.get(), epoch);
  MarkAssemblyTextureRead(command.depth_handoff_source.get(), epoch);
}

}  // namespace rex::graphics::gta4_native
