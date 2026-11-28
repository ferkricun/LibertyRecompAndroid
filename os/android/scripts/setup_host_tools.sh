#!/bin/bash
set -euo pipefail
. "$(dirname "$0")/env.sh"
DEST="$REPO/out/host-tools"
mkdir -p "$DEST"
cd "$DEST"
# SHA-256 from the upstream GitHub release asset metadata.
case "$ANDROID_HOST_TAG" in
  linux-x86_64)
    dxc=linux_dxc_2026_09_28.x86_x64.tar.gz
    dxc_hash=96faadc7f5c282d2ffda49804beb4c3ee38127bc252b723234e3c5cdf7aa39a1
    glslang=glslang-16.6.0-linux-x86_64-release.tar.gz
    glslang_hash=2c34071f56ecf39d16233294d3739cf43f981fd39080f2fd9dccb782101191ce ;;
  windows-x86_64)
    dxc=dxc_2026_09_29.zip
    dxc_hash=ad31b1fc8443175d204f77a611fdb3ef2ec42759bdc2f1167368de24a4a7e7f1
    glslang=glslang-16.6.0-windows-x86_64-release.zip
    glslang_hash=82bf434e69b9bb4829de7e2b4bc2c5e7a7861e53d66cf75e5cc70f5f694a8d9b ;;
  *) echo "Unsupported host: $ANDROID_HOST_TAG" >&2; exit 1 ;;
esac
download() {
  local url="$1" file="$2" digest="$3"
  if [ ! -f "$file" ]; then
    curl --proto '=https' --tlsv1.2 -fsSL -o "$file.part" "$url"
    printf '%s  %s\n' "$digest" "$file.part" | sha256sum -c -
    mv "$file.part" "$file"
  fi
  printf '%s  %s\n' "$digest" "$file" | sha256sum -c -
}
download "https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.9.2609/$dxc" "$dxc" "$dxc_hash"
download "https://github.com/KhronosGroup/glslang/releases/download/16.6.0/$glslang" "$glslang" "$glslang_hash"
rm -rf dxc glslang
mkdir dxc glslang
if [ "$ANDROID_HOST_TAG" = linux-x86_64 ]; then
  tar -xzf "$dxc" -C dxc --no-same-owner
  tar -xzf "$glslang" -C glslang --no-same-owner
  [ -x glslang/bin/glslangValidator ] || ln -s glslang glslang/bin/glslangValidator
  dxc/bin/dxc --version
  glslang/bin/glslangValidator --version
else
  powershell -NoProfile -Command "Expand-Archive -Force '$dxc' dxc"
  unzip -q -o "$glslang" -d glslang
  cp glslang/bin/glslang.exe glslang/bin/glslangValidator.exe
  dxc/bin/x64/dxc.exe --version
  glslang/bin/glslangValidator.exe --version
fi
