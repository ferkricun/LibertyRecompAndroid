#pragma once
#include <stdint.h>

namespace gta4::audio {

// Keep vectors in guest memory lane order internally. Only the final scratch
// registers need the reversed lane order used by the generated PPC context.
// Ops supplies exact big-endian word loads/stores and separate mul/add.
template <typename Ops>
struct NativeRampedMixState { typename Ops::Vector vectors[14]; };

template <typename Ops>
inline NativeRampedMixState<Ops> AccumulateRamped256NativeOrder(
    uint8_t* destination, const uint8_t* source,
    const uint8_t* initial_gain, const uint8_t* gain_step) {
#if defined(__clang__)
#pragma clang fp contract(off)
#pragma clang fp reassociate(off)
#endif
  using V = typename Ops::Vector;
  V v0 = Ops::Load(gain_step);
  V v11 = Ops::Add(v0, v0);
  V v13 = Ops::Load(initial_gain);
  V v12 = Ops::Add(v13, v0);
  V v10 = Ops::Add(v11, v0);
  v0 = Ops::Add(v11, v11);
  v11 = Ops::Add(v13, v11);
  v10 = Ops::Add(v13, v10);
  V v1{}, v2{}, v3{}, v4{}, v5{}, v6{}, v7{}, v8{}, v9{};
  for (uint32_t offset = 0; offset < 1024; offset += 64) {
    if constexpr (requires { Ops::Load4(source); }) {
      // All eight loads preceded every store in the original schedule.
      // Group only this 64-byte iteration: a later group can observe stores
      // from this one if source and destination overlap. Normal stable audio
      // memory is required, as for the existing nonvolatile vector path.
      const auto src = Ops::Load4(source + offset);
      const auto dst = Ops::Load4(destination + offset);
      v2 = dst.val[0]; v1 = dst.val[1]; v3 = dst.val[2];
      v4 = src.val[1]; v5 = src.val[2];
      v8 = Ops::Add(Ops::Mul(src.val[0], v13), v2);
      v7 = Ops::Add(Ops::Mul(v4, v12), v1);
      v6 = Ops::Add(Ops::Mul(v5, v11), v3);
      v9 = Ops::Add(Ops::Mul(src.val[3], v10), dst.val[3]);
      v13 = Ops::Add(v13, v0);
      v12 = Ops::Add(v12, v0);
      v11 = Ops::Add(v11, v0);
      v10 = Ops::Add(v10, v0);
      // Disjoint destination lanes; keep the group boundary and write each
      // lane exactly once, with no fused multiply-add or reassociation.
      Ops::Store4(destination + offset, v8, v7, v6, v9);
    } else {
      v8 = v13;
      v9 = Ops::Load(destination + offset + 48);
      v4 = Ops::Load(source + offset + 48);
      v3 = Ops::Load(source + offset);
      v7 = v12;
      v6 = v11;
      v9 = Ops::Add(Ops::Mul(v4, v10), v9);
      v2 = Ops::Load(destination + offset);
      v8 = Ops::Add(Ops::Mul(v3, v8), v2);
      v5 = Ops::Load(source + offset + 32);
      v4 = Ops::Load(source + offset + 16);
      v13 = Ops::Add(v13, v0);
      v1 = Ops::Load(destination + offset + 16);
      v3 = Ops::Load(destination + offset + 32);
      v7 = Ops::Add(Ops::Mul(v4, v7), v1);
      v6 = Ops::Add(Ops::Mul(v5, v6), v3);
      v12 = Ops::Add(v12, v0);
      v11 = Ops::Add(v11, v0);
      v10 = Ops::Add(v10, v0);
      // Original store order, including partially overlapping source/dest.
      Ops::Store(destination + offset + 48, v9);
      Ops::Store(destination + offset, v8);
      Ops::Store(destination + offset + 16, v7);
      Ops::Store(destination + offset + 32, v6);
    }
  }
  return {{Ops::ReverseLanes(v0), Ops::ReverseLanes(v1),
           Ops::ReverseLanes(v2), Ops::ReverseLanes(v3),
           Ops::ReverseLanes(v4), Ops::ReverseLanes(v5),
           Ops::ReverseLanes(v6), Ops::ReverseLanes(v7),
           Ops::ReverseLanes(v8), Ops::ReverseLanes(v9),
           Ops::ReverseLanes(v10), Ops::ReverseLanes(v11),
           Ops::ReverseLanes(v12), Ops::ReverseLanes(v13)}};
}

}  // namespace gta4::audio
