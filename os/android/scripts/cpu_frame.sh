#!/bin/bash
# CPU time, page faults and optional presented-frame cadence.
# cpu_frame.sh [seconds] (default 10); drive during the capture to profile hitches.
set -euo pipefail
. "$(dirname "$0")/env.sh"
PYTHON="${PYTHON:-python3}"
if ! command -v "$PYTHON" >/dev/null; then PYTHON=python; fi
export MSYS_NO_PATHCONV=1
exec "$PYTHON" "$(winpath "$_scripts_dir/cpu_frame.py")" "${1:-10}"
