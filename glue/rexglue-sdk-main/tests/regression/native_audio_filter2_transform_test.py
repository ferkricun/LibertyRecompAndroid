#!/usr/bin/env python3
"""Test guarded FP-mode transformation, optionally against the actual TU."""
import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
TOOL = ROOT / "gta4-recomp/tools/prepare_native_audio_filter2.py"
spec = importlib.util.spec_from_file_location("filter2", TOOL)
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)


def expected(source):
    for label in m.LABELS:
        anchor = label + "\n\t// lfs f9,0(r11)\n"
        assert source.count(anchor + m.CHECK) == 1
        source = source.replace(anchor + m.CHECK, anchor)
    return source


def reject(source):
    try:
        m.transform(source)
    except ValueError:
        return
    raise AssertionError("unexpected admission")


prefix = "// previous transform\n"
tail = "\nDEFINE_REX_FUNC(next) {}\n"
body = m.START + "\n" + m.CHECK + "".join(
    label + "\n\t// lfs f9,0(r11)\n" + m.CHECK + "\ttemp.u32 = 0;\n"
    for label in m.LABELS) + "}\n"
source = prefix + body + tail
with patch.object(m, "LENGTH", len(body)), patch.object(m, "FINGERPRINT", m.fingerprint(body)):
    assert m.transform(source) == expected(source)
    reject(source.replace("temp.u32 = 0", "temp.u32 = 1", 1))
    reject(source + body)
    reject("no function")
    reject(source.replace(tail, ""))
for bad in (body.replace(m.LABELS[0], "changed"), body.replace(m.LABELS[0],
             m.LABELS[0] + "\n\t// lfs f9,0(r11)\n" + m.CHECK + m.LABELS[0])):
    with patch.object(m, "LENGTH", len(bad)), patch.object(m, "FINGERPRINT", m.fingerprint(bad)):
        reject(prefix + bad + tail)
with tempfile.TemporaryDirectory() as directory:
    src = Path(directory) / "source.cpp"
    dst = Path(directory) / "output.cpp"
    src.write_text(source, encoding="utf-8")
    subprocess.run([sys.executable, str(TOOL), str(src), "--output", str(dst)], check=True)
    assert dst.read_bytes() == src.read_bytes()
print("7 synthetic transform/guard checks and CLI fallback passed")

real = ROOT / "gta4-recomp/generated/gta4_recomp.74.cpp"
if real.is_file():
    source = real.read_text(encoding="utf-8")
    start = source.index(m.START)
    end = source.index("\nDEFINE_REX_FUNC(", start + len(m.START))
    assert m.transform(source) == source[:start] + expected(source[start:end]) + source[end:]
    # Chained transforms can add includes or edit earlier functions.
    assert m.transform(prefix + source) == prefix + m.transform(source)
    reject(source[:start] + source[start:end].replace(m.CHECK, "", 1) + source[end:])
    print("Actual TU transform, chaining and fingerprint drift passed")
else:
    print("Actual TU unavailable: only synthetic checks executed")
