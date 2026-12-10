#!/bin/bash
# Package the staged native libraries and resources into an APK.
# usage: build_apk.sh [debug|release]   (default debug)
set -euo pipefail
. "$(dirname "$0")/env.sh"
VARIANT="${1:-debug}"
case "$VARIANT" in debug|release) ;; *) echo "Invalid variant" >&2; exit 1 ;; esac
TASK="assemble$(tr '[:lower:]' '[:upper:]' <<< "${VARIANT:0:1}")${VARIANT:1}"

python "$APP_DIR/scripts/native_bundle.py" verify

cat > "$APP_DIR/local.properties" <<EOF
sdk.dir=$(winpath "$ANDROID_HOME")
EOF

cd "$APP_DIR"
./gradlew --no-daemon "$TASK"
python "$APP_DIR/scripts/native_bundle.py" record-apk "$APP_DIR/app/build/outputs/apk/$VARIANT/app-$VARIANT.apk"
ls -la "$APP_DIR/app/build/outputs/apk/$VARIANT/"
