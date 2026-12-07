#pragma once
#include "gta4_audio_filter_block.h"

#if defined(__GNUC__) || defined(__clang__)
namespace gta4::audio {
// The caller has proved that all 256 words stay in one mapped address
// interval, aligned and without guest-address wrap. Keep volatile access
// and byte order identical to REX_LOAD_U32 / REX_STORE_U32.
template <bool A, bool B>
inline void RunContiguousFilterBlock(FilterBlockState& state, volatile uint32_t* words) {
  RunFilterBlock<A, B>(state,
      [&](unsigned i) { return __builtin_bswap32(words[i]); },
      [&](unsigned i, uint32_t value) { words[i] = __builtin_bswap32(value); });
}
}  // namespace gta4::audio
#endif
