#include "gta4_init.h"
#include "gta4_audio_filter.h"
#include "gta4_audio_filter_block.h"
#include "gta4_audio_filter_memory.h"

#include <rex/cvar.h>

REXCVAR_DEFINE_BOOL(gta4_native_audio_filter, true, "GTA IV/Performance",
                    "Use the guarded native sub_829321A0 audio filter loop")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);

namespace gta4::audio {
bool TryNativeFilterBlock(PPCContext& ctx, uint8_t* base, bool a, bool b) {
  const uint32_t sp = ctx.r1.u32;
  if (!REXCVAR_GET(gta4_native_audio_filter) ||
      !FilterBlockAddressDomain(sp, ctx.r11.u64, ctx.r10.u64)) {
    return false;
  }
  const uint32_t samples = ctx.r11.u32 - 8;
  // The original loop uses scalar floating-point mode throughout; there
  // are no calls or VMX instructions that could change it inside the loop.
  ctx.fpscr.disableFlushMode();
  FilterBlockState state;
  PPCRegister* regs[] = {&ctx.f0, &ctx.f1, &ctx.f2, &ctx.f3, &ctx.f4, &ctx.f5, &ctx.f6,
                         &ctx.f7, &ctx.f8, &ctx.f9, &ctx.f10, &ctx.f11, &ctx.f12, &ctx.f13};
  for (unsigned i = 0; i < state.f.size(); ++i) state.f[i] = regs[i]->f64;
  for (unsigned off = 96; off <= 128; off += 4)
    state.stack[(off - 96) / 4] = REX_LOAD_U32(sp + off);
  for (unsigned off = 144; off <= 176; off += 4)
    state.stack[(off - 96) / 4] = REX_LOAD_U32(sp + off);
  const auto read = [&](unsigned i) { return REX_LOAD_U32(samples + i * 4); };
  const auto write = [&](unsigned i, uint32_t v) { REX_STORE_U32(samples + i * 4, v); };
#if defined(__ANDROID__) && defined(__aarch64__) && defined(__clang__)
  // The address guard above excludes wrapping, alias-window crossings and
  // misalignment. Translate once for the single-stage (or bypass) variants.
  // The two-stage host benchmark did not improve; retain its original path.
  if (!(a && b)) {
    auto* const words = reinterpret_cast<volatile uint32_t*>(REX_RAW_ADDR(samples));
    if (a) RunContiguousFilterBlock<true, false>(state, words);
    else if (b) RunContiguousFilterBlock<false, true>(state, words);
    else RunContiguousFilterBlock<false, false>(state, words);
  } else {
    RunFilterBlock<true, true>(state, read, write);
  }
#else
  if (a && b) RunFilterBlock<true, true>(state, read, write);
  else if (a) RunFilterBlock<true, false>(state, read, write);
  else if (b) RunFilterBlock<false, true>(state, read, write);
  else RunFilterBlock<false, false>(state, read, write);
#endif
  // Keep disabled states and coefficient words untouched; only the eight
  // original mutable history slots are eligible for writeback.
  if (a) for (unsigned off = 164; off <= 176; off += 4)
    REX_STORE_U32(sp + off, state.stack[(off - 96) / 4]);
  if (b) for (unsigned off = 116; off <= 128; off += 4)
    REX_STORE_U32(sp + off, state.stack[(off - 96) / 4]);
  for (unsigned i = 0; i < state.f.size(); ++i) regs[i]->f64 = state.f[i];
  ctx.r10.u64 = 0;
  ctx.r11.u64 += 1024;
  return true;
}
}  // namespace gta4::audio
