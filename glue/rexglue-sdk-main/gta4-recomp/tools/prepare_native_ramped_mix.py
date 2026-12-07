#!/usr/bin/env python3
"""Bypass redundant nonvolatile register synchronization at two reviewed calls."""
import argparse
from pathlib import Path
import sys

START = "DEFINE_REX_FUNC(sub_821997F8) {"
LENGTH = 22710
FINGERPRINT = 0x5f48a83c98abb406
REGS = [f"r{i}" for i in range(23, 32)] + [f"f{i}" for i in range(26, 32)]
WRAPPER = ("\t{\n" +
    "".join(f"\t\tconst auto s_{r} = ctx.{r}; ctx.{r} = {r};\n"
            for r in REGS + ["cr6", "xer"]) +
    "\t\t{ ctx.v0 = v0; ctx.v11 = v11; ctx.v12 = v12; ctx.v13 = v13; "
    "sub_82199BC8(ctx, base); v0 = ctx.v0; v11 = ctx.v11; v12 = ctx.v12; v13 = ctx.v13; }\n" +
    "".join(f"\t\t{r} = ctx.{r};\n\t\tctx.{r} = s_{r};\n" for r in REGS) +
    "\t\tctx.cr6 = s_cr6;\n\t\tctx.xer = s_xer;\n\t}")
FAST = ("\tif (::gta4::audio::TryNativeRampedMix(ctx, base, r31.u64, false)) {\n"
        "\t\tv0 = ctx.v0; v11 = ctx.v11; v12 = ctx.v12; v13 = ctx.v13;\n"
        "\t} else " + WRAPPER.lstrip())


def fingerprint(value):
    h = 14695981039346656037
    for byte in value.encode("utf-8"):
        h = ((h ^ byte) * 1099511628211) & ((1 << 64) - 1)
    return h


def transform(source):
    if source.count(START) != 1:
        raise ValueError("reviewed caller missing or ambiguous")
    start = source.index(START)
    end = source.index("\nDEFINE_REX_FUNC(", start + len(START))
    function = source[start:end]
    if len(function) != LENGTH or fingerprint(function) != FINGERPRINT:
        raise ValueError("reviewed caller fingerprint changed")
    for lr in ("0x821999E8", "0x82199B2C"):
        anchor = f"\tctx.lr = {lr};\n"
        if function.count(anchor + WRAPPER) != 1:
            raise ValueError("reviewed call wrapper changed")
        function = function.replace(anchor + WRAPPER, anchor + FAST)
    return ('#include "gta4_audio_ramped_mix_call.h"\n' +
            source[:start] + function + source[end:])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    source = args.source.read_text(encoding="utf-8")
    try:
        output = transform(source)
        print("Native audio ramped mix: two reviewed direct calls enabled")
    except ValueError as exc:
        output = source
        print(f"WARNING: native ramped mix calls disabled: {exc}; original preserved",
              file=sys.stderr)
    args.output.write_text(output, encoding="utf-8")


if __name__ == "__main__":
    main()
