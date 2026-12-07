#pragma once
#include <cstdint>

namespace gta4::memory {
inline bool CopyVirtualRange(uint32_t address, uint32_t size) noexcept {
  const uint64_t end = uint64_t(address) + size;
  return (address >= 0x10000u && end <= 0x7F000000ull) ||
         (address >= 0x82000000u && end <= 0x84000000ull);
}

// Only the aligned 128-byte loop of sub_82A11940. Retain the last full
// block, so the original code reconstructs every final VMX temporary.
// Reject aliases, overlap, wrapping addresses and non-RAM ranges.
inline uint32_t NativeCopyPrefixBytes(uint32_t dst, uint32_t src, uint32_t size) noexcept {
  if (size < 256 || (dst & 127u) || (src & 15u) ||
      !CopyVirtualRange(dst, size) || !CopyVirtualRange(src, size) ||
      !(uint64_t(dst) + size <= src || uint64_t(src) + size <= dst)) return 0;
  return (size & ~127u) - 128u;
}

template <typename Copy>
void TryNativeCopyPrefix(uint64_t& dst, uint64_t& src, uint64_t& remaining,
                         uint64_t& r4, Copy copy) {
  const uint32_t size = uint32_t(remaining);
  const uint32_t bytes = NativeCopyPrefixBytes(uint32_t(dst), uint32_t(src), size);
  if (!bytes) return;
  copy(uint32_t(dst), uint32_t(src), bytes);
  // Each omitted iteration whose remaining count exceeded 256 ends with
  // r4=128 (the original dcbzl operand, even after its prefetch assignment).
  // The retained final iteration cannot exceed 255.
  if (size > 256) r4 = 128;
  dst += bytes;
  src += bytes;
  remaining -= bytes;
}
}  // namespace gta4::memory
