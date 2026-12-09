"""Offline, dependency-free metrics for native Android baseline captures."""
import math
import statistics


def summarize_guest_windows(ordered, window_seconds=60):
    """Guest-clock windows; missing frame pairs are never inferred as frames."""
    if window_seconds <= 0:
        raise ValueError("window_seconds must be positive")
    if not ordered:
        return {"frame_number_span": 0, "missing_frame_numbers": 0,
                "guest_span_seconds": None, "windows": []}
    origin = ordered[0][1][0]
    width = window_seconds * 1_000_000_000
    bins = {}
    invalid = 0
    missing = 0
    for (n0, f0), (n1, f1) in zip(ordered, ordered[1:]):
        if n1 != n0 + 1:
            missing += max(0, n1 - n0 - 1)
            continue
        start, end = f0[0] - origin, f1[0] - origin
        if start < 0 or end <= start:
            invalid += 1
            continue
        # Assign each complete adjacent interval by its start timestamp.
        # A long frame crossing a boundary belongs to its starting window;
        # coverage accounts for only the intersection with that window.
        index = start // width
        values, coverage = bins.setdefault(index, ([], []))
        values.append((end - start) / 1e6)
        coverage.append((start, min(end, (index + 1) * width)))
    guest_span = ordered[-1][1][0] - origin
    windows = []
    for index, (values, coverage) in sorted(bins.items()):
        values.sort()
        observed = sum(b - a for a, b in coverage) / 1e9
        duration = min(width, max(0, guest_span - index * width)) / 1e9
        windows.append({"window_start_s": index * window_seconds,
                        "window_end_s": (index + 1) * window_seconds,
                        "available_span_s": duration,
                        "observed_interval_seconds_in_window": observed,
                        "coverage_of_available_span": min(1.0, observed / duration) if duration else None,
                        "adjacent_intervals": len(values),
                        "guest_fps_estimate": 1000 / statistics.mean(values),
                        "median_ms": statistics.median(values),
                        "p95_ms": values[math.ceil(.95 * len(values)) - 1]})
    return {"frame_number_span": ordered[-1][0] - ordered[0][0] + 1,
            "missing_frame_numbers": missing,
            "nonmonotonic_adjacent_pairs": invalid,
            "guest_span_seconds": guest_span / 1e9 if guest_span >= 0 else None,
            "windows": windows,
            "note": "Windows are relative to the first retained guest frame, not capture start. "
                    "Entirely missing windows are omitted. Coverage is conservative at window "
                    "boundaries; a cross-boundary interval is assigned to its starting window. "
                    "Compare only well-covered windows and check the capture/log boundaries."}


def parse_task_stat(raw):
    """Return (tid, comm, starttime, total_cpu_ticks, minor, major), or None."""
    try:
        left, right = raw.index("("), raw.rindex(")")
        tid = int(raw[:left].strip())
        fields = raw[right + 1:].split()
        values = (int(fields[19]), int(fields[11]) + int(fields[12]),
                  int(fields[7]), int(fields[9]))
        if tid <= 0 or right <= left or min(values) < 0:
            return None
        return (tid, raw[left + 1:right], *values)
    except (IndexError, ValueError):
        return None


def parse_thread_snapshot(raw, expected_pid):
    """The process identity is read on both sides of the task walk."""
    lines = raw.splitlines()
    if len(lines) < 2 or not lines[0].startswith("PROCESS_BEGIN ") or not lines[-1].startswith("PROCESS_END "):
        return None
    first = parse_task_stat(lines[0][len("PROCESS_BEGIN "):])
    last = parse_task_stat(lines[-1][len("PROCESS_END "):])
    if first is None or last is None or first[0] != expected_pid or last[0] != expected_pid or first[2] != last[2]:
        return None
    tasks = {}
    skipped = 0
    for line in lines[1:-1]:
        task = parse_task_stat(line)
        if task is None:
            skipped += 1
            continue
        if task[0] in tasks:
            return None  # Ambiguous TID within a single walk.
        tasks[task[0]] = task
    if not tasks or expected_pid not in tasks or tasks[expected_pid][2] != first[2]:
        return None
    return {"identity": (expected_pid, first[2]), "tasks": tasks, "skipped_lines": skipped}


def summarize_thread_cpu(before, after, elapsed, tick_hz):
    """Compare only matching TID/starttime pairs; no guessed CPU from missing tasks."""
    if before is None or after is None or elapsed <= 0 or before["identity"] != after["identity"]:
        return {"note": "Thread counters unavailable or process identity changed"}
    old, new = before["tasks"], after["tasks"]
    records = []
    reused = invalid = 0
    for tid in old.keys() & new.keys():
        a, b = old[tid], new[tid]
        if a[2] != b[2]:
            reused += 1
            continue
        ticks, minor, major = (b[i] - a[i] for i in range(3, 6))
        if min(ticks, minor, major) < 0:
            invalid += 1
            continue
        row = {"tid": tid, "name": b[1], "starttime_ticks": b[2],
               "cpu_ticks": ticks, "minor_faults": minor, "major_faults": major}
        if a[1] != b[1]:
            row["previous_name"] = a[1]
        if tick_hz and tick_hz > 0:
            row["cpu_seconds"] = ticks / tick_hz
            row["cpu_seconds_per_wall_second"] = ticks / tick_hz / elapsed
        records.append(row)
    records.sort(key=lambda row: (-row["cpu_ticks"], row["tid"]))
    return {"window_seconds": elapsed, "threads_before": len(old), "threads_after": len(new),
            "matched_threads": len(records), "new_tids": len(new.keys() - old.keys()),
            "missing_tids": len(old.keys() - new.keys()), "reused_tids": reused,
            "backwards_counters": invalid, "skipped_lines_before": before["skipped_lines"],
            "skipped_lines_after": after["skipped_lines"], "threads": records,
            "note": "Approximate snapshot deltas for matched live threads only; tasks can exit "
                    "during a walk. Not process-total CPU, critical-path wall time or energy. "
                    "CPU seconds are omitted when CLK_TCK is unknown."}
