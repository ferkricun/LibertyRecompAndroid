#!/usr/bin/env python3
"""Read-only Android gameplay baseline; no config changes, relaunch or log clearing."""
import argparse
import json
import math
import os
import re
from pathlib import Path
import statistics
import subprocess
import time
from datetime import datetime, timezone


def summarize(samples):
    t = sorted(set(samples))
    if len(t) < 3:
        raise ValueError("not enough presented frames")
    intervals = [(b - a) / 1e6 for a, b in zip(t, t[1:])]
    ordered = sorted(intervals)
    return {
        "frames_observed": len(t),
        "presentation_span_s": (t[-1] - t[0]) / 1e9,
        "fps": (len(t) - 1) * 1e9 / (t[-1] - t[0]),
        "median_frame_ms": statistics.median(intervals),
        "p95_frame_ms": ordered[math.ceil(.95 * len(ordered)) - 1],
        "max_frame_ms": ordered[-1],
        "intervals_over_33_333ms": sum(d > 1000 / 30 for d in intervals),
    }


def parse_latency(raw):
    frames = set()
    for line in raw.splitlines():
        fields = line.split()
        if len(fields) != 3:
            continue
        try:
            presented = int(fields[1])
        except ValueError:
            continue
        if 0 < presented < 2**62:
            frames.add(presented)
    return frames


AUDIO_HEALTH = re.compile(r"audio: (\d+) of (\d+) blocks were silence \(no guest frame ready\), (\d+) queued")


def summarize_audio(raw, start_epoch, end_epoch):
    """Only report observed intervals; missing warnings are not proof of zero gaps."""
    reports = []
    selected = []
    for line in raw.splitlines():
        fields = line.split(maxsplit=1)
        try:
            stamp = float(fields[0])
        except (IndexError, ValueError):
            continue
        if not start_epoch <= stamp <= end_epoch:
            continue
        match = AUDIO_HEALTH.search(line)
        if match:
            silent, total, queued = map(int, match.groups())
            reports.append({"epoch": stamp, "silent_blocks": silent,
                            "total_blocks": total, "queued_blocks": queued})
            selected.append(line)
        elif "audio-priority" in line or "SDL_PutAudioStreamData() failed" in line:
            selected.append(line)
    total = sum(r["total_blocks"] for r in reports)
    silent = sum(r["silent_blocks"] for r in reports)
    return {"reports": reports, "reported_silent_blocks": silent if reports else None,
            "reported_total_blocks": total if reports else None,
            "reported_silence_fraction": silent / total if total else None,
            "note": "Reported ten-second windows only; boundary windows may overlap capture. "
                    "Without audio_report_health, healthy windows can be absent."}, selected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", default=os.environ.get("SERIAL"))
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--package", default="com.libertyrecomp")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--scene", required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if not 5 <= args.seconds <= 3600:
        parser.error("--seconds must be between 5 and 3600")
    command = [args.adb] + (["-s", args.serial] if args.serial else [])

    def adb(*argv):
        return subprocess.run(command + list(argv), check=True, capture_output=True,
                              text=True, timeout=20).stdout

    def optional(*argv):
        try:
            return adb(*argv)
        except (subprocess.SubprocessError, OSError) as exc:
            return "UNAVAILABLE: " + str(exc) + "\n"

    layers = adb("shell", "dumpsys", "SurfaceFlinger", "--list").splitlines()
    matches = [s.strip() for s in layers if s.startswith("SurfaceView[")
               and args.package + "/" in s and "(BLAST)" in s]
    if len(matches) != 1:
        raise SystemExit("Expected one foreground game surface; found: " + repr(matches))
    layer = matches[0]
    process = args.package + ":game"
    pid = adb("shell", "pidof", process).strip()
    if not pid.isdecimal():
        raise SystemExit("Expected one running game process")
    args.out.mkdir(parents=True, exist_ok=False)

    def snapshot(name):
        for key, argv in {
            "meminfo": ("shell", "dumpsys", "meminfo", pid),
            "thermal": ("shell", "dumpsys", "thermalservice"),
            "cpuinfo": ("shell", "dumpsys", "cpuinfo"),
        }.items():
            (args.out / (name + "-" + key + ".txt")).write_text(optional(*argv))

    import shlex
    def latency():
        return adb("shell", "dumpsys SurfaceFlinger --latency " + shlex.quote(layer))

    meta = {
        "scene": args.scene, "requested_seconds": args.seconds,
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "device": optional("shell", "getprop", "ro.product.model").strip(),
        "android": optional("shell", "getprop", "ro.build.version.release").strip(),
        "pid": pid, "layer": layer,
    }
    (args.out / "metadata.json").write_text(json.dumps(meta, indent=2) + "\n")
    snapshot("before")
    audio_start = optional("shell", "date", "+%s").strip()
    initial = parse_latency(latency())
    if not initial:
        raise SystemExit("SurfaceFlinger returned no valid initial presentations")
    boundary = max(initial)
    frames = set()
    start = time.monotonic()
    last_poll = start
    max_gap = 0.0
    with (args.out / "surface-latency.txt").open("w") as log:
        while time.monotonic() - start < args.seconds:
            time.sleep(min(.5, max(0.0, args.seconds - (time.monotonic() - start))))
            raw = latency()
            now = time.monotonic()
            max_gap = max(max_gap, now - last_poll)
            last_poll = now
            log.write("# elapsed_s %.3f\n%s\n" % (now - start, raw))
            frames.update(t for t in parse_latency(raw) if t > boundary)
    audio_end = optional("shell", "date", "+%s").strip()
    snapshot("after")
    final_pid = adb("shell", "pidof", process).strip()
    if final_pid != pid:
        raise SystemExit("Game process changed during measurement; results invalid")
    summary = summarize(frames)
    # Device clock boundaries (one-second precision); no log clearing.
    if audio_start.isdecimal() and audio_end.isdecimal() and int(audio_end) >= int(audio_start):
        audio_raw = optional("logcat", "-d", "-v", "epoch", "--pid=" + pid)
        if not audio_raw.startswith("UNAVAILABLE:"):
            summary["audio"], audio_lines = summarize_audio(
                audio_raw, int(audio_start), int(audio_end) + 1)
            (args.out / "audio-health.txt").write_text("\n".join(audio_lines) + "\n")
        else:
            summary["audio"] = {"note": "logcat unavailable"}
    else:
        summary["audio"] = {"note": "device clock unavailable or changed"}
    summary["max_poll_gap_s"] = max_gap
    summary["host_sampling_seconds"] = last_poll - start
    summary["quality_warning"] = (
        "Polling gap exceeds 1 second; SurfaceFlinger history may have wrapped."
        if max_gap > 1 else None)
    (args.out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
