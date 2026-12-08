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

// Prove that all eight addresses lie in one RAM window before any reads.
// Phase and byte-offset wrap are allowed by the original slow path.
inline bool GatherRunInRam(uint64_t source, uint64_t step, uint64_t phase) noexcept {
  if (step > (UINT64_MAX - phase) / 7) return false;
  const uint32_t first_index = uint32_t(phase >> 32);
  const uint32_t last_index = uint32_t((phase + step * 7) >> 32);
  if ((first_index ^ last_index) & 0x80000000u) return false;
  const uint32_t first = uint32_t(source + uint32_t(first_index << 1));
  const uint64_t last = uint64_t(first) + uint64_t(last_index - first_index) * 2;
  return (first >= 0x10000u && last <= 0x7EFFFFFCu) ||
         (first >= 0xA0000000u && last <= 0xBFFFFFFCu) ||
         (first >= 0xC0000000u && last <= 0xDFFFFFFCu) ||
         (first >= 0xE0000000u && last <= 0xFFCFFFFCu);
}

// sub_821B0310's eight-iteration gather shifts the selected big-endian
// halfword into the low lane of v10/v12 on every iteration. After eight
// iterations their old contents are dead, so write the final lanes directly.
// Do not touch state or guest memory until the entire group is validated.
template <typename Read16, typename MakeRunReader>
inline bool TryGatherSamples8(uint64_t source, uint64_t step, uint64_t& phase,
                              uint64_t& last_address, uint16_t* current,
                              uint16_t* next, Read16 read, MakeRunReader make_run_reader) {
  if (source & 1u) return false;
  uint64_t cursor = phase;
  uint64_t address = 0;
  if (GatherRunInRam(source, step, phase)) {
    const uint32_t first = uint32_t(source + uint32_t(uint32_t(phase >> 32) << 1));
    // The entire run is in one non-wrapping RAM window. A caller may
    // translate its first address once and use offsets for the same reads.
    auto run_read = make_run_reader(first);
    for (unsigned i = 0; i < 8; ++i) {
      address = source + uint32_t(uint32_t(cursor >> 32) << 1);
      cursor += step;
      next[7 - i] = run_read(uint32_t(address) + 2);
      current[7 - i] = run_read(uint32_t(address));
    }
    phase = cursor;
    last_address = address;
    return true;
  }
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
template <typename Read16>
inline bool TryGatherSamples8(uint64_t source, uint64_t step, uint64_t& phase,
                              uint64_t& last_address, uint16_t* current,
                              uint16_t* next, Read16 read) {
  return TryGatherSamples8(source, step, phase, last_address, current, next,
                           read, [&](uint32_t) { return read; });
}
}  // namespace gta4::audio
