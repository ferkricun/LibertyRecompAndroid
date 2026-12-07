#!/usr/bin/env python3
"""Guarded A64 hot-loop substitutions on generated build copies."""
import argparse
from pathlib import Path
import sys

SPECS = {
    "reverb": ("DEFINE_REX_FUNC(sub_82935BD0) {", 38293, 0xa7376a1fbb7bfda,
        (
    ("\t// vmsum4fp128 v13,v8,v0\n\tsimde_mm_store_ps(v13.f32, simde_mm_dp_ps(simde_mm_load_ps(v8.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vaddfp v12,v12,v0\n\tsimde_mm_store_ps(v12.f32, simde_mm_add_ps(simde_mm_load_ps(v12.f32), simde_mm_load_ps(v0.f32)));\n\t// vmsum4fp128 v27,v6,v0\n\tsimde_mm_store_ps(v27.f32, simde_mm_dp_ps(simde_mm_load_ps(v6.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vmsum4fp128 v26,v7,v0\n\tsimde_mm_store_ps(v26.f32, simde_mm_dp_ps(simde_mm_load_ps(v7.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vmsum4fp128 v25,v5,v0\n\tsimde_mm_store_ps(v25.f32, simde_mm_dp_ps(simde_mm_load_ps(v5.f32), simde_mm_load_ps(v0.f32), 0xFF));", "#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\t{\n\t\tconst auto dots = ::gta4::hot_math::FourDot4(vld1q_f32(v8.f32),\n\t\t    vld1q_f32(v6.f32), vld1q_f32(v7.f32), vld1q_f32(v5.f32), vld1q_f32(v0.f32));\n\t\tvst1q_f32(v13.f32, vdupq_laneq_f32(dots, 0));\n\t\tvst1q_f32(v27.f32, vdupq_laneq_f32(dots, 1));\n\t\tvst1q_f32(v26.f32, vdupq_laneq_f32(dots, 2));\n\t\tvst1q_f32(v25.f32, vdupq_laneq_f32(dots, 3));\n\t\tvst1q_f32(v12.f32, vaddq_f32(vld1q_f32(v12.f32), vld1q_f32(v0.f32)));\n\t}\n#else\n\t// vmsum4fp128 v13,v8,v0\n\tsimde_mm_store_ps(v13.f32, simde_mm_dp_ps(simde_mm_load_ps(v8.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vaddfp v12,v12,v0\n\tsimde_mm_store_ps(v12.f32, simde_mm_add_ps(simde_mm_load_ps(v12.f32), simde_mm_load_ps(v0.f32)));\n\t// vmsum4fp128 v27,v6,v0\n\tsimde_mm_store_ps(v27.f32, simde_mm_dp_ps(simde_mm_load_ps(v6.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vmsum4fp128 v26,v7,v0\n\tsimde_mm_store_ps(v26.f32, simde_mm_dp_ps(simde_mm_load_ps(v7.f32), simde_mm_load_ps(v0.f32), 0xFF));\n\t// vmsum4fp128 v25,v5,v0\n\tsimde_mm_store_ps(v25.f32, simde_mm_dp_ps(simde_mm_load_ps(v5.f32), simde_mm_load_ps(v0.f32), 0xFF));\n#endif"),
    ("r14.u64 = uint32_t(ctx.r5.u32 ? ctx.r7.u32 / ctx.r5.u32 : 0);", "r14.u64 = ::gta4::hot_math::RingQuotient(ctx.r7.u32, ctx.r5.u32);"),
    ("ctx.r5.u64 = uint32_t(ctx.r6.u32 ? ctx.r8.u32 / ctx.r6.u32 : 0);", "ctx.r5.u64 = ::gta4::hot_math::RingQuotient(ctx.r8.u32, ctx.r6.u32);"),
)),
    "planes": ("DEFINE_REX_FUNC(sub_822A22C0) {", 4424, 0x86cbb911453002ee,
        (
    ("\tctx.r11.s64 = ctx.r7.s64 + -236;\nloc_822A2320:", "\tctx.r11.s64 = ctx.r7.s64 + -236;\n#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\t// The plane list is read-only for this query. Do not read beyond\n\t// the declared record and always execute the final original test.\n\tif (::gta4::hot_math::PlaneRange(ctx.r11.u32, ctx.r9.s32)) {\n\t\tctx.fpscr.enableFlushMode();\n\t\twhile (ctx.r9.s32 - ctx.r10.s32 >= 5) {\n\t\t\tconst auto prefix = ::gta4::hot_math::FourPlanePrefix(REX_RAW_ADDR(ctx.r11.u32),\n\t\t\t    vld1q_f32(v13.f32), vld1q_f32(v12.f32));\n\t\t\tctx.r10.u64 += prefix;\n\t\t\tctx.r11.u64 += prefix * 16u;\n\t\t\tif (prefix != 4) break;\n\t\t}\n\t}\n#endif\nloc_822A2320:"),
)),
}


