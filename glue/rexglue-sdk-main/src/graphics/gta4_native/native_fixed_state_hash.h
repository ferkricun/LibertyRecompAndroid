#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <xxhash.h>
namespace rex::graphics::gta4_native {
// Explicit field order is the existing capture/finalize/record hash contract.
#define REX_NATIVE_FIXED_HASH_PREFIX(X) \
  X(depth_enable) \
  X(depth_function) \
  X(depth_write_enable) \
  X(depth_clamp_enable) \
  X(clip_control) \
  X(user_clip_plane_enable_mask) \
  X(clip_plane_bits) \
  X(negative_one_to_one_clip_space) \
  X(cull_mode) \
  X(polygon_mode) \
  X(blend_enable) \
  X(blend_controls) \
  X(source_blend) \
  X(destination_blend) \
  X(blend_operation) \
  X(source_blend_alpha) \
  X(destination_blend_alpha) \
  X(blend_operation_alpha) \
  X(blend_constants) \
  X(alpha_test_enable) \
  X(alpha_function) \
  X(alpha_reference) \
  X(alpha_to_mask_enable) \
  X(alpha_to_mask) \
  X(stencil_enable) \
  X(two_sided_stencil) \
  X(stencil_fail) \
  X(stencil_depth_fail) \
  X(stencil_pass) \
  X(stencil_function) \
  X(stencil_reference) \
  X(stencil_mask) \
  X(stencil_write_mask) \
  X(back_stencil_reference) \
  X(back_stencil_mask) \
  X(back_stencil_write_mask) \
  X(ccw_stencil_fail) \
  X(ccw_stencil_depth_fail) \
  X(ccw_stencil_pass) \
  X(ccw_stencil_function) \
  X(scissor_enable) \
  X(slope_scaled_depth_bias_bits) \
  X(depth_bias_bits) \
  X(depth_bias_enable) \
  X(depth_bias_representable)
#define REX_NATIVE_FIXED_HASH_SUFFIX(X) \
  X(color_write_mask) \
  X(sample_mask) \
  X(viewport_bits) \
  X(scissor)

template <typename State>
inline uint64_t HashNativeFixedFunctionState(const State& state) {
  // A two-copy path is valid only when the compiler's actual member offsets
  // prove that each serialized run is contiguous. Skip the gap between runs.
  if constexpr (std::is_standard_layout_v<State> && std::is_trivially_copyable_v<State>) {
    constexpr size_t prefix_end = offsetof(State, depth_bias_representable) +
                                  sizeof(state.depth_bias_representable);
    constexpr size_t suffix_begin = offsetof(State, color_write_mask);
    constexpr size_t suffix_end = offsetof(State, scissor) + sizeof(state.scissor);
    constexpr bool contiguous = [] {
      size_t expected = 0;
      bool valid = true;
#define REX_NATIVE_CHECK_MEMBER(member) \
      valid &= offsetof(State, member) == expected; \
      expected += sizeof(State::member);
      REX_NATIVE_FIXED_HASH_PREFIX(REX_NATIVE_CHECK_MEMBER)
      valid &= expected == prefix_end && prefix_end <= suffix_begin;
      expected = suffix_begin;
      REX_NATIVE_FIXED_HASH_SUFFIX(REX_NATIVE_CHECK_MEMBER)
#undef REX_NATIVE_CHECK_MEMBER
      return valid && expected == suffix_end && suffix_end <= sizeof(State);
    }();
    if constexpr (contiguous) {
      constexpr size_t used = prefix_end + suffix_end - suffix_begin;
      std::array<uint8_t, used> bytes;
      const auto* raw = reinterpret_cast<const uint8_t*>(&state);
      std::memcpy(bytes.data(), raw, prefix_end);
      std::memcpy(bytes.data() + prefix_end, raw + suffix_begin, suffix_end - suffix_begin);
      return XXH3_64bits_withSeed(bytes.data(), used, 0);
    }
  }
  std::array<uint8_t, sizeof(State)> bytes{};
  size_t used = 0;
  const auto add = [&](const auto& value) {
    std::memcpy(bytes.data() + used, &value, sizeof(value));
    used += sizeof(value);
  };
#define REX_NATIVE_ADD_MEMBER(member) add(state.member);
  REX_NATIVE_FIXED_HASH_PREFIX(REX_NATIVE_ADD_MEMBER)
  REX_NATIVE_FIXED_HASH_SUFFIX(REX_NATIVE_ADD_MEMBER)
#undef REX_NATIVE_ADD_MEMBER
  return XXH3_64bits_withSeed(bytes.data(), used, 0);
}
#undef REX_NATIVE_FIXED_HASH_PREFIX
#undef REX_NATIVE_FIXED_HASH_SUFFIX
// Values excluded here never select a compiled pipeline. Keep blend constants
// and the front/back stencil relationship: portability validation reads them.
// Do not modify the draw itself; dynamic binding still uses its complete state.
template <typename State>
inline State NativePipelineMemoState(State state) {
  state.viewport_bits = {};
  state.scissor = {};
  state.scissor_enable = 0;
  state.alpha_reference = 0;
  state.slope_scaled_depth_bias_bits = 0;
  state.depth_bias_bits = 0;
  // The numeric reference is dynamic; equality of the two faces can affect
  // representability on devices without separate stencil mask/reference.
  const bool references_equal = state.stencil_reference == state.back_stencil_reference;
  state.stencil_reference = 0;
  state.back_stencil_reference = references_equal ? 0u : 1u;
  return state;
}
}  // namespace rex::graphics::gta4_native
