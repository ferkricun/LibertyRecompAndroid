#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace rex::graphics::gta4_native {

// Only the known float32 element formats require no post-copy fixups.
// Unknown or packed formats conservatively keep the original conversion.
template <typename Elements>
bool NativeVertexStreamWordCopyOnly(const Elements& elements, uint32_t stream,
                                    uint32_t stride) {
  if (!stride) return false;
  for (const auto& element : elements) {
    if (element.stream != stream || element.offset >= stride) continue;
    switch (element.type) {
      case 0x2C83A4:
      case 0x2C23A5:
      case 0x2A23B9:
      case 0x1A23A6:
        break;
      default:
        return false;
    }
  }
  return true;
}

// Same byte conversion as the original renderer, including the partial
// trailing word. Source and destination must be disjoint.
inline void CopyNativeGuestWordsToHost(uint8_t* destination, const uint8_t* source,
                                       size_t size) {
  size_t offset = 0;
#if defined(__aarch64__)
  for (; size - offset >= 64; offset += 64) {
    uint8x16x4_t block = vld1q_u8_x4(source + offset);
    block.val[0] = vrev32q_u8(block.val[0]);
    block.val[1] = vrev32q_u8(block.val[1]);
    block.val[2] = vrev32q_u8(block.val[2]);
    block.val[3] = vrev32q_u8(block.val[3]);
    vst1q_u8_x4(destination + offset, block);
  }
  for (; size - offset >= 16; offset += 16) {
    vst1q_u8(destination + offset, vrev32q_u8(vld1q_u8(source + offset)));
  }
#endif
  while (size - offset >= sizeof(uint32_t)) {
    uint32_t word;
    std::memcpy(&word, source + offset, sizeof(word));
    word = __builtin_bswap32(word);
    std::memcpy(destination + offset, &word, sizeof(word));
    offset += sizeof(word);
  }
  if (offset != size) {
    std::memcpy(destination + offset, source + offset, size - offset);
  }
}

}  // namespace rex::graphics::gta4_native