def fingerprint(value):
    h = 14695981039346656037
    for byte in value.encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def pack_reverb(function):
    # The original fingerprint and every original hot-math anchor have
    # already been verified. Preserve the previous batched path on mismatch.
    declaration = "\tPPCRegister temp{};\n\tuint32_t ea{};\n"
    label = "loc_82935D4C:"
    batch = "#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\t{\n\t\tconst auto dots = ::gta4::hot_math::FourDot4"
    end_anchor = "\tsimde_mm_store_si128((simde__m128i*)v0.u32, simde_mm_unpackhi_epi32(simde_mm_load_si128((simde__m128i*)v27.u32), simde_mm_load_si128((simde__m128i*)v0.u32)));"
    for anchor in (declaration, label, batch, end_anchor):
        if function.count(anchor) != 1:
            raise ValueError("reviewed reverb packing anchor changed")
    start = function.index(batch)
    end = function.index(end_anchor, start) + len(end_anchor)
    previous = function[start:end]
    function = function[:start] + "#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\tif (reverb_pack_masks) {\n\t\tconst auto dots = ::gta4::hot_math::FourDot4(vld1q_f32(v8.f32),\n\t\t    vld1q_f32(v6.f32), vld1q_f32(v7.f32), vld1q_f32(v5.f32), vld1q_f32(v0.f32));\n\t\tvst1q_f32(v13.f32, vdupq_laneq_f32(dots, 0));\n\t\tvst1q_f32(v12.f32, vaddq_f32(vld1q_f32(v12.f32), vld1q_f32(v0.f32)));\n\t\tea = (ctx.r9.u32) & ~0xF;\n\t\tsimde_mm_store_si128((simde__m128i*)REX_RAW_ADDR(ea), simde_mm_shuffle_epi8(simde_mm_load_si128((simde__m128i*)v13.u8), simde_mm_load_si128((simde__m128i*)VectorMaskL)));\n\t\tctx.r9.s64 = ctx.r9.s64 + 16;\n\t\tvst1q_f32(v0.f32, ::gta4::hot_math::ReverbPackedDots(dots));\n\t} else\n#endif\n\t{\n" + previous + "\n\t}" + function[end:]
    function = function.replace(declaration, declaration + "#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\tbool reverb_pack_masks = false;\n#endif\n")
    function = function.replace(label, "#if defined(SIMDE_ARM_NEON_A64V8_NATIVE) && defined(__aarch64__) && defined(__ARM_NEON)\n\t// v2/v3 are loaded once; check the observed words, not stack alignment.\n\treverb_pack_masks = ::gta4::hot_math::ReverbPackMasks(v2.u32, v3.u32);\n#endif\n" + label)
    return function


def transform(source, mode):
    marker, length, expected, replacements = SPECS[mode]
    if source.count(marker) != 1:
        raise ValueError("reviewed function missing or ambiguous")
    start = source.index(marker)
    end = source.index("\nDEFINE_REX_FUNC(", start + len(marker))
    function = source[start:end]
    if len(function) != length or fingerprint(function) != expected:
        raise ValueError("reviewed function changed")
    for old, new in replacements:
        if function.count(old) != 1:
            raise ValueError("reviewed anchor changed")
        function = function.replace(old, new)
    include = '#include "gta4_native_hot_math.h"\n'
    if mode == "reverb":
        function = pack_reverb(function)
        include += '#include "gta4_reverb_pack.h"\n'
    return include + source[:start] + function + source[end:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--mode", choices=SPECS, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source, args.mode)
        print(f"Native hot math: reviewed {args.mode} loop enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native {args.mode} disabled: {exc}; input preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
