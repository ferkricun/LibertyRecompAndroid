#!/usr/bin/env python3
"""Read-only inventory of original GTA IV Xbox 360 resources.

Does not decompress, extract, modify or redistribute game data. Archive members
are opaque until a separately validated RPF/IMG resource parser is available.
"""
import argparse
import collections
import json
import os
from pathlib import Path, PurePosixPath
import re
import shlex
import subprocess
import tempfile

ANDROID_GAME = "/sdcard/Android/data/com.libertyrecomp/files/LibertyRecomp/game"
ARCHIVES = {".rpf", ".img"}
TEXTURE = {".xtd"}
EMBEDDED = {".xdr", ".xdd", ".xft", ".xfr", ".xhm", ".xshp"}
PROTECTED = re.compile(
    r"radar|minimap|maptile|map_tile|hud|font|frontend|front_end|"
    r"menu|phone|pause|blip|button|loading|subtitle|icon|"
    r"(?:^|[/_. -])maps?(?:[/_. -]|$)", re.I
)


def classify(path):
    suffix = PurePosixPath(path).suffix.lower()
    if suffix in ARCHIVES:
        return "opaque_archive"
    if suffix not in TEXTURE | EMBEDDED:
        return "other"
    if PROTECTED.search(path):
        return "preserve_by_name"
    if suffix in TEXTURE:
        return "dictionary_inspect"
    return "embedded_inspect"


def run_adb(prefix, *args):
    return subprocess.run([*prefix, *args], check=True, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE).stdout


def local_inventory(root):
    for base, dirs, files in os.walk(root, followlinks=False):
        dirs[:] = sorted(d for d in dirs if not (Path(base) / d).is_symlink())
        for name in sorted(files):
            p = Path(base) / name
            if p.is_symlink() or not p.is_file():
                continue
            yield p.relative_to(root).as_posix(), p.stat().st_size


def remote_inventory(prefix, root):
    cmd = "cd " + shlex.quote(root) + " && find . -type f -exec stat -c '%s %n' {} +"
    raw = run_adb(prefix, "shell", "-T", cmd).decode("utf-8", errors="strict")
    for line in raw.splitlines():
        size, sep, path = line.partition(" ")
        if not sep or not size.isdecimal() or not path.startswith("./"):
            raise ValueError("Unexpected Android stat output: " + repr(line))
        path = path[2:]
        if not path or ".." in PurePosixPath(path).parts:
            raise ValueError("Unsafe inventory path: " + repr(path))
        yield path, int(size)


def magic(header):
    # Resource versions are binary bytes, not ASCII digits. IMG uses a
    # numeric identifier; version 3 is stored in the following word.
    return {b"RSC\x05": "RSC5-le", b"\x05CSR": "RSC5-be",
            b"RSC\x07": "RSC7-le", b"\x07CSR": "RSC7-be",
            b"RPF2": "RPF2", b"2FPR": "2FPR",
            b"RPF3": "RPF3", b"3FPR": "3FPR",
            b"\x52\x2a\x4e\xa9": "IMG-le",
            b"\xa9\x4e\x2a\x52": "IMG-be"}.get(header[:4], "unknown")

def report(entries, read_header, sample_count):
    files = sorted(entries)
    counts = collections.Counter()
    sizes = collections.Counter()
    extensions = collections.defaultdict(lambda: [0, 0])
    groups = collections.defaultdict(list)
    seen = set()
    for path, size in files:
        if path in seen:
            raise ValueError("Duplicate path: " + path)
        seen.add(path)
        if size < 0:
            raise ValueError("Negative file size")
        kind = classify(path)
        counts[kind] += 1
        sizes[kind] += size
        suffix = PurePosixPath(path).suffix.lower() or "(none)"
        extensions[suffix][0] += 1
        extensions[suffix][1] += size
        if kind != "other":
            groups[kind].append({"path": path, "bytes": size})
    samples = []
    # Pick at most N items PER category, deterministic largest first.
    for kind, group in sorted(groups.items()):
        for entry in sorted(group, key=lambda e: (-e["bytes"], e["path"]))[:sample_count]:
            try:
                header = read_header(entry["path"])
                samples.append({**entry, "kind": kind, "magic": magic(header),
                                "header16_hex": header[:16].hex()})
            except (OSError, subprocess.CalledProcessError) as exc:
                samples.append({**entry, "kind": kind, "error": type(exc).__name__})
    return {"schema": 1, "scope": "loose files only; archive members not enumerated",
            "file_count": len(files), "logical_file_bytes": sum(sizes.values()),
            "categories": {k: {"count": counts[k], "bytes": sizes[k]} for k in sorted(counts)},
            "extensions": {k: {"count": v[0], "bytes": v[1]} for k, v in sorted(extensions.items())},
            "resources": dict(groups), "header_samples": samples,
            "limitations": ["Name-based protection is a conservative hint, not a verified UI classification.",
                            "Candidate files are for inspection only, not authorized for rewriting.",
                            "Sizes may include original archives plus extracted copies.",
                            "No texture dimensions or actual savings inferred from archive sizes."]}


