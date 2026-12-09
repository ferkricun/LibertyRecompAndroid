#pragma once
#include <arm_neon.h>
#include "gta4_audio_ramped_mix_kernel.h"

namespace gta4::audio {
struct NativeRampedMixNeonOps {
  using Vector = float32x4_t;
  static inline Vector Load(const uint8_t* p) {
    return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(p)));
  }
  static inline void Store(uint8_t* p, Vector v) {
    vst1q_u8(p, vrev32q_u8(vreinterpretq_u8_f32(v)));
  }
  static inline Vector Add(Vector a, Vector b) { return vaddq_f32(a, b); }
  static inline Vector Mul(Vector a, Vector b) { return vmulq_f32(a, b); }
  static inline Vector ReverseLanes(Vector v) {
    const Vector reversed = vrev64q_f32(v);
    return vextq_f32(reversed, reversed, 2);
  }
};

// Selectable separately from the existing single-vector NEON implementation.
struct NativeRampedMixGroupedNeonOps : NativeRampedMixNeonOps {
  static inline float32x4x4_t Load4(const uint8_t* p) {
    const uint8x16x4_t raw = vld1q_u8_x4(p);
    return {{vreinterpretq_f32_u8(vrev32q_u8(raw.val[0])),
             vreinterpretq_f32_u8(vrev32q_u8(raw.val[1])),
             vreinterpretq_f32_u8(vrev32q_u8(raw.val[2])),
             vreinterpretq_f32_u8(vrev32q_u8(raw.val[3]))}};
  }
  static inline void Store4(uint8_t* p, Vector a, Vector b, Vector c, Vector d) {
    const uint8x16x4_t raw = {{vrev32q_u8(vreinterpretq_u8_f32(a)),
                              vrev32q_u8(vreinterpretq_u8_f32(b)),
                              vrev32q_u8(vreinterpretq_u8_f32(c)),
                              vrev32q_u8(vreinterpretq_u8_f32(d))}};
    vst1q_u8_x4(p, raw);
  }
};
}  // namespace gta4::audio
