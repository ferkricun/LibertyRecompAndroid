#pragma once
#include <stdint.h>

namespace gta4::hot_math {
// Ring cursors normally advance by four words and wrap at most once.
// Preserve the complete unsigned quotient, including zero-divisor behavior.
inline uint32_t RingQuotient(uint32_t n, uint32_t d) noexcept {
  if (!d || n < d) return 0;
  if (n - d < d) return 1;
  return n / d;
}

// A record contains 224 bytes of plane data before its metadata. The
// fast loop reads four whole aligned planes and leaves at least one to
// the original loop. Only ordinary virtual RAM is eligible.
inline bool PlaneRange(uint32_t start, int32_t count) noexcept {
  return !(start & 15u) && count >= 5 && count <= 14 &&
      start >= 0x10000u && uint64_t(start) + uint64_t(count) * 16 <= 0x7F000000ull;
}
}  // namespace gta4::hot_math

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
namespace gta4::hot_math {
// A64 FADDP reductions: (p0+p1)+(p2+p3), exactly the pair order
// of the pinned SIMDe vaddvq_f32 implementation. No fused multiply-add.
inline float32x4_t FourPairwiseSums(float32x4_t a, float32x4_t b,
                                   float32x4_t c, float32x4_t d) noexcept {
  return vpaddq_f32(vpaddq_f32(a, b), vpaddq_f32(c, d));
}
inline float32x4_t FourDot4(float32x4_t a, float32x4_t b,
                           float32x4_t c, float32x4_t d, float32x4_t x) noexcept {
  return FourPairwiseSums(vmulq_f32(a,x), vmulq_f32(b,x),
                          vmulq_f32(c,x), vmulq_f32(d,x));
}
inline float32x4_t LoadReversedPlane(const uint8_t* p) noexcept {
  auto v = vrev64q_u8(vld1q_u8(p));
  return vreinterpretq_f32_u8(vextq_u8(v,v,8));
}
inline uint32_t FourPlanePrefix(const uint8_t* p, float32x4_t x,
                                float32x4_t threshold) noexcept {
  const auto a = LoadReversedPlane(p), b = LoadReversedPlane(p+16);
  const auto c = LoadReversedPlane(p+32), d = LoadReversedPlane(p+48);
  // The generated 0xEF dot multiplies all lanes, then clears lane 0.
  const auto sums = FourPairwiseSums(
      vsetq_lane_f32(0,vmulq_f32(a,x),0), vsetq_lane_f32(0,vmulq_f32(b,x),0),
      vsetq_lane_f32(0,vmulq_f32(c,x),0), vsetq_lane_f32(0,vmulq_f32(d,x),0));
  const auto distances = vcombine_f32(vget_low_f32(vtrn1q_f32(a,b)),
                                      vget_low_f32(vtrn1q_f32(c,d)));
  // Return the first ordered hit, or four if none. Keep the hit itself
  // for the original loop to reproduce its final scratch registers.
  const uint32x4_t indices = {0, 1, 2, 3};
  const auto hits = vcgtq_f32(vsubq_f32(sums,distances),threshold);
  return vminvq_u32(vbslq_u32(hits, indices, vdupq_n_u32(4)));
}
inline bool FourPlanesAllPass(const uint8_t* p, float32x4_t x,
                              float32x4_t threshold) noexcept {
  return FourPlanePrefix(p, x, threshold) == 4;
}
}  // namespace gta4::hot_math
#endif
