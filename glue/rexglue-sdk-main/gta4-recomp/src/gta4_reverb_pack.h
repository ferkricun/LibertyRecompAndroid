#pragma once
#include <stdint.h>
namespace gta4::hot_math {
// The VMX mask words are in reversed host lane order. Check the actual
// loaded mask (including unusual guest stack alignment) before specializing.
inline bool ReverbPackMasks(const uint32_t* a, const uint32_t* b) noexcept {
  return a[0] == 0 && a[1] == 0 && a[2] == 0x1C1D1E1Fu && a[3] == 0x04050607u &&
         b[0] == 0 && b[1] == 0 && b[2] == 0x18191A1Bu && b[3] == 0x00010203u;
}
}  // namespace gta4::hot_math
#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
namespace gta4::hot_math {
// FourDot4 returns (v13, v27, v26, v25). The original two VPERMs
// followed by VMRGHW produce (v13, v26, v27, v25) in host lane order.
inline float32x4_t ReverbPackedDots(float32x4_t dots) noexcept {
  return __builtin_shufflevector(dots, dots, 0, 2, 1, 3);
}
}  // namespace gta4::hot_math
#endif
