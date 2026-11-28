#!/bin/bash
# Package the staged native libraries and resources into an APK.
# usage: build_apk.sh [debug|release]   (default debug)
set -euo pipefail
. "$(dirname "$0")/env.sh"
VARIANT="${1:-debug}"
TASK="assemble$(tr '[:lower:]' '[:upper:]' <<< "${VARIANT:0:1}")${VARIANT:1}"

python "$APP_DIR/scripts/native_bundle.py" verify

cat > "$APP_DIR/local.properties" <<EOF
sdk.dir=$(cygpath -m "$ANDROID_HOME" 2>/dev/null || echo "$ANDROID_HOME")
EOF

cd "$APP_DIR"
./gradlew --no-daemon "$TASK"
ls -la "$APP_DIR/app/build/outputs/apk/$VARIANT/"
