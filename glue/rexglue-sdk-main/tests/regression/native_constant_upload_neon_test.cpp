#include "native_constant_upload.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <random>
#include <span>

using rex::graphics::gta4_native::NativeConstantUploadTracker;

int main() {
  std::mt19937 rng(0x3985);
  constexpr size_t size = 4096;
  std::array<uint8_t, size + 7> storage{}, expected{}, source{};
  // Deliberately unaligned bases, aligned logical offsets and lengths.
  auto dst = std::span(storage).subspan(3, size);
  auto ref = std::span(expected).subspan(3, size);
  auto src = std::span(source).subspan(1, size);
  NativeConstantUploadTracker tracker;
  size_t initialized = 0, frame_written = 0;
  for (unsigned trial = 0; trial < 100000; ++trial) {
    if (trial % 127 == 0) { tracker.BeginFrame(); frame_written = 0; }
    if (trial % 997 == 0) { tracker.ResetStorage(); initialized = frame_written = 0; }
    const size_t offset = (rng() % (size / 16)) * 16;
    const size_t bytes = (1 + rng() % std::min<size_t>(32, (size - offset) / 16)) * 16;
    const bool guest = rng() % 2, compare = rng() % 5 != 0;
    // All equal, sparse changes, all changed, and arbitrary bytes.
    const unsigned mode = trial % 4;
    for (size_t i = 0; i < bytes; ++i) {
      const size_t from = guest ? (i ^ 3u) : i;
      src[i] = (mode == 0 || (mode == 1 && rng() % 16 != 0))
          ? ref[offset + from] : uint8_t(rng());
      if (mode == 2) src[i] = uint8_t(ref[offset + from] ^ 0xffu);
    }
    size_t written = 0;
    for (size_t i = 0; i < bytes; i += 16) {
      std::array<uint8_t, 16> converted{};
      for (size_t j = 0; j < 16; ++j)
        converted[j] = src[i + (guest ? (j ^ 3u) : j)];
      auto target = ref.subspan(offset + i, 16);
      if (!compare || offset + i >= initialized ||
          !std::equal(converted.begin(), converted.end(), target.begin())) {
        std::copy(converted.begin(), converted.end(), target.begin());
        written += 16;
      }
    }
    const auto result = tracker.Write(dst, offset, src.first(bytes), guest, compare);
    initialized = std::max(initialized, offset + bytes);
    frame_written += written;
    assert(result && *result == written);
    assert(tracker.initialized_bytes() == initialized && tracker.written_bytes() == frame_written);
    assert(storage == expected);
    assert(!tracker.Write(dst, offset + 1, src.first(bytes), guest));
    assert(!tracker.Write(dst, size, src.first(16), guest));
    assert(!tracker.Write(dst, offset, src.first(15), guest));
    assert(tracker.initialized_bytes() == initialized && tracker.written_bytes() == frame_written);
  }
}
