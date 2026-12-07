#pragma once
#include <array>
#include <cstdint>

namespace gta4::audio {
// Only normal RAM. The generated LVLX reads an aligned 16-byte block;
// both selected halfwords must be inside a single supported RAM window.
inline bool GatherPairInRam(uint32_t address) noexcept {
  return !(address & 1u) &&
         ((address >= 0x10000u && address <= 0x7EFFFFFCu) ||
          (address >= 0xA0000000u && address <= 0xBFFFFFFCu) ||
          (address >= 0xC0000000u && address <= 0xDFFFFFFCu) ||
          (address >= 0xE0000000u && address <= 0xFFCFFFFCu));
}

// sub_821B0310's eight-iteration gather shifts the selected big-endian
// halfword into the low lane of v10/v12 on every iteration. After eight
// iterations their old contents are dead, so write the final lanes directly.
// Do not touch state or guest memory until the entire group is validated.
template <typename Read16>
inline bool TryGatherSamples8(uint64_t source, uint64_t step, uint64_t& phase,
                              uint64_t& last_address, uint16_t* current,
                              uint16_t* next, Read16 read) {
  if (source & 1u) return false;
  uint64_t cursor = phase;
  uint64_t address = 0;
  std::array<uint32_t, 8> addresses;
  for (unsigned i = 0; i < 8; ++i) {
    address = source + uint32_t(uint32_t(cursor >> 32) << 1);
    cursor += step;
    addresses[i] = uint32_t(address);
    if (!GatherPairInRam(addresses[i])) return false;
  }
  for (unsigned i = 0; i < 8; ++i) {
    // Preserve original read order (next sample, then current sample).
    next[7 - i] = read(addresses[i] + 2);
    current[7 - i] = read(addresses[i]);
  }
  phase = cursor;
  last_address = address;
  return true;
}
}  // namespace gta4::audio
