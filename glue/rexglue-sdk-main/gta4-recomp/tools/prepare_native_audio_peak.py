#!/usr/bin/env python3
"""Guarded specialization of the audio compressor peak scan in a build copy."""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_82934F00) {"
LENGTH = 38140
FINGERPRINT = 0x6120296a827c3bd2
REPLACEMENTS = (
    ("\tuint32_t ea{};", "\tuint32_t ea{};\n\t::gta4::audio::PeakWindow native_peaks;\n\tbool native_peaks_valid = false;"),
    ("\tctx.r4.u64 = r26.u64 - r30.u64;\nloc_82934FB8:", "\tctx.r4.u64 = r26.u64 - r30.u64;\n\t// The original audio critical section covers this channel. The scratch\n\t// output is disjoint, so none of these input words are changed by the loop.\n\tnative_peaks_valid = ::gta4::audio::PeakAddressDomain(\n\t    r31.u32, r25.u32, r30.u32, r26.u32, r29.u32) &&\n\t    ::gta4::audio::BuildPeakWindow(native_peaks,\n\t        [&](unsigned i) { return REX_LOAD_U32(r25.u32 + 4 * i); },\n\t        [&](unsigned i) { return REX_LOAD_U32(r30.u32 + 4 * i); });\nloc_82934FB8:"),
    ("\tctx.f12.f64 = ctx.f13.f64 >= 0.0 ? f28.f64 : f27.f64;\n\t// blt cr6,0x8293506c", "\tctx.f12.f64 = ctx.f13.f64 >= 0.0 ? f28.f64 : f27.f64;\n\t// The original gain/envelope math and stores remain intact. Execute the\n\t// final original search to restore every live scratch register and CR/XER.\n\tif (native_peaks_valid && ctx.r10.u32 < ::gta4::audio::kPeakFastSamples) {\n\t\tctx.f0.f64 = double(std::bit_cast<float>(native_peaks[ctx.r10.u32]));\n\t\tgoto loc_82935168;\n\t}\n\t// blt cr6,0x8293506c"),
)


def fingerprint(value):
    h = 14695981039346656037
    for byte in value.encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def transform(source):
    if source.count(START) != 1:
        raise ValueError("reviewed function missing or ambiguous")
    start = source.index(START)
    end = source.index("\nDEFINE_REX_FUNC(", start + len(START))
    function = source[start:end]
    if len(function) != LENGTH or fingerprint(function) != FINGERPRINT:
        raise ValueError("reviewed function changed")
    for old, new in REPLACEMENTS:
        if function.count(old) != 1:
            raise ValueError("reviewed anchor changed")
        function = function.replace(old, new)
    return ('#include "gta4_audio_peak_window.h"\n' + source[:start] +
            function + source[end:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source)
        print("Native audio compressor: reviewed sub_82934F00 peak scan enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native audio peak scan disabled: {exc}; input preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
