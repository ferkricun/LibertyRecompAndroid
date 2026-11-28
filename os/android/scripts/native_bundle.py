#!/usr/bin/env python3
"""Record and verify locally built Android native artifacts; never builds code."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
APP = ROOT / "os/android/app/src/main"
STAMP = ROOT / "out/android-native-manifest.json"
REQUIRED = {"libmain.so", "libliberty_install.so", "librexruntime.so",
            "libSDL3.so", "libc++_shared.so", "libvulkan.so",
            "libmain_hook.so", "libhook_impl.so", "libc11_threads_compat.so"}

def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])

def excluded(path):
    return (path.startswith(("docs/", ".github/", "os/android/app/src/main/java/",
                             "os/android/app/src/main/res/"))
            or path.endswith(".md"))

def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()

def inputs():
    # Conservative: all tracked files except documentation, CI and app Java/UI.
    # Include actual working-tree bytes and recursively checked-out submodules.
    result = {}
    for raw in git("ls-files", "--recurse-submodules", "-z").split(b"\0"):
        if not raw:
            continue
        name = os.fsdecode(raw)
        if excluded(name):
            continue
        p = ROOT / name
        if p.is_symlink():
            result[name] = hashlib.sha256(os.fsencode(os.readlink(p))).hexdigest()
        elif p.is_file():
            result[name] = digest(p)
        else:
            raise SystemExit("Missing native input: " + name)
    return result

def outputs():
    libs = APP / "jniLibs/arm64-v8a"
    files = list(libs.glob("*.so"))
    names = {p.name for p in files}
    if not REQUIRED <= names or not any(n.startswith("librexgpu-") for n in names):
        raise SystemExit("Native libraries incomplete: " + str(REQUIRED - names))
    resources = APP / "assets/Resources"
    if not resources.is_dir():
        raise SystemExit("Native resources missing")
    files += [p for p in resources.rglob("*") if p.is_file()]
    return {str(p.relative_to(ROOT)): digest(p) for p in sorted(files)}

def toolchain():
    ndk = Path(os.environ["ANDROID_NDK"])
    bin_dir = Path(os.environ["NDK_BIN"])
    suffix = ".exe" if os.environ.get("ANDROID_HOST_TAG", "").startswith("windows") else ""
    files = [ndk / "source.properties", bin_dir / ("clang" + suffix),
             bin_dir / ("ld.lld" + suffix), bin_dir / ("llvm-strip" + suffix)]
    return {p.name: digest(p) for p in files}

def snapshot():
    return {"schema": 2, "inputs": inputs(), "outputs": outputs(),
            "toolchain": toolchain(),
            "config": {k: os.environ.get(k, default) for k, default in
                       {"NDK_VER": "29.0.14206865", "BUILD_TYPE": "RelWithDebInfo",
                        "STRIP": "0", "DIRECT_CALLS_ENABLE": "0",
                        "ANDROID_HOST_TAG": "unknown"}.items()}}

def main():
    if len(sys.argv) != 2 or sys.argv[1] not in ("record", "verify"):
        raise SystemExit("Usage: native_bundle.py record|verify")
    current = snapshot()
    if sys.argv[1] == "record":
        STAMP.parent.mkdir(parents=True, exist_ok=True)
        temp = STAMP.with_suffix(".tmp")
        temp.write_text(json.dumps(current, sort_keys=True), encoding="utf-8")
        temp.replace(STAMP)
    elif not STAMP.is_file() or json.loads(STAMP.read_text()) != current:
        raise SystemExit("Native manifest missing or stale; rebuild native libraries")
    print("Native manifest " + sys.argv[1] + " OK")

if __name__ == "__main__":
    main()
