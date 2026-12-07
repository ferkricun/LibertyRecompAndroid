#pragma once
#include <stdint.h>

namespace rex::system {
// This entry is the actual GTA IV guest mixer thread, not the runtime
// Audio Worker or the XMA decoder. Match the title and entry, not the
// nondeterministic XThread name/address.
inline constexpr uint32_t kGta4MixerTitle = 0x545407F2u;
inline constexpr uint32_t kGta4MixerEntry = 0x821909D0u;
inline constexpr int kGta4MixerNice = -10;

inline constexpr bool IsAndroidGta4Mixer(uint32_t title, uint32_t entry,
                                        bool guest) noexcept {
  return guest && title == kGta4MixerTitle && entry == kGta4MixerEntry;
}

inline constexpr int AndroidGta4MixerNice(int requested, bool boost) noexcept {
  return boost && requested > kGta4MixerNice ? kGta4MixerNice : requested;
}
}  // namespace rex::system
