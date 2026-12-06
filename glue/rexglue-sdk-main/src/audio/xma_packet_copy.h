#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace rex::audio {

// Copy a complete frame resident in one packet without staging the packet.
// Retain its original bit alignment, clear bits outside the frame, and zero
// the decoder's required read padding. The caller writes the XMA header.
inline bool CopyResidentXmaFrame(std::span<const uint8_t> packet, size_t offset,
                                 size_t bits, std::span<uint8_t> output,
                                 size_t decoder_padding) noexcept {
  if (!bits || packet.size() > SIZE_MAX / 8 || offset > packet.size() * 8 ||
      bits > packet.size() * 8 - offset) return false;
  const size_t prefix = offset & 7;
  const size_t payload_bits = prefix + bits;
  const size_t bytes = payload_bits / 8 + (payload_bits % 8 != 0);
  if (output.empty() || bytes > output.size() - 1 ||
      decoder_padding > output.size() - 1 - bytes) return false;
  output[0] = 0;
  std::memcpy(output.data() + 1, packet.data() + offset / 8, bytes);
  output[1] &= uint8_t(0xffu >> prefix);
  if (const size_t tail = payload_bits & 7) {
    output[bytes] &= uint8_t(0xffu << (8 - tail));
  }
  std::memset(output.data() + 1 + bytes, 0, decoder_padding);
  return true;
}

}  // namespace rex::audio
