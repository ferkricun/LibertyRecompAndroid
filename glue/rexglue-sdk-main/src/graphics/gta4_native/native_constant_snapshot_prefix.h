#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>
#include <cstring>

namespace rex::graphics::gta4_native {
// A partial snapshot belongs to a previous immutable version. Reuse its
// bytes only if every actual modification starts outside its valid prefix.
inline bool CanShareConstantPrefix(size_t valid, size_t bank_size,
                                   size_t first_changed) noexcept {
  return valid != 0 && valid < bank_size && first_changed >= valid;
}

// Shared prefix bytes may belong to older in-flight draws. Never extend
// that allocation in place, even if the previous owner has just retired.
template <typename Copy>
inline void ExtendConstantPrefix(
    std::shared_ptr<const std::vector<uint8_t>>& materialized,
    size_t& valid, bool& shared_prefix, const std::vector<uint8_t>& canonical,
    size_t requested, Copy&& copy) {
  if (!valid || valid >= requested) return;
  if (shared_prefix) {
    materialized = copy(canonical, requested);
    shared_prefix = false;
  } else {
    auto* data = const_cast<uint8_t*>(materialized->data());
    std::memcpy(data + valid, canonical.data() + valid, requested - valid);
  }
  valid = requested;
}
}  // namespace rex::graphics::gta4_native
