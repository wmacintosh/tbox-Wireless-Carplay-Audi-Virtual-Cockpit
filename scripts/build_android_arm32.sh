#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
OUT_DIR="$ROOT_DIR/build"
MOD_VENDOR_LIB_DIR="$ROOT_DIR/magisk_module/system/vendor/lib"
mkdir -p "$OUT_DIR" "$MOD_VENDOR_LIB_DIR"
rm -f "$ROOT_DIR/magisk_module/system/bin/sd-link.sh" "$ROOT_DIR/magisk_module/system/lib/libtbox_reverse_shim.so" "$ROOT_DIR/magisk_module/system/lib/libtbox_forward_shim.so"

build_with_ndk() {
  local cc="$1"
  echo "Building ARM32 Android shims with $cc..."
  "$cc" -shared -fPIC -O2 -Wall -Wextra -Werror -I"$ROOT_DIR/include" \
    "$ROOT_DIR/src/tbox_forward_shim.c" -ldl -o "$OUT_DIR/libtbox_forward_shim.so"
  "$cc" -shared -fPIC -O2 -Wall -Wextra -Werror -I"$ROOT_DIR/include" \
    "$ROOT_DIR/src/tbox_reverse_shim.c" -Wl,--no-undefined -ldl -llog -o "$OUT_DIR/libtbox_reverse_shim.so"
}

if [[ -n "${ANDROID_NDK_HOME:-}" ]]; then
  CC_BIN=$(find "$ANDROID_NDK_HOME/toolchains/llvm/prebuilt" -name "armv7a-linux-androideabi29-clang" | head -n 1)
  build_with_ndk "$CC_BIN"
else
  NDK_IMG="${TBOX_NDK_IMAGE:-ghcr.io/android-ndk/android-ndk:r26d-linux-x86_64}"
  if ! docker image inspect "$NDK_IMG" >/dev/null 2>&1; then
    NDK_IMG="mingc/android-build-box:latest"
  fi
  echo "Building ARM32 Android shims in Docker ($NDK_IMG)..."
  docker run --rm --platform linux/amd64 -v "$ROOT_DIR:/work" -w /work "$NDK_IMG" bash -lc '
    CC_BIN=$(find / -name "armv7a-linux-androideabi29-clang" 2>/dev/null | head -n 1)
    if [[ -z "$CC_BIN" ]]; then
      CC_BIN=$(find / -name "armv7a-linux-androideabi*-clang" 2>/dev/null | sort -V | tail -n 1)
    fi
    echo "Using compiler: $CC_BIN"
    "$CC_BIN" -shared -fPIC -O2 -Wall -Wextra -Werror -Iinclude src/tbox_forward_shim.c -ldl -llog -o build/libtbox_forward_shim.so
    "$CC_BIN" -shared -fPIC -O2 -Wall -Wextra -Werror -Iinclude src/tbox_reverse_shim.c -Wl,--no-undefined -ldl -llog -o build/libtbox_reverse_shim.so
  '
fi

cp "$OUT_DIR/libtbox_reverse_shim.so" "$MOD_VENDOR_LIB_DIR/libtbox_reverse_shim.so"

echo "=== Auditing ELF DT_NEEDED ==="
for so in "$OUT_DIR/libtbox_forward_shim.so" "$OUT_DIR/libtbox_reverse_shim.so"; do
  echo "--- $(basename "$so") ---"
  if command -v llvm-readelf >/dev/null 2>&1; then
    llvm-readelf -d "$so"
  elif command -v readelf >/dev/null 2>&1; then
    readelf -d "$so"
  else
    echo "No readelf available; --no-undefined enforces reverse shim linkage."
  fi
done

echo "=== Packaging Magisk module zip ==="
rm -f "$OUT_DIR/tbox_audi_vc_carplay_magisk.zip"
(cd "$ROOT_DIR/magisk_module" && zip -r "$OUT_DIR/tbox_audi_vc_carplay_magisk.zip" .)
unzip -l "$OUT_DIR/tbox_audi_vc_carplay_magisk.zip"