def self_test():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        data = {"xbox360/textures/radar_tile.xtd": b"RSC\x05" + bytes(12),
                "xbox360/textures/building.xtd": b"\x05CSR" + bytes(12),
                "xbox360/models/car.xft": b"RSC\x05" + bytes(12),
                "xbox360/models/city.img": b"\x52\x2a\x4e\xa9" + bytes(12),
                "common/file.txt": b"sample"}
        for name, value in data.items():
            p = root / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(value)
        (root / "link.xtd").symlink_to(root / "common/file.txt")
        result = report(local_inventory(root), lambda p: (root / p).read_bytes()[:16], 2)
        assert result["file_count"] == 5
        assert result["categories"]["preserve_by_name"]["count"] == 1
        assert result["categories"]["dictionary_inspect"]["count"] == 1
        assert result["categories"]["opaque_archive"]["count"] == 1
        assert result["logical_file_bytes"] == sum(map(len, data.values()))
        assert {s["magic"] for s in result["header_samples"]} == {"RSC5-le", "RSC5-be", "IMG-le"}
        assert classify("xbox360/textures/HUD. XTD".replace(" ", "")) == "preserve_by_name"
        assert classify("radar.img") == "opaque_archive"
        assert magic(b"abcd") == "unknown"
    print("asset inventory self-test passed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    source = p.add_mutually_exclusive_group()
    source.add_argument("--game-dir", type=Path)
    source.add_argument("--adb", action="store_true")
    source.add_argument("--self-test", action="store_true")
    p.add_argument("--remote-dir", default=ANDROID_GAME)
    p.add_argument("--serial")
    p.add_argument("--adb-bin", default="adb")
    p.add_argument("--samples-per-category", type=int, default=8)
    p.add_argument("--out", type=Path)
    args = p.parse_args()
    if args.self_test:
        self_test()
        return
    if not args.out or not (args.adb or args.game_dir):
        p.error("choose --adb or --game-dir and specify --out")
    if not 0 <= args.samples_per_category <= 64:
        p.error("--samples-per-category must be between 0 and 64")
    if args.adb:
        prefix = [args.adb_bin] + (["-s", args.serial] if args.serial else [])
        root = args.remote_dir.rstrip("/")
        entries = remote_inventory(prefix, root)
        def read_header(path):
            return run_adb(prefix, "exec-out", "head -c 16 " + shlex.quote(root + "/" + path))
    else:
        root = args.game_dir.resolve(strict=True)
        if not root.is_dir():
            p.error("--game-dir must be a directory")
        if args.out.resolve().is_relative_to(root):
            p.error("write the inventory outside the game directory")
        entries = local_inventory(root)
        def read_header(path):
            with (root / path).open("rb") as f:
                return f.read(16)
    result = report(entries, read_header, args.samples_per_category)
    result["source"] = "adb" if args.adb else "local"
    if result["file_count"] == 0:
        raise SystemExit("No files found; verify the installed game path.")
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open("x", encoding="utf-8") as f:
        json.dump(result, f, indent=2, ensure_ascii=False)
        f.write("\n")
    print("Inventory:", args.out, "| files:", result["file_count"])
    for kind, info in result["categories"].items():
        print(f"  {kind}: {info['count']} files, {info['bytes'] / 1048576:.1f} MiB")


if __name__ == "__main__":
    main()
