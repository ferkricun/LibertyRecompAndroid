#pragma once
#include <cstddef>
#include <cstdint>

namespace rex::graphics::gta4_native {

// Worker-only memo for one immutable constant version. An actual write at
// or beyond the end of a hashed prefix cannot change that prefix's hash.
// A new version may inherit the scalar hash, never the previous storage.
struct NativeConstantPrefixHashMemo {
  uint64_t hash = 0;
  uint32_t bytes = 0;

  template <typename Hash>
  uint64_t Get(uint32_t requested, Hash&& calculate) {
    if (!requested) return calculate();
    if (bytes != requested) {
      hash = calculate();
      bytes = requested;
    }
    return hash;
  }

  void InheritUnchangedPrefix(const NativeConstantPrefixHashMemo& previous,
                              size_t first_changed) noexcept {
    if (previous.bytes && previous.bytes <= first_changed) {
      hash = previous.hash;
      bytes = previous.bytes;
    }
  }
};

}  // namespace rex::graphics::gta4_native
