#pragma once

#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Prepare the final descriptor key directly. The shader-read image layout
// and descriptor type are supplied later, when Vulkan writes are built;
// intermediate VkDescriptorImageInfo arrays are not needed for key assembly.
template <typename Key, typename View, typename Sampler>
inline void SetNativeNullDrawDescriptorStage(Key& key, size_t stage, View view2d,
                                              View view_array, View view3d,
                                              View view_cube, Sampler sampler) {
  key.images_2d[stage] = view2d;
  key.images_2d_array[stage] = view_array;
  key.images_3d[stage] = view3d;
  key.images_cube[stage] = view_cube;
  key.samplers[stage] = sampler;
  key.image_lifetimes[stage] = 0;
}

// Null descriptors are stable within one preparation invocation. Paged
// indexed draws already reset all per-stage indices and masks; only their
// required stages need image/sampler realization. Other backends keep the
// full stage walk and its null-slot validation.
template <size_t StageCount, typename Key, typename View, typename Sampler>
Key MakeNativeNullDrawDescriptorKey(View view2d, View view_array, View view3d,
                                    View view_cube, Sampler sampler) {
  Key key{};
  for (size_t stage = 0; stage < StageCount; ++stage)
    SetNativeNullDrawDescriptorStage(key, stage, view2d, view_array, view3d, view_cube, sampler);
  return key;
}

template <size_t StageCount>
constexpr uint32_t NativeDrawDescriptorStageMask(uint32_t used, bool paged) {
  static_assert(StageCount > 0 && StageCount <= 32);
  constexpr uint32_t all = UINT32_MAX >> (32 - StageCount);
  return paged ? used & all : all;
}

}  // namespace rex::graphics::gta4_native
