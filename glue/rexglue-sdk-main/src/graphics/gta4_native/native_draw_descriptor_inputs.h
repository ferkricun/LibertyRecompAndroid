#pragma once

#include <cstddef>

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

}  // namespace rex::graphics::gta4_native
