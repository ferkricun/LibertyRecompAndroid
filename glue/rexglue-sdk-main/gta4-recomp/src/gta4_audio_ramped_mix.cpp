#include <rex/hook.h>
#include "gta4_init.h"
#include "gta4_audio_ramped_mix.h"
#include "gta4_audio_ramped_mix_call.h"
#if defined(__ANDROID__) && defined(__aarch64__) && defined(__ARM_NEON)
#include <rex/cvar.h>
#include "gta4_audio_ramped_mix_neon.h"

#if defined(GTA4_ANDROID_RAMPED_MIX_NEON)
constexpr bool kRampedMixNeonDefault = true;
#else
constexpr bool kRampedMixNeonDefault = false;
#endif
REXCVAR_DEFINE_BOOL(gta4_native_audio_ramped_mix_neon, kRampedMixNeonDefault,
                    "GTA IV/Performance",
                    "Experimental memory-order NEON ramped mix; restart to compare")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
REXCVAR_DEFINE_BOOL(gta4_native_audio_ramped_mix_grouped_neon, false,
                    "GTA IV/Performance",
                    "Experimental grouped NEON loads/stores; requires ramped_mix_neon")
    .lifecycle(rex::cvar::Lifecycle::kRequiresRestart);
#define GTA4_HAS_RAMPED_MIX_NEON 1
#endif

bool gta4::audio::TryNativeRampedMix(PPCContext& ctx, uint8_t* base, uint64_t& saved_r31,
                                    bool write_cr6) {
  const uint64_t destination_register = ctx.r3.u64;
  const uint64_t source_register = ctx.r4.u64;
  const uint32_t destination = ctx.r3.u32 & ~15u;
  const uint32_t source = ctx.r4.u32 & ~15u;
  const uint32_t initial_gain = ctx.r5.u32 & ~15u;
  const uint32_t gain_step = ctx.r6.u32 & ~15u;
  const auto contiguous = [](uint32_t address, uint32_t size) {
    const uint64_t end = uint64_t(address) + size;
    return end <= 0x100000000ull && !(address < 0xE0000000u && end > 0xE0000000ull);
  };
  if (!contiguous(destination,1024) || !contiguous(source,1024) ||
      !contiguous(initial_gain,16) || !contiguous(gain_step,16)) {
    // Preserve the original address-wrap/alias behavior outside the fast domain.
    return false;
  }
  REX_STORE_U64(ctx.r1.u32 - 8, saved_r31);
  ctx.fpscr.enableFlushMode();
  // Retain the leaf's visible scratch-register results and memory output.
  PPCVRegister* vectors[] = {&ctx.v0,&ctx.v1,&ctx.v2,&ctx.v3,&ctx.v4,&ctx.v5,&ctx.v6,
                            &ctx.v7,&ctx.v8,&ctx.v9,&ctx.v10,&ctx.v11,&ctx.v12,&ctx.v13};
#if defined(GTA4_HAS_RAMPED_MIX_NEON)
  if (REXCVAR_GET(gta4_native_audio_ramped_mix_neon)) {
    const auto mix = [&]<typename Ops>() {
      const auto result = AccumulateRamped256NativeOrder<Ops>(
          REX_RAW_ADDR(destination), REX_RAW_ADDR(source),
          REX_RAW_ADDR(initial_gain), REX_RAW_ADDR(gain_step));
      for (size_t i=0;i<14;++i) vst1q_f32(vectors[i]->f32, result.vectors[i]);
    };
    if (REXCVAR_GET(gta4_native_audio_ramped_mix_grouped_neon))
      mix.template operator()<NativeRampedMixGroupedNeonOps>();
    else
      mix.template operator()<NativeRampedMixNeonOps>();
  } else
#endif
  {
    const auto result = AccumulateRamped256(
        REX_RAW_ADDR(destination), REX_RAW_ADDR(source),
        REX_RAW_ADDR(initial_gain), REX_RAW_ADDR(gain_step));
    for (size_t i=0;i<result.vectors.size();++i) {
      simde_mm_store_ps(vectors[i]->f32,result.vectors[i]);
    }
  }
  ctx.r5.u64 = destination_register - source_register;
  ctx.r10.s64 = static_cast<int64_t>(destination_register) + 1072;
  ctx.r11.s64 = static_cast<int64_t>(source_register) + 1056;
  ctx.r8.s64 = static_cast<int64_t>(destination_register) + 960;
  ctx.r7.s64 = static_cast<int64_t>(destination_register) + 976;
  ctx.r6.u64 = destination_register + 992;
  ctx.r9.s64 = 0;
  ctx.r3.s64 = -32;
  ctx.r4.s64 = -16;
  if (write_cr6) ctx.cr6.compare<uint32_t>(0,0,ctx.xer);
  saved_r31 = REX_LOAD_U64(ctx.r1.u32 - 8);
  return true;
}

REX_HOOK_RAW(sub_82199BC8) {
  if (!gta4::audio::TryNativeRampedMix(ctx, base, ctx.r31.u64, true)) {
    __imp__sub_82199BC8(ctx, base);
  }
}
