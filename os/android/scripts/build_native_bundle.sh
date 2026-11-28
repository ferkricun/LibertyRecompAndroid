#!/bin/bash
# Explicit local native build; no automatic invocation from Gradle.
set -euo pipefail
. "$(dirname "$0")/env.sh"
rm -f "$REPO/out/android-native-manifest.json"
"$APP_DIR/scripts/build_driver_proxy.sh"
"$APP_DIR/scripts/build_native.sh" "$@"
python "$APP_DIR/scripts/native_bundle.py" record
