#include "native_draw_descriptor_inputs.h"
#include <array>
#include <cassert>
#include <cstdint>
#include <random>

using namespace rex::graphics::gta4_native;
constexpr size_t kStages = 26;
struct Key {
  uint64_t layout_epoch = 0;
  std::array<uint64_t, kStages> image_lifetimes{}, images_2d{}, images_2d_array{},
      images_3d{}, images_cube{}, samplers{};
  bool operator==(const Key&) const = default;
};
struct Info { uint64_t sampler, view; uint32_t layout; };
int main() {
  std::mt19937_64 rng(0xade3);
  for (unsigned trial = 0; trial < 100000; ++trial) {
    const uint32_t required = trial % 4 == 0 ? 0 : trial % 4 == 1 ? ~0u : uint32_t(rng());
    Key direct{}, reference{};
    std::array<std::array<Info, kStages>, 5> old{};
    std::array<uint64_t, kStages> lifetimes{};
    for (size_t stage = 0; stage < kStages; ++stage) {
      const uint64_t v2d = rng(), va = rng(), v3d = rng(), vc = rng(), null_sampler = rng();
      old[0][stage] = {0, v2d, 5}; old[1][stage] = {0, va, 5};
      old[2][stage] = {0, v3d, 5}; old[3][stage] = {0, vc, 5};
      old[4][stage] = {null_sampler, 0, 0};
      SetNativeNullDrawDescriptorStage(direct, stage, v2d, va, v3d, vc, null_sampler);
      if (!(required & (1u << stage)) || trial % 7 == 0) continue;
      const uint64_t view = rng(), lifetime = rng(), sampler = rng();
      const unsigned dimension = rng() % 4;
      old[dimension][stage].view = view;
      lifetimes[stage] = lifetime;
      direct.image_lifetimes[stage] = lifetime;
      switch (dimension) {
        case 0: direct.images_2d[stage] = view; break;
        case 1: direct.images_2d_array[stage] = view; break;
        case 2: direct.images_3d[stage] = view; break;
        case 3: direct.images_cube[stage] = view; break;
      }
      if (trial % 3 != 0) {
        old[4][stage].sampler = sampler; direct.samplers[stage] = sampler;
      }
    }
    reference.image_lifetimes = lifetimes;
    for (size_t stage = 0; stage < kStages; ++stage) {
      reference.images_2d[stage] = old[0][stage].view;
      reference.images_2d_array[stage] = old[1][stage].view;
      reference.images_3d[stage] = old[2][stage].view;
      reference.images_cube[stage] = old[3][stage].view;
      reference.samplers[stage] = old[4][stage].sampler;
    }
    direct.layout_epoch = reference.layout_epoch = rng();
    assert(direct == reference);
  }
}
