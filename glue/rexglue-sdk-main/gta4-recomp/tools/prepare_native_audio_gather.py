#!/usr/bin/env python3
"""Specialize the reviewed resampler sample gather in a generated build copy."""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_821B0310) {"
LOOP = "loc_821B043C:\n"
END = "\t// vupkhsh v9,v10"
LENGTH = 17901
FINGERPRINT = 0x1b2bb3261af3ff66

FAST = """\tif (ctx.r7.u32 == 2 &&
\t    ::gta4::audio::TryGatherSamples8(ctx.r3.u64, ctx.r8.u64, ctx.r11.u64,
\t        ctx.r9.u64, v10.u16, v12.u16,
\t        [&](uint32_t address) { return REX_LOAD_U16(address); },
\t        [&](uint32_t first) {
\t          const auto* start = reinterpret_cast<const volatile uint16_t*>(REX_RAW_ADDR(first));
\t          return [start, first](uint32_t address) {
\t            return __builtin_bswap16(start[(address - first) / 2]);
\t          };
\t        })) {
\t\tctx.r10.s64 = 0;
\t\tcr6.compare<uint32_t>(0, 0, xer);
\t\tgoto loc_native_sample_gather_complete;
\t}
"""
LABEL = "loc_native_sample_gather_complete:\n"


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
    if function.count(LOOP) != 1 or function.count(END) != 1:
        raise ValueError("reviewed loop changed")
    first = start + function.index(LOOP) + len(LOOP)
    last = start + function.index(END)
    if not first < last:
        raise ValueError("invalid loop bounds")
    return ('#include "gta4_audio_sample_gather.h"\n' + source[:first] +
            FAST + source[first:last] + LABEL + source[last:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source)
        print("Native audio resampler: reviewed sub_821B0310 gather enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native audio gather disabled: {exc}; original source preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
