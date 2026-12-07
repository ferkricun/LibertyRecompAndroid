#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <span>

namespace gta4::replay {

// Replay may nest, so scratch is local to a submission, never thread-global.
// Common draw/state commands avoid the heap. Large commands still use an
// exact-size allocation, with no value-initialization before copying.
class CommandCopy {
 public:
  static constexpr size_t kInlineBytes = 512;
  explicit CommandCopy(std::span<const uint8_t> source) : size_(source.size()) {
    if (size_ > kInlineBytes) heap_.reset(new uint8_t[size_]);
    if (size_) std::memcpy(data(), source.data(), size_);
  }
  uint8_t* data() noexcept { return heap_ ? heap_.get() : inline_; }
  size_t size() const noexcept { return size_; }
  std::span<uint8_t> bytes() noexcept { return {data(), size_}; }
 private:
  alignas(16) uint8_t inline_[kInlineBytes];
  std::unique_ptr<uint8_t[]> heap_;
  size_t size_;
};

// The replay scope already temporarily owns these nonoverlapping device
// state regions. If the live bytes equal the immutable captured snapshot,
// the snapshot itself is the original state; no backup or guest write is
// needed. Otherwise keep a private copy before applying the snapshot.
// The snapshot must outlive this scope. Guest mutations during the scope
// are detected at restore time even for initially identical regions.
template <size_t N>
class StateRegion {
 public:
  void Apply(uint8_t* guest, const std::array<uint8_t, N>& snapshot) {
    guest_ = guest;
    if (std::memcmp(guest, snapshot.data(), N) == 0) {
      original_ = snapshot.data();
      return;
    }
    std::memcpy(saved_.data(), guest, N);
    original_ = saved_.data();
    std::memcpy(guest, snapshot.data(), N);
  }
  const uint8_t* original() const noexcept { return original_; }
  bool Changed() const noexcept { return std::memcmp(guest_, original_, N) != 0; }
  void Restore(bool changed) const noexcept {
    if (changed) std::memcpy(guest_, original_, N);
  }
  void Restore() const noexcept { Restore(Changed()); }
 private:
  std::array<uint8_t, N> saved_;  // Written before use; no large zero-fill.
  uint8_t* guest_ = nullptr;
  const uint8_t* original_ = nullptr;
};
}  // namespace gta4::replay
