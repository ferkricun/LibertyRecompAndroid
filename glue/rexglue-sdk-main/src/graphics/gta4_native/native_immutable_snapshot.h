#pragma once
#include <cstdint>
#include <memory>
#include <type_traits>

namespace rex::graphics::gta4_native {
// A worker-owned map stores one immutable value per update. Commands and
// recorder map copies retain the exact revision, including its capture hash.
template <typename T>
struct NativeImmutableSnapshot {
  static_assert(std::is_trivially_copyable_v<T>);
  std::shared_ptr<const T> data;
  uint64_t hash = 0;

  static NativeImmutableSnapshot Capture(const T& value, uint64_t capture_hash) {
    return {std::make_shared<const T>(value), capture_hash};
  }
};
}  // namespace rex::graphics::gta4_native
