#!/usr/bin/env bash
set -euo pipefail
ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
: "${ANDROID_NDK_HOME:?Set ANDROID_NDK_HOME to an installed Android NDK}"
cd "$ROOT_DIR/zygisk_probe"
"$ANDROID_NDK_HOME/ndk-build" NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=jni/Android.mk NDK_APPLICATION_MK=jni/Application.mk
mkdir -p module/zygisk "$ROOT_DIR/build"
cp libs/armeabi-v7a/libtbox_probe.so module/zygisk/armeabi-v7a.so
cp libs/arm64-v8a/libtbox_probe.so module/zygisk/arm64-v8a.so
cp -R "$ROOT_DIR/magisk_module/META-INF" module/
rm -f "$ROOT_DIR/build/tbox_autokit_observer_v02.zip"
(cd module && zip -r "$ROOT_DIR/build/tbox_autokit_observer_v02.zip" module.prop customize.sh zygisk META-INF)
