#pragma once

#if defined(__aarch64__)
#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>

namespace rex::graphics::gta4_native {

// Both buffers contain complete 16-byte registers. Load all source and old
// destination bytes before writing, so even a changed group is read once.
// Compare bytes, not floats (NaNs and signed zeros remain bit-exact).
inline size_t CompareStoreConstantGroup(uint8_t* dst, const uint8_t* src, bool swap_words) {
  uint8x16x4_t value = vld1q_u8_x4(src);
  if (swap_words) {
    value.val[0] = vrev32q_u8(value.val[0]);
    value.val[1] = vrev32q_u8(value.val[1]);
    value.val[2] = vrev32q_u8(value.val[2]);
    value.val[3] = vrev32q_u8(value.val[3]);
  }
  const uint8x16x4_t old = vld1q_u8_x4(dst);
  const uint8x16_t d0 = veorq_u8(value.val[0], old.val[0]);
  const uint8x16_t d1 = veorq_u8(value.val[1], old.val[1]);
  const uint8x16_t d2 = veorq_u8(value.val[2], old.val[2]);
  const uint8x16_t d3 = veorq_u8(value.val[3], old.val[3]);
  if (!vmaxvq_u8(vorrq_u8(vorrq_u8(d0, d1), vorrq_u8(d2, d3)))) return 0;
  size_t written = 0;
  if (vmaxvq_u8(d0)) { vst1q_u8(dst, value.val[0]); written += 16; }
  if (vmaxvq_u8(d1)) { vst1q_u8(dst + 16, value.val[1]); written += 16; }
  if (vmaxvq_u8(d2)) { vst1q_u8(dst + 32, value.val[2]); written += 16; }
  if (vmaxvq_u8(d3)) { vst1q_u8(dst + 48, value.val[3]); written += 16; }
  return written;
}

inline size_t CompareStoreConstantRegister(uint8_t* dst, const uint8_t* src, bool swap_words) {
  uint8x16_t value = vld1q_u8(src);
  if (swap_words) value = vrev32q_u8(value);
  if (!vmaxvq_u8(veorq_u8(value, vld1q_u8(dst)))) return 0;
  vst1q_u8(dst, value);
  return 16;
}

}  // namespace rex::graphics::gta4_native
#endif
