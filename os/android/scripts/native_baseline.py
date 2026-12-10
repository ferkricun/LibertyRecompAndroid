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
import threading
import time
from datetime import datetime, timezone

from native_baseline_metrics import (parse_thread_snapshot, summarize_guest_windows,
                                     summarize_thread_cpu)
from native_memory_pressure import (SYSTEM_COMMAND, STATUS_KEYS, kib_fields,
                                    system_memory, system_deltas, thread_start_lines)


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
    timing_reports = {"queue": [], "mixer": [], "xma": []}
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
        else:
            for kind, records in timing_reports.items():
                marker = "audio-" + kind + ":"
                if marker in line:
                    selected.append(line)
                    fields = {key: int(value) for key, value in
                              re.findall(r"(\w+)=([0-9]+)(?=\s|$)", line.split(marker, 1)[1])}
                    records.append({"epoch": stamp, **fields})
                    break
            else:
                if "audio-priority" in line or "SDL_PutAudioStreamData() failed" in line:
                    selected.append(line)
    total = sum(r["total_blocks"] for r in reports)
    silent = sum(r["silent_blocks"] for r in reports)
    return {"reports": reports, "timing_reports": timing_reports,
            "reported_silent_blocks": silent if reports else None,
            "reported_total_blocks": total if reports else None,
            "reported_silence_fraction": silent / total if total else None,
            "note": "Reported ten-second windows only; boundary windows may overlap capture. "
                    "Without audio_report_health, healthy windows can be absent."}, selected


def layer_name(line):
    line = line.strip()
    # One UI exposes RequestedLayerState{<name>#<id> parentId=...}.
    # --latency expects the name, not the serialized layer state.
    if line.startswith("RequestedLayerState{"):
        line = line[len("RequestedLayerState{"):]
        line = re.split(r"\s+(?:parentId|relativeParentId|z)=", line, maxsplit=1)[0]
        line = line.rstrip("}")
    return line


def candidate_layers(raw, package):
    names = (layer_name(line) for line in raw.splitlines())
    return list(dict.fromkeys(name for name in names
                             if package + "/" in name and "surfaceview" in name.lower()
                             and not name.lower().startswith("background for")))


def summarize_engine(raw, start_epoch, end_epoch):
    """Renderer stage timing; never represent this as actual display FPS."""
    frames = {}
    frame_log_epochs = {}
    for line in raw.splitlines():
        if "frame-timeline:" not in line:
            continue
        try:
            stamp = float(line.split(maxsplit=1)[0])
        except (IndexError, ValueError):
            continue
        if not start_epoch <= stamp <= end_epoch:
            continue
        for item in line.split("frame-timeline:", 1)[1].split():
            try:
                number, values = item.split(":")
                guest, worker, handoff, recorder, submit, publish = map(int, values.split(","))
                number = int(number)
            except ValueError:
                continue
            if number > 0 and guest > 0:
                frames[number] = (guest, worker, handoff, recorder, submit, publish)
                frame_log_epochs[number] = stamp
    ordered = sorted(frames.items())
    intervals = []
    for (n0, f0), (n1, f1) in zip(ordered, ordered[1:]):
        if n1 == n0 + 1 and f1[0] > f0[0]:
            intervals.append((f1[0] - f0[0]) / 1e6)
    stages = {"guest_to_worker": [], "worker_to_handoff": [],
              "handoff_to_recorder": [], "recording": [], "submit_to_publish": []}
    for _, (_, *offsets) in ordered:
        for key, a, b in zip(stages, [0] + offsets[:-1], offsets):
            if 0 <= a <= b:
                stages[key].append((b - a) / 1000)
    def stats(values):
        if not values:
            return None
        values = sorted(values)
        return {"samples": len(values), "median_ms": statistics.median(values),
                "p95_ms": values[math.ceil(.95 * len(values)) - 1]}
    return {"frames_logged": len(frames), "guest_interval": stats(intervals),
            "guest_fps_estimate": 1000 / statistics.mean(intervals) if intervals else None,
            "guest_windows": summarize_guest_windows(ordered),
            "first_retained_frame_log_epoch": min(frame_log_epochs.values(), default=None),
            "last_retained_frame_log_epoch": max(frame_log_epochs.values(), default=None),
            "stages": {key: stats(values) for key, values in stages.items()},
            "note": "Guest frame cadence, not actual display FPS. Stage durations are elapsed, "
                    "not exclusive CPU or GPU time; instrumentation can affect performance."}


