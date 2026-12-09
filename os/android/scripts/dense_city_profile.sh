#!/bin/bash
# One current-build CPU/transport capture in a dense city or police pursuit.
# Does not change game settings, clear logs, install, restart or compile.
# Usage: bash os/android/scripts/dense_city_profile.sh [seconds] [output-dir]
# Optional: CALLGRAPH=1 SAMPLE_HZ=400 (separate, higher-overhead attribution).
set -euo pipefail
. "$(dirname "$0")/env.sh"

seconds="${1:-45}"
case "$seconds" in ''|*[!0-9]*) echo "seconds must be 5-180" >&2; exit 2 ;; esac
if (( 10#$seconds < 5 || 10#$seconds > 180 )); then
  echo "seconds must be 5-180" >&2; exit 2
fi
seconds=$((10#$seconds))
hz="${SAMPLE_HZ:-1000}"
case "$hz" in ''|*[!0-9]*) echo "invalid SAMPLE_HZ" >&2; exit 2 ;; esac
if (( 10#$hz < 1 || 10#$hz > 2000 )); then
  echo "SAMPLE_HZ must be 1-2000" >&2; exit 2
fi
hz=$((10#$hz))
out="${2:-$REPO/out/dense-city-$(date +%Y%m%d-%H%M%S)-$$}"
mkdir -p "$out"
pid="$(adbs shell pidof "$GAME_PROC" | tr -d '\r')"
case "$pid" in ''|*[!0-9]*) echo "Expected one running $GAME_PROC process" >&2; exit 1 ;; esac
remote="/data/local/tmp/gta4-dense-city-$pid-$$.data"
capture_pid=""
cleanup() {
  if [ -n "$capture_pid" ]; then
    kill "$capture_pid" 2>/dev/null || true
    wait "$capture_pid" 2>/dev/null || true
  fi
  adbs shell rm -f "$remote" >/dev/null 2>&1 || true
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

{
  echo "Host checkout: $(git -C "$REPO" rev-parse HEAD)"
  echo "Game PID: $pid"
  echo "Duration: $seconds; sample frequency: $hz; callgraph: ${CALLGRAPH:-0}"
  adbs shell getprop ro.product.model
  adbs shell getprop ro.build.version.release
  # Checkout identity does not establish which binary is installed.
  adbs shell dumpsys package "$PKG" | grep -E 'versionName=|lastUpdateTime=' || true
  echo "Relevant launch arguments (if explicitly set):"
  adbs shell cat "$FILES/args.txt" 2>/dev/null |
    grep -Ei 'population|traffic|pedestrian|parked|shadow|reflection|adaptive_quality|fps_guard|resolution|touch_trace|frame_timeline' || true
} > "$out/context.txt"
adbs shell dumpsys thermalservice > "$out/thermal-before.txt" 2>&1 || true
adbs shell dumpsys meminfo "$pid" > "$out/memory-before.txt" 2>&1 || true

flags=()
if [ "${CALLGRAPH:-0}" = 1 ]; then flags=(--call-graph dwarf); fi
echo "Drive through heavy traffic or a pursuit now. Capturing $seconds seconds."
bash "$APP_DIR/scripts/cpu_frame.sh" "$seconds" > "$out/frame-cpu.txt" 2>&1 &
capture_pid=$!
adbs shell simpleperf record --app "$PKG" -e cpu-clock -f "$hz" \
  --duration "$seconds" "${flags[@]}" -o "$remote" 2>&1 | tee "$out/record.txt"
wait "$capture_pid" || echo "CPU/frame telemetry unavailable; see frame-cpu.txt" >&2
capture_pid=""
after="$(adbs shell pidof "$GAME_PROC" | tr -d '\r')"
if [ "$after" != "$pid" ]; then
  echo "Game restarted during capture; results are invalid" >&2; exit 1
fi
adbs shell simpleperf report -i "$remote" --sort comm,dso,symbol -n > "$out/symbols.txt"
adbs shell simpleperf report -i "$remote" --sort comm,dso -n > "$out/threads.txt"
adbs shell simpleperf report -i "$remote" --sort comm,dso,vaddr_in_file -n > "$out/addresses.txt"
if [ "${CALLGRAPH:-0}" = 1 ]; then
  adbs shell simpleperf report -i "$remote" -g > "$out/callgraph.txt" 2>&1 || true
fi
adbs shell dumpsys thermalservice > "$out/thermal-after.txt" 2>&1 || true
adbs shell dumpsys meminfo "$pid" > "$out/memory-after.txt" 2>&1 || true
adbs logcat -d --pid="$pid" 2>/dev/null |
  grep -Ei 'gta4-native.*(pipeline|frame|perf|memory)|gta4.*(fps|guard|population|thermal)' |
  tail -n 3000 > "$out/renderer-log.txt" || true
# Preserve text even on devices without SurfaceFlinger timestamps.
archive="${out%/}.tar.gz"
tar -czf "$archive" -C "$out" .
echo "Capture: $archive"
