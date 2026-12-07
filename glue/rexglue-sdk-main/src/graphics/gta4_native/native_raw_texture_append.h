#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace rex::graphics::gta4_native {
// The caller has already validated the guest span and aligned append offset.
// Guest memory is disjoint from the host payload. When no padding is needed,
// construct the appended bytes directly instead of zeroing then copying them.
inline void AppendNativeRawTextureSpan(std::vector<uint8_t>& payload, size_t offset,
                                      const uint8_t* source, size_t bytes) {
  if (!bytes) {
    payload.resize(offset);
    return;
  }
  if (offset == payload.size()) {
    payload.insert(payload.end(), source, source + bytes);
  } else {
    payload.resize(offset + bytes);
    std::memcpy(payload.data() + offset, source, bytes);
  }
}
}  // namespace rex::graphics::gta4_native