def select_layer(candidates, read_latency, sleep=time.sleep):
    """Only choose a unique layer whose valid presentation timestamps advance."""
    before = {layer: parse_latency(read_latency(layer)) for layer in candidates}
    sleep(.6)
    active = []
    for layer in candidates:
        after = parse_latency(read_latency(layer))
        if after and (not before[layer] or max(after) > max(before[layer])):
            active.append(layer)
    if len(active) != 1:
        raise ValueError("Expected one advancing game surface; candidates: "
                         + repr(candidates) + "; active: " + repr(active))
    return active[0]


def parse_process_cpu_stat(raw, expected_pid):
    """Read process-wide counters; don't assume a command name has no spaces."""
    try:
        left, right = raw.index("("), raw.rindex(")")
        if int(raw[:left].strip()) != expected_pid or right <= left:
            return None
        fields = raw[right + 1:].split()
        # Field 3 starts after comm; starttime is field 22.
        return (int(fields[19]), int(fields[11]) + int(fields[12]),
                int(fields[7]), int(fields[9]))
    except (IndexError, ValueError):
        return None


def summarize_process_cpu(before, after, elapsed, tick_hz, guest_fps=None):
    if before is None or after is None or elapsed <= 0 or before[0] != after[0]:
        return {"note": "Process counters unavailable or process identity changed"}
    ticks, minor, major = (after[i] - before[i] for i in range(1, 4))
    if min(ticks, minor, major) < 0:
        return {"note": "Process counters moved backwards"}
    result = {"window_seconds": elapsed, "cpu_ticks": ticks,
              "minor_faults": minor, "major_faults": major,
              "minor_faults_per_second": minor / elapsed}
    if tick_hz and tick_hz > 0:
        cpu_seconds = ticks / tick_hz
        rate = cpu_seconds / elapsed
        result.update(cpu_seconds=cpu_seconds, cpu_seconds_per_wall_second=rate)
        if guest_fps is not None and guest_fps > 0:
            result["cpu_ms_per_guest_frame_estimate"] = rate * 1000 / guest_fps
    else:
        result["cpu_note"] = "CLK_TCK unavailable; no guessed CPU seconds"
    result["note"] = ("Process-wide CPU time across all cores; not energy, GPU time or "
                      "critical-path duration. Per-guest-frame estimate uses separately "
                      "logged engine cadence, with approximate window alignment.")
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--serial", default=os.environ.get("SERIAL"))
    parser.add_argument("--adb", default="adb")
    parser.add_argument("--package", default="com.libertyrecomp")
    parser.add_argument("--layer", help="Exact SurfaceFlinger layer name, if autodetection fails")
    parser.add_argument("--no-surface", action="store_true",
                        help="Collect audio, CPU, thermal and optional engine timeline without SurfaceFlinger")
    parser.add_argument("--seconds", type=int, default=60)
    parser.add_argument("--thermal-interval", type=int, default=0,
                        help="Optional thermal/clock sampling interval in seconds (0 disables)")
    parser.add_argument("--thread-cpu", action="store_true",
                        help="Optional per-thread CPU snapshots at capture endpoints and thermal samples")
    parser.add_argument("--memory-pressure", action="store_true",
                        help="Capture process residency, system swap/reclaim/PSI and guest thread-start logs")
    parser.add_argument("--apk-provenance", type=Path,
                        help="Optional build APK sidecar; verify installed single-APK SHA-256 before capture")
    parser.add_argument("--scene", required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    if not 5 <= args.seconds <= 3600:
        parser.error("--seconds must be between 5 and 3600")
    if args.thermal_interval and not 10 <= args.thermal_interval <= 300:
        parser.error("--thermal-interval must be 0 or 10-300")
    command = [args.adb] + (["-s", args.serial] if args.serial else [])

    def adb(*argv):
        return subprocess.run(command + list(argv), check=True, capture_output=True,
                              text=True, timeout=20).stdout

    def optional(*argv):
        try:
            return adb(*argv)
        except (subprocess.SubprocessError, OSError) as exc:
            return "UNAVAILABLE: " + str(exc) + "\n"

    import shlex
    layers = "" if args.no_surface else adb("shell", "dumpsys", "SurfaceFlinger", "--list")
    process = args.package + ":game"
    pid = adb("shell", "pidof", process).strip()
    if not pid.isdecimal():
        raise SystemExit("Expected one running game process")
    def read_latency(name):
        return adb("shell", "dumpsys SurfaceFlinger --latency " + shlex.quote(name))

    matches = candidate_layers(layers, args.package)
    layer = None
    surface_error = None
    if not args.no_surface:
        try:
            if args.layer:
                wanted = layer_name(args.layer)
                if wanted not in [layer_name(s) for s in layers.splitlines()]:
                    raise ValueError("Requested layer not present")
                layer = select_layer([wanted], read_latency)
            else:
                layer = select_layer(matches, read_latency)
        except (ValueError, subprocess.SubprocessError) as exc:
            surface_error = str(exc)
            print("Surface FPS unavailable; continuing CPU/audio/thermal capture: " + surface_error)
    else:
        surface_error = "Surface capture explicitly disabled"
    args.out.mkdir(parents=True, exist_ok=False)
    (args.out / "surface-layers.txt").write_text("\n".join(
        line for line in layers.splitlines() if args.package in line) + "\n")

    def snapshot(name):
        for key, argv in {
            "meminfo": ("shell", "dumpsys", "meminfo", pid),
            "thermal": ("shell", "dumpsys", "thermalservice"),
            "cpuinfo": ("shell", "dumpsys", "cpuinfo"),
            "threads": ("shell", "top", "-H", "-b", "-n", "1", "-p", pid),
            "gpu-busy": ("shell", "cat", "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage"),
            "audioflinger": ("shell", "dumpsys", "media.audio_flinger"),
            "clocks": ("shell", "for p in /sys/devices/system/cpu/cpufreq/policy*; do "
                       "echo $p; cat $p/scaling_cur_freq $p/scaling_max_freq $p/cpuinfo_max_freq; done; "
                       "cat /sys/class/kgsl/kgsl-3d0/gpuclk"),
            "battery": ("shell", "dumpsys", "battery"),
        }.items():
            (args.out / (name + "-" + key + ".txt")).write_text(optional(*argv))

    def latency():
        return read_latency(layer)

    meta = {
        "scene": args.scene, "requested_seconds": args.seconds,
        "started_utc": datetime.now(timezone.utc).isoformat(),
        "device": optional("shell", "getprop", "ro.product.model").strip(),
        "android": optional("shell", "getprop", "ro.build.version.release").strip(),
        "pid": pid, "layer": layer,
        "thermal_interval_seconds": args.thermal_interval,
        "thread_cpu_enabled": args.thread_cpu,
        "memory_pressure_enabled": args.memory_pressure,
    }
    # Record the requested launch flags, not a claim about effective runtime state.
    raw_args = optional("shell", "cat", "/sdcard/Android/data/" + args.package + "/files/args.txt")
    tracked = ("--android_perf_hint", "--android_thermal_guard",
               "--gta4_native_mutex_spin_attempts", "--gta4_thread_pinning",
               "--gta4_native_dedupe_index_bindings", "--gta4_native_recycle_texture_payload",
               "--gta4_native_audio_ramped_mix", "--gta4_native_audio_filter",
               "--gta4_android_guest_mixer_priority",
               "--gta4_native_frame_timeline", "--gta4_android_adaptive",
               "--gta4_fps_guard", "--gta4_draw_distance",
               "--gta4_native_texture_memory_limit_mb", "--gta4_native_texture_budget_poll_frames",
               "--gta4_native_trim_idle_images_on_pressure",
               "--gta4_native_trim_idle_command_slabs", "--gta4_native_command_pool_stats",
               "--gta4_native_texture_mip_drop")
    meta["requested_experiment_flags"] = (
        None if raw_args.startswith("UNAVAILABLE:") else
        [line for line in raw_args.splitlines() if line.strip().startswith(tracked)])
    if args.apk_provenance:
        from native_build_provenance import (
            match_apk_record, parse_apk_sha256, parse_installed_apk_paths,
        )
        installed = parse_installed_apk_paths(optional("shell", "pm", "path", args.package))
        installed_sha = parse_apk_sha256(optional("shell", "sha256sum " + shlex.quote(installed))) if installed else None
        try:
            record = json.loads(args.apk_provenance.read_text(encoding="utf-8"))
            matched = match_apk_record(record, installed_sha)
        except (OSError, ValueError):
            matched = None
        meta["installed_apk_sha256"] = installed_sha
        meta["native_build_provenance"] = matched
        meta["apk_provenance_status"] = "matched" if matched is not None else "unverified"
        if matched is None:
            print("WARNING: APK provenance unavailable or mismatched; no build options attributed")
    (args.out / "metadata.json").write_text(json.dumps(meta, indent=2) + "\n")
    def memory_snapshot():
        begin = time.monotonic()
        raw_system = optional("shell", SYSTEM_COMMAND)
        system_time = (begin + time.monotonic()) / 2
        begin = time.monotonic()
        raw_status = optional("shell", "run-as " + shlex.quote(args.package) +
                              " cat /proc/" + pid + "/status")
        status_time = (begin + time.monotonic()) / 2
        return {"system": system_memory(raw_system), "process_status_kib": kib_fields(raw_status, STATUS_KEYS),
                "raw_system": raw_system, "raw_status": raw_status}, system_time, status_time

    def memory_endpoint(name):
        sample, _, _ = memory_snapshot()
        (args.out / (name + "-memory-pressure.json")).write_text(json.dumps(sample, indent=2) + "\n")
        raw_rollup = optional("shell", "run-as " + shlex.quote(args.package) +
                              " cat /proc/" + pid + "/smaps_rollup")
        (args.out / (name + "-smaps-rollup.txt")).write_text(raw_rollup)
        return sample

    def save_thread_starts(name, raw=None):
        if raw is None:
            raw = optional("logcat", "-d", "-v", "epoch", "--pid=" + pid, "-s", "LibertyRecomp:W")
        records = thread_start_lines(raw)
        note = raw if raw.startswith("UNAVAILABLE:") else "\n".join(records) + "\n"
        (args.out / (name + "-thread-starts.txt")).write_text(note)

    if args.memory_pressure:
        save_thread_starts("before")
    snapshot("before")
    memory_before = memory_endpoint("before") if args.memory_pressure else None
    audio_start = optional("shell", "date", "+%s").strip()
    tick_raw = optional("shell", "getconf", "CLK_TCK").strip()
    tick_hz = int(tick_raw) if tick_raw.isdecimal() and int(tick_raw) > 0 else None

    def process_cpu_snapshot():
        begin = time.monotonic()
        raw = optional("shell", "run-as " + shlex.quote(args.package) +
                       " cat /proc/" + pid + "/stat")
        end = time.monotonic()
        return (begin + end) / 2, parse_process_cpu_stat(raw, int(pid))

    def thread_cpu_snapshot():
        # One shell walk, using builtins rather than spawning cat for every TID.
        # Record process identity on both sides; a missing task is not a zero.
        script = (
            f"if ! IFS= read -r line < /proc/{pid}/stat; then exit 1; fi; "
            "printf 'PROCESS_BEGIN %s\\n' \"$line\"; "
            f"for f in /proc/{pid}/task/*/stat; do "
            "if IFS= read -r line 2>/dev/null < \"$f\"; then "
            "printf '%s\\n' \"$line\"; else printf 'TASK_UNAVAILABLE\\n'; fi; done; "
            f"if ! IFS= read -r line < /proc/{pid}/stat; then exit 1; fi; "
            "printf 'PROCESS_END %s\\n' \"$line\""
        )
        begin = time.monotonic()
        raw = optional("shell", "run-as " + shlex.quote(args.package) +
                       " sh -c " + shlex.quote(script))
        end = time.monotonic()
        return (begin + end) / 2, parse_thread_snapshot(raw, int(pid))

    initial = parse_latency(latency()) if layer else set()
    if layer and not initial:
        surface_error = "SurfaceFlinger returned no valid initial presentations"
        layer = None
    boundary = max(initial) if initial else 0
    frames = set()
    thread_start, thread_before = thread_cpu_snapshot() if args.thread_cpu else (None, None)
    cpu_start, cpu_before = process_cpu_snapshot()
    start = time.monotonic()
    last_poll = start
    max_gap = 0.0
    stop_thermal = threading.Event()

    def sample_thermal():
        # Separate from the display poll so dumpsys cannot directly extend
        # the surface polling interval. Raw errors are retained, not zeroed.
        script = (
            "echo DEVICE_EPOCH; date +%s; "
            "echo THERMAL; dumpsys thermalservice; "
            "echo CPU_CLOCKS_KHZ; "
            "for p in /sys/devices/system/cpu/cpufreq/policy*; do "
            "echo \"$p\"; for f in scaling_cur_freq scaling_max_freq cpuinfo_max_freq; do "
            "printf '%s ' \"$f\"; cat \"$p/$f\" 2>&1; done; done; "
            "echo GPU_CLOCK_HZ; cat /sys/class/kgsl/kgsl-3d0/gpuclk 2>&1; "
            "echo GPU_MAX_CLOCK_HZ; cat /sys/class/kgsl/kgsl-3d0/max_gpuclk 2>&1; "
            "echo BATTERY; dumpsys battery"
        )
        previous_time, previous_cpu = cpu_start, cpu_before
        previous_thread_time, previous_threads = thread_start, thread_before
        previous_system = None
        previous_system_time = None
        with (args.out / "thermal-series.jsonl").open("w") as series:
            while not stop_thermal.is_set():
                begin = time.monotonic()
                raw = optional("shell", script)
                cpu_time, cpu = process_cpu_snapshot()
                sample = {
                    "host_elapsed_start_s": round(begin - start, 3),
                    "host_elapsed_end_s": round(time.monotonic() - start, 3),
                    "raw": raw,
                    "process_cpu_elapsed_s": round(cpu_time - start, 3),
                    "process_cpu_since_previous": summarize_process_cpu(
                        previous_cpu, cpu, cpu_time - previous_time, tick_hz),
                }
                if args.thread_cpu:
                    thread_time, threads = thread_cpu_snapshot()
                    sample["thread_cpu_elapsed_s"] = round(thread_time - start, 3)
                    sample["thread_cpu_since_previous"] = summarize_thread_cpu(
                        previous_threads, threads, thread_time - previous_thread_time, tick_hz)
                    sample["host_elapsed_end_s"] = round(time.monotonic() - start, 3)
                    previous_thread_time, previous_threads = thread_time, threads
                if args.memory_pressure:
                    memory, system_time, status_time = memory_snapshot()
                    memory["system_elapsed_s"] = round(system_time - start, 3)
                    memory["process_status_elapsed_s"] = round(status_time - start, 3)
                    memory["system_delta"] = system_deltas(previous_system, memory["system"])
                    memory["system_window_seconds"] = (None if previous_system_time is None else
                                                        system_time - previous_system_time)
                    previous_system, previous_system_time = memory["system"], system_time
                    sample["memory_pressure"] = memory
                    sample["host_elapsed_end_s"] = round(time.monotonic() - start, 3)
                previous_time, previous_cpu = cpu_time, cpu
                series.write(json.dumps(sample) + "\n")
                series.flush()
                if stop_thermal.wait(args.thermal_interval):
                    break

    thermal_thread = None
    if args.thermal_interval:
        thermal_thread = threading.Thread(target=sample_thermal, name="thermal-sampler")
        thermal_thread.start()
    try:
        with (args.out / "surface-latency.txt").open("w") as log:
            while time.monotonic() - start < args.seconds:
                time.sleep(min(.5, max(0.0, args.seconds - (time.monotonic() - start))))
                raw = latency() if layer else ""
                now = time.monotonic()
                max_gap = max(max_gap, now - last_poll)
                last_poll = now
                if layer:
                    log.write("# elapsed_s %.3f\n%s\n" % (now - start, raw))
                    frames.update(t for t in parse_latency(raw) if t > boundary)
        audio_end = optional("shell", "date", "+%s").strip()
        cpu_end, cpu_after = process_cpu_snapshot()
        thread_end, thread_after = thread_cpu_snapshot() if args.thread_cpu else (None, None)
    finally:
        stop_thermal.set()
        if thermal_thread is not None:
            thermal_thread.join()
    snapshot("after")
    memory_after = memory_endpoint("after") if args.memory_pressure else None
    if args.memory_pressure:
        save_thread_starts("after")
    final_pid = adb("shell", "pidof", process).strip()
    if final_pid != pid:
        raise SystemExit("Game process changed during measurement; results invalid")
    summary = summarize(frames) if len(frames) >= 3 else {
        "fps": None, "surface_error": surface_error or "Not enough presented frames"}
    # Device clock boundaries (one-second precision); no log clearing.
    if audio_start.isdecimal() and audio_end.isdecimal() and int(audio_end) >= int(audio_start):
        summary["device_capture_epoch_bounds_inclusive"] = [int(audio_start), int(audio_end) + 1]
        audio_raw = optional("logcat", "-d", "-v", "epoch", "--pid=" + pid)
        if not audio_raw.startswith("UNAVAILABLE:"):
            summary["audio"], audio_lines = summarize_audio(
                audio_raw, int(audio_start), int(audio_end) + 1)
            (args.out / "audio-health.txt").write_text("\n".join(audio_lines) + "\n")
            summary["engine"] = summarize_engine(audio_raw, int(audio_start), int(audio_end) + 1)
            # Keep the hint session and gate status alongside temperature samples.
            power_lines = []
            command_pool_lines = []
            for line in audio_raw.splitlines():
                is_pool = "LibertyRecomp: command-pool:" in line
                if not is_pool and "power:" not in line and "thermal-guard:" not in line and "thread-pinning:" not in line:
                    continue
                try:
                    stamp = float(line.split(maxsplit=1)[0])
                except (IndexError, ValueError):
                    continue
                if int(audio_start) <= stamp <= int(audio_end) + 1:
                    if is_pool:
                        command_pool_lines.append(line)
                    else:
                        power_lines.append(line)
            (args.out / "power-policy.txt").write_text("\n".join(power_lines) + "\n")
            (args.out / "command-pool.txt").write_text("\n".join(command_pool_lines) + "\n")
            (args.out / "texture-mip-drop.txt").write_text("\n".join(
                line for line in audio_raw.splitlines() if "gta4-native-mip-drop:" in line) + "\n")
            (args.out / "engine-timeline.txt").write_text("\n".join(
                line for line in audio_raw.splitlines() if "frame-timeline:" in line) + "\n")
        else:
            summary["audio"] = {"note": "logcat unavailable"}
    else:
        summary["audio"] = {"note": "device clock unavailable or changed"}
    summary["process_cpu"] = summarize_process_cpu(
        cpu_before, cpu_after, cpu_end - cpu_start, tick_hz,
        summary.get("engine", {}).get("guest_fps_estimate"))
    if args.thread_cpu:
        summary["thread_cpu"] = summarize_thread_cpu(
            thread_before, thread_after, thread_end - thread_start, tick_hz)
    if args.memory_pressure:
        summary["memory_pressure"] = {
            "before": {k: memory_before[k] for k in ("system", "process_status_kib")},
            "after": {k: memory_after[k] for k in ("system", "process_status_kib")},
            "system_endpoint_delta": system_deltas(memory_before["system"], memory_after["system"]),
            "note": ("System swap/reclaim/PSI counters include every process, not just the game. "
                     "Endpoint readings bracket the capture plus diagnostic overhead. "
                     "Missing fields are unavailable, not zero. Match thread-start records "
                     "to PID/TID and lifetime; startup lines may have rotated out of logcat."),
        }
    summary["max_poll_gap_s"] = max_gap
    summary["host_sampling_seconds"] = last_poll - start
    summary["quality_warning"] = (
        "Polling gap exceeds 1 second; SurfaceFlinger history may have wrapped."
        if layer and max_gap > 1 else None)
    (args.out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary, indent=2))


if __name__ == "__main__":
    main()
