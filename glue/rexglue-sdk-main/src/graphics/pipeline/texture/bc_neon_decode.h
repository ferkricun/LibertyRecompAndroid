#pragma once

#include <arm_neon.h>
#include <stddef.h>
#include <stdint.h>

namespace rex::graphics::texture_conversion::detail {

inline void BCNeonMakeAlpha(const uint8_t* block, uint8_t* palette) {
  const uint32_t a = block[0], b = block[1];
  palette[0] = block[0];
  palette[1] = block[1];
  if (a > b) {
    for (unsigned i = 2; i < 8; ++i)
      palette[i] = uint8_t(((8 - i) * a + (i - 1) * b) / 7);
  } else {
    for (unsigned i = 2; i < 6; ++i)
      palette[i] = uint8_t(((6 - i) * a + (i - 1) * b) / 5);
    palette[6] = 0;
    palette[7] = 255;
  }
}

// All inputs have already passed through guest endian conversion. The table
// loads read exactly 8 bytes for alpha blocks and 4 bytes for color selectors.
inline uint8x16_t BCNeonAlpha(const uint8_t* block, const uint8_t* palette) {
  const uint8x16_t bytes = vcombine_u8(vld1_u8(block), vdup_n_u8(0));
  const uint8_t lo_index[16] = {2, 2, 2, 3, 3, 3, 4, 4, 5, 5, 5, 6, 6, 6, 7, 7};
  const int8_t lo_shift[16] = {0, -3, -6, -1, -4, -7, -2, -5,
                               0, -3, -6, -1, -4, -7, -2, -5};
  const auto index = vld1q_u8(lo_index);
  const auto shift = vld1q_s8(lo_shift);
  const auto lo = vshlq_u8(vqtbl1q_u8(bytes, index), shift);
  const auto hi = vshlq_u8(vqtbl1q_u8(bytes, vaddq_u8(index, vdupq_n_u8(1))),
                            vaddq_s8(shift, vdupq_n_s8(8)));
  const auto selectors = vandq_u8(vorrq_u8(lo, hi), vdupq_n_u8(7));
  return vqtbl1q_u8(vcombine_u8(vld1_u8(palette), vdup_n_u8(0)), selectors);
}

inline void BCNeonStore4(uint8_t* output, size_t pitch, uint8x16_t values) {
  if (pitch == 4) {
    vst1q_u8(output, values);
    return;
  }
  const auto lanes = vreinterpretq_u32_u8(values);
  const uint32_t a = vgetq_lane_u32(lanes, 0), b = vgetq_lane_u32(lanes, 1);
  const uint32_t c = vgetq_lane_u32(lanes, 2), d = vgetq_lane_u32(lanes, 3);
  __builtin_memcpy(output, &a, 4);
  __builtin_memcpy(output + pitch, &b, 4);
  __builtin_memcpy(output + 2 * pitch, &c, 4);
  __builtin_memcpy(output + 3 * pitch, &d, 4);
}

inline void BCNeonStoreRG(uint8_t* output, size_t pitch, uint8x16_t r, uint8x16_t g) {
  const auto lo = vzip1q_u8(r, g), hi = vzip2q_u8(r, g);
  if (pitch == 8) {
    vst1q_u8(output, lo);
    vst1q_u8(output + 16, hi);
    return;
  }
  vst1_u8(output, vget_low_u8(lo));
  vst1_u8(output + pitch, vget_high_u8(lo));
  vst1_u8(output + 2 * pitch, vget_low_u8(hi));
  vst1_u8(output + 3 * pitch, vget_high_u8(hi));
}

inline uint8x16_t BCNeonExplicitAlpha(const uint8_t* block) {
  const auto bytes = vcombine_u8(vld1_u8(block), vdup_n_u8(0));
  const auto nibbles = vzip1q_u8(vandq_u8(bytes, vdupq_n_u8(15)), vshrq_n_u8(bytes, 4));
  return vorrq_u8(nibbles, vshlq_n_u8(nibbles, 4));
}

inline uint8x16_t BCNeonColorIndices(const uint8_t* block) {
  uint32_t raw;
  __builtin_memcpy(&raw, block + 4, sizeof(raw));
  const auto bytes = vreinterpretq_u8_u32(vdupq_n_u32(raw));
  const uint8_t indices[16] = {0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3};
  const int8_t shifts[16] = {0, -2, -4, -6, 0, -2, -4, -6,
                              0, -2, -4, -6, 0, -2, -4, -6};
  return vshlq_n_u8(vandq_u8(vshlq_u8(vqtbl1q_u8(bytes, vld1q_u8(indices)),
                                        vld1q_s8(shifts)), vdupq_n_u8(3)), 2);
}

inline void BCNeonStoreRGBA(const uint8_t* block, const uint8_t* palette,
                            uint8x16_t a, uint8_t* output, size_t pitch) {
  const auto indices = BCNeonColorIndices(block);
  const auto colors = vld1q_u8(palette);
  const auto r = vqtbl1q_u8(colors, indices);
  const auto g = vqtbl1q_u8(colors, vaddq_u8(indices, vdupq_n_u8(1)));
  const auto b = vqtbl1q_u8(colors, vaddq_u8(indices, vdupq_n_u8(2)));
  if (pitch == 16) {
    const uint8x16x4_t rgba = {{r, g, b, a}};
    vst4q_u8(output, rgba);
    return;
  }
  const auto rg0 = vreinterpretq_u16_u8(vzip1q_u8(r, g));
  const auto rg1 = vreinterpretq_u16_u8(vzip2q_u8(r, g));
  const auto ba0 = vreinterpretq_u16_u8(vzip1q_u8(b, a));
  const auto ba1 = vreinterpretq_u16_u8(vzip2q_u8(b, a));
  vst1q_u8(output, vreinterpretq_u8_u16(vzip1q_u16(rg0, ba0)));
  vst1q_u8(output + pitch, vreinterpretq_u8_u16(vzip2q_u16(rg0, ba0)));
  vst1q_u8(output + 2 * pitch, vreinterpretq_u8_u16(vzip1q_u16(rg1, ba1)));
  vst1q_u8(output + 3 * pitch, vreinterpretq_u8_u16(vzip2q_u16(rg1, ba1)));
}

inline void DecodeBC4Neon(const uint8_t* block, uint8_t* output, size_t pitch) {
  uint8_t p[8];
  BCNeonMakeAlpha(block, p);
  BCNeonStore4(output, pitch, BCNeonAlpha(block, p));
}

inline void DecodeBC5Neon(const uint8_t* block, uint8_t* output, size_t pitch) {
  uint8_t r[8], g[8];
  BCNeonMakeAlpha(block, r);
  BCNeonMakeAlpha(block + 8, g);
  BCNeonStoreRG(output, pitch, BCNeonAlpha(block, r), BCNeonAlpha(block + 8, g));
}

inline void DecodeBC2Neon(const uint8_t* block, const uint8_t* colors,
                          uint8_t* output, size_t pitch) {
  BCNeonStoreRGBA(block + 8, colors, BCNeonExplicitAlpha(block), output, pitch);
}

inline void DecodeBC3Neon(const uint8_t* block, const uint8_t* colors,
                          uint8_t* output, size_t pitch) {
  uint8_t p[8];
  BCNeonMakeAlpha(block, p);
  BCNeonStoreRGBA(block + 8, colors, BCNeonAlpha(block, p), output, pitch);
}

}  // namespace rex::graphics::texture_conversion::detail
