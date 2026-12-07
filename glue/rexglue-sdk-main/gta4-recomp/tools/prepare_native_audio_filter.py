#!/usr/bin/env python3
"""Build-time specialization of one reviewed generated guest function.

If any byte in the reviewed function changes, compile the untouched source.
The fingerprint is a drift detector, not a cryptographic integrity check.
The same anchors extract the unmodified loop for the host regression.
"""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_829321A0) {"
LOOP = "\tgoto loc_82932368;\nloc_82932354:"
END = "\t// lwz r11,164(r1)"
FINGERPRINT = 0x372d13329615c893
LENGTH = 56423


def fingerprint(value):
    h = 14695981039346656037
    for byte in value.encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def locate(source):
    if source.count(START) != 1:
        raise ValueError("function missing or ambiguous")
    start = source.index(START)
    end = source.index("\nDEFINE_REX_FUNC(", start + len(START))
    function = source[start:end]
    if len(function) != LENGTH or fingerprint(function) != FINGERPRINT:
        raise ValueError("reviewed function fingerprint changed")
    if function.count(LOOP) != 1 or function.count(END) != 1:
        raise ValueError("loop boundaries changed")
    loop_start = start + function.index(LOOP)
    loop_end = start + function.index(END)
    if not loop_start < loop_end:
        raise ValueError("invalid loop bounds")
    return loop_start, loop_end


def transform(source):
    start, end = locate(source)
    return ('#include "gta4_audio_filter.h"\n' +
            source[:start] +
            "\tif (::gta4::audio::TryNativeFilterBlock(ctx, base, r30.u32 != 0, r27.u32 != 0))\n"
            "\t\tgoto loc_native_filter_complete;\n" +
            source[start:end] +
            "loc_native_filter_complete:\n" + source[end:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--output", type=Path)
    mode.add_argument("--reference", type=Path)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    if args.reference:
        start, end = locate(source)
        args.reference.write_text(source[start:end], encoding="utf-8")
        return
    try:
        output = transform(source)
        print("Native audio filter: reviewed sub_829321A0 loop enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native audio filter disabled: {exc}; original source preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
