#!/usr/bin/env python3
"""Guarded native bulk copy for the aligned loop in a generated build copy."""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_82A11940) {"
LENGTH = 18453
FINGERPRINT = 0x1c2911ec7d01041d
ANCHOR = "\tctx.r11.s64 = 112;\nloc_82A11B58:"
REPLACEMENT = "\tctx.r11.s64 = 112;\n\t::gta4::memory::TryNativeCopyPrefix(r30.u64, r31.u64, r29.u64,\n\t    ctx.r4.u64, [&](uint32_t dst, uint32_t src, uint32_t bytes) {\n\t        std::memcpy(REX_RAW_ADDR(dst), REX_RAW_ADDR(src), bytes);\n\t    });\nloc_82A11B58:"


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
    if function.count(ANCHOR) != 1:
        raise ValueError("reviewed anchor changed")
    return ('#include <cstring>\n#include "gta4_native_copy_prefix.h"\n' +
            source[:start] + function.replace(ANCHOR, REPLACEMENT) + source[end:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source)
        print("Native memory copy: reviewed sub_82A11940 aligned loop enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native bulk copy disabled: {exc}; input preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
