#!/usr/bin/env python3
"""Remove redundant scalar FP-mode checks in the reviewed sub_82936CE0 loops."""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_82936CE0) {"
LENGTH = 27168
FINGERPRINT = 0x0afcbe7ba01165bc
LABELS = ("loc_82936DA4:", "loc_82937010:")
CHECK = "\tctx.fpscr.disableFlushMode();\n"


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
    # The initial scalar-mode check follows the last guest call. A second
    # check dominates both loop entries. Neither loop changes FP mode or
    # calls a guest function. Preserve all arithmetic and memory accesses.
    for label in LABELS:
        anchor = label + "\n\t// lfs f9,0(r11)\n" + CHECK
        if function.count(anchor) != 1:
            raise ValueError("reviewed loop anchor changed")
        function = function.replace(anchor, label + "\n\t// lfs f9,0(r11)\n")
    return source[:start] + function + source[end:]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source)
        print("Native audio filter2: redundant scalar-mode loop checks removed")
    except ValueError as exc:
        output = source
        print(f"WARNING: native audio filter2 disabled: {exc}; input preserved", file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
