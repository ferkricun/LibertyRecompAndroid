#!/bin/bash
# Explicit PGO workflow. Never force-stop the game or change saves.
set -euo pipefail
. "$(dirname "$0")/env.sh"
DIR="$REPO/out/android-pgo"
STAMP="$DIR/record-build.txt"
SESSION="$DIR/session.txt"
PROFILE="$DIR/driving.profdata"
PROFTOOL="$NDK_BIN/llvm-profdata"
mkdir -p "$DIR"
revision() { git -C "$REPO" rev-parse HEAD; }
identity() { printf '%s\n%s\n%s\n' "$(revision)" "$NDK_VER" "$BUILD_TYPE"; "$PROFTOOL" --version; }
check_stamp() {
  [ -f "$1" ] && [ "$(cat "$1")" = "$(identity)" ] || {
    echo "PGO identity mismatch (commit, NDK or build type). Record again." >&2; exit 1;
  }
}
case "${1:-}" in
  record-build)
    rm -f "$STAMP" "$SESSION"
    LIBERTY_ANDROID_PGO=generate bash "$APP_DIR/scripts/build_native_bundle.sh" "${2:-2}"
    identity > "$STAMP"
    echo "Recording bundle ready. Build/install debug APK, then run pgo.sh reset with game stopped."
    ;;
  reset)
    check_stamp "$STAMP"
    if adbs shell pidof "$GAME_PROC" 2>/dev/null | grep -q '[0-9]'; then
      echo "Close the game before resetting profiles." >&2; exit 1
    fi
    # run-as limits writes to the debug package. Do not touch saves or game data.
    adbs shell "run-as $PKG sh -c 'mkdir -p files/pgo && rm -f files/pgo/libmain-*.profraw files/pgo/rexgpu-*.profraw files/pgo/libmain-*.profraw.tmp files/pgo/rexgpu-*.profraw.tmp'"
    identity > "$SESSION"
    rm -f "$PROFILE" "$PROFILE.identity"
    echo "Session ready. Play normally, including high-speed driving, for several minutes."
    ;;
  collect)
    check_stamp "$SESSION"
    tmp="$(mktemp -d "$DIR/collect.XXXXXX")"
    trap 'rm -rf "$tmp"' EXIT
    # Snapshot files are replaced atomically by the game. Use exec-out for binary data.
    names="$(adbs shell "run-as $PKG ls -1 files/pgo" | tr -d '\r')"
    main=(); gpu=()
    while IFS= read -r name; do
      if [[ "$name" =~ ^(libmain|rexgpu)-[0-9]+\.profraw$ ]]; then
        adbs exec-out run-as "$PKG" cat "files/pgo/$name" > "$tmp/$name"
        [ -s "$tmp/$name" ] || { echo "Empty profile: $name" >&2; exit 1; }
        if [[ "$name" == libmain-* ]]; then main+=("$tmp/$name"); else gpu+=("$tmp/$name"); fi
      fi
    done <<< "$names"
    [ "${#main[@]}" -gt 0 ] && [ "${#gpu[@]}" -gt 0 ] || {
      echo "Both libmain and rexgpu snapshots are required; check pgo logs." >&2; exit 1;
    }
    # Do not silently mix incomplete processes or count multiple cumulative
    # snapshots of the same PID. The filenames encode one latest snapshot each.
    for file in "${main[@]}"; do
      name="$(basename "$file")"
      [ -f "$tmp/rexgpu-${name#libmain-}" ] || { echo "Missing renderer profile for $name" >&2; exit 1; }
    done
    for file in "${gpu[@]}"; do
      name="$(basename "$file")"
      [ -f "$tmp/libmain-${name#rexgpu-}" ] || { echo "Missing game profile for $name" >&2; exit 1; }
    done
    args=()
    for file in "${main[@]}" "${gpu[@]}"; do args+=("$(winpath "$file")"); done
    "$PROFTOOL" merge --failure-mode=any -o "$(winpath "$tmp/driving.profdata")" "${args[@]}"
    "$PROFTOOL" show "$(winpath "$tmp/driving.profdata")"
    mv "$tmp/driving.profdata" "$PROFILE"
    identity > "$PROFILE.identity"
    echo "Merged profile: $PROFILE"
    ;;
  build)
    check_stamp "$PROFILE.identity"
    [ -s "$PROFILE" ] || { echo "Missing merged profile" >&2; exit 1; }
    LIBERTY_ANDROID_PGO="$PROFILE" bash "$APP_DIR/scripts/build_native_bundle.sh" "${2:-2}"
    echo "Optimized bundle ready. Build/install debug APK and compare with ordinary build."
    ;;
  *)
    echo "usage: pgo.sh record-build [jobs] | reset | collect | build [jobs]" >&2; exit 2
    ;;
esac
