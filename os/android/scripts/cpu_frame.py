#!/usr/bin/env python3
"""Measure CPU deltas even when Samsung SurfaceFlinger has no frame timestamps."""
import os
import shlex
import subprocess
import sys
import time

from native_baseline import candidate_layers, layer_name, parse_latency, select_layer, summarize


def parse_stat(line):
    # comm may contain spaces or parentheses. Field 3 begins after the last ')'.
    left = line.index("(")
    right = line.rindex(")")
    tid = int(line[:left])
    comm = line[left + 1:right]
    fields = line[right + 1:].split()
    return tid, (int(fields[19]), comm, int(fields[11]) + int(fields[12]),
                 int(fields[7]), int(fields[9]))


def parse_tasks(raw):
    tasks = {}
    for line in raw.splitlines():
        try:
            tid, stat = parse_stat(line)
        except (ValueError, IndexError):
            continue
        tasks[tid] = stat
    return tasks


def task_deltas(before, after):
    rows = []
    for tid, (start, comm, cpu, minor, major) in after.items():
        old = before.get(tid)
        if old is None or old[0] != start:
            continue
        dc, dm, dM = cpu - old[2], minor - old[3], major - old[4]
        if min(dc, dm, dM) >= 0:
            rows.append((dc, tid, comm, dm, dM))
    return sorted(rows, reverse=True)


def vmstat(raw):
    wanted = {"pgmajfault", "pswpin", "pswpout", "pgscan_direct", "pgscan_kswapd",
              "allocstall", "allocstall_normal", "allocstall_movable"}
    result = {}
    for line in raw.splitlines():
        fields = line.split()
        if len(fields) == 2 and fields[0] in wanted and fields[1].isdigit():
            result[fields[0]] = int(fields[1])
    return result


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 10
    if not 1 <= seconds <= 600:
        raise SystemExit("seconds must be 1-600")
    pkg = os.environ.get("PKG", "com.libertyrecomp")
    serial = os.environ.get("SERIAL")
    command = ["adb"] + (["-s", serial] if serial else [])

    def adb(*args):
        return subprocess.run(command + list(args), check=True, capture_output=True,
                              text=True, timeout=20).stdout

    def optional(*args):
        try:
            return adb(*args)
        except (OSError, subprocess.SubprocessError):
            return ""

    pid = adb("shell", "pidof", pkg + ":game").strip()
    if not pid.isdecimal():
        raise SystemExit("Expected one running game process")

    def latency(name):
        return adb("shell", "dumpsys SurfaceFlinger --latency " + shlex.quote(name))

    layers = optional("shell", "dumpsys", "SurfaceFlinger", "--list")
    candidates = candidate_layers(layers, pkg)
    wanted = os.environ.get("LAYER")
    if wanted:
        candidates = [layer_name(wanted)]
    layer = None
    try:
        layer = select_layer(candidates, latency)
        print("Selected surface:", layer, flush=True)
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        print("Display FPS unavailable; measuring CPU and faults anyway:", exc, flush=True)

    def snapshot():
        script = "for t in /proc/" + pid + "/task/*; do cat \"$t/stat\" 2>/dev/null; done"
        begin = time.monotonic()
        raw = optional("shell", "run-as " + shlex.quote(pkg) + " sh -c " + shlex.quote(script))
        end = time.monotonic()
        tasks = parse_tasks(raw)
        if not tasks:
            raise SystemExit("Cannot read thread stat via run-as; use a debuggable build")
        return (begin + end) / 2, tasks

    hz_raw = optional("shell", "getconf", "CLK_TCK").strip()
    hz = int(hz_raw) if hz_raw.isdecimal() and int(hz_raw) > 0 else None
    if not hz:
        print("Device CLK_TCK unavailable; CPU reported in ticks/s, not estimated percentages")
    v0 = vmstat(optional("shell", "cat", "/proc/vmstat"))
    proc0 = parse_tasks(optional("shell", "run-as " + shlex.quote(pkg) + " cat /proc/" + pid + "/stat"))
    boundary = 0
    if layer:
        try:
            boundary = max(parse_latency(latency(layer)), default=0)
        except (OSError, subprocess.SubprocessError):
            layer = None
    t0, before = snapshot()
    frames = set()
    poll_gap = 0.0
    last_poll = t0
    while time.monotonic() - t0 < seconds:
        time.sleep(min(.5, max(0, seconds - (time.monotonic() - t0))))
        if layer:
            try:
                frames.update(t for t in parse_latency(latency(layer)) if t > boundary)
                now = time.monotonic()
                poll_gap = max(poll_gap, now - last_poll)
                last_poll = now
            except (OSError, subprocess.SubprocessError):
                layer = None
                frames.clear()
    t1, after = snapshot()
    proc1 = parse_tasks(optional("shell", "run-as " + shlex.quote(pkg) + " cat /proc/" + pid + "/stat"))
    v1 = vmstat(optional("shell", "cat", "/proc/vmstat"))
    if adb("shell", "pidof", pkg + ":game").strip() != pid or (
        int(pid) in before and int(pid) in after and before[int(pid)][0] != after[int(pid)][0]
    ):
        raise SystemExit("Game restarted; invalid measurement")
    elapsed = t1 - t0
    print(f"Window: {elapsed:.2f} s; PID: {pid}")
    frame_stats = summarize(frames) if layer and len(frames) >= 3 and poll_gap < 2 else None
    if frame_stats:
        print(f"Display FPS: {frame_stats['fps']:.2f}; p95: {frame_stats['p95_frame_ms']:.2f} ms;"
              f" max: {frame_stats['max_frame_ms']:.2f} ms; observed frames: {len(frames)}")
    else:
        print("Display FPS: unavailable (no reliable advancing presentation timestamps)")
    print("TID    Thread                     CPU       Minor faults  Major faults")
    for ticks, tid, comm, minor, major in task_deltas(before, after)[:20]:
        cpu = f"{ticks / hz / elapsed * 100:6.1f}%" if hz else f"{ticks / elapsed:6.1f}t/s"
        print(f"{tid:6} {comm:26} {cpu:>9} {minor:13} {major:13}")
    totals = task_deltas(proc0, proc1)
    if totals:
        _, _, _, minor, major = totals[0]
        print(f"Game process faults: minor={minor}, major={major}")
    else:
        print("Game process faults: unavailable")
    print("System vmstat deltas (all processes; not game-only):")
    common = sorted(v0.keys() & v1.keys())
    for key in common:
        print(f"  {key}: {v1[key] - v0[key]}")
    if not common:
        print("  unavailable")


if __name__ == "__main__":
    main()
