# Carlinkit TBox Architecture & Verified Symbol Map

This document records verified facts observed directly from the `CPC200-TboxPlus` (`bengal_515`, Android 13) dump.

## 1. Verified Stock Library Pins (SHA-256)

| Component | Location on TBox | SHA-256 |
| --- | --- | --- |
| `libSdBridge.so` (Reverse) | `/system/lib/` (via `sdCarplaySvc`) | `b38977146b986ed99aecf0fff8cda4ffc76e476cb39a5408fac8d2f762cfea2f` |
| `libSdCarplay.so` (System) | `/system/lib/libSdCarplay.so` | `645dced341dcccd8d46b4e61ba9653a08ef4b7ef513d1b0a8bcbd966005ee02a` |
| `libSdCarplay.so` (SpeedPlay APK) | `SpeedPlay_chelianyi.apk!/lib/armeabi-v7a/libSdCarplay.so` | `74df7279985752bfcf55f91cfbdfb9101689ac9516d7048696dd74427d11810e` |

All CarPlay binaries and shared libraries (`sdCarplaySvc`, `sd_carplay`, `libSdBridge.so`, `libSdCarplay.so`, `libAirPlay.so`, `libScreenStream.so`) are **32-bit ARM (`elf32-littlearm`, Thumb-2)**.

## 2. Reverse Side (`sdCarplaySvc` + `libSdBridge.so`)

- Launched by `/system/bin/sd-reverse.sh` (`sdCarplaySvc -c sd_msm6225`, `product_mode != 2000`, `persist.vendor.usb.config = appleSvcTemp`).
- Key `libSdBridge.so` addresses:
  - `0x1a57c..0x1a66c`: Sends `altScreenURLs` (`maps:/car/instrumentcluster/map`, `maps:/car/instrumentcluster`, `maps:/car/instrumentcluster/instructioncard`) and `uiContextURLs` to the Audi MMI.
  - `0x1ea60..0x1fb46`: Parses the Audi MMI `/info` response (`displays` array at `0x1ebd8`), currently storing only `gMainScreenUUID` (`0x1a1edc`).
  - `0x173dc..0x175c4`: Builds and sends the screen `SETUP` request (`AirplayClientSendCmdSetupScreen` at `0x18488`).
  - `0x17d90..0x17e8c`: Parses the screen `SETUP` response (`streams` array, `type`, `dataPort`).
  - `0x1b3f4`: `simGetStreamSecurityKeys` (derives per-stream `AES_CTR` keys).
  - `0x180c0`: `carplay_reverse_video_push_frame` (pushes H.264 frames to the MMI video stream).

## 3. Forward Side (`SpeedPlay_chelianyi.apk`)

- `SpeedPlay_chelianyi.apk` (`com.suding.speedplay`) + `/system/bin/sd_carplay -c xiaoqiang` (launched by `/system/bin/sd-link.sh`).
- Key `libSdCarplay.so` (APK) addresses:
  - `0x6a314`: `gSupportsAltScreen` (`.bss`, 1 byte).
  - `0x17cc4..0x18c34`: `_AirPlayHandleServerCopyProperty` — currently calls `AirPlayMainScreenDictCreate` (`0x18406`) and `AirPlayInfoArrayAddVideoStream` (`0x184c4`) for stream `110` only.
- Key `libAirPlay.so` exports:
  - `AirPlayAltScreenDictCreate`
  - `AirPlayReceiverSessionHasFeatureAltScreen`
  - `AirPlayReceiverSessionCopyAltScreenURLs`
- Key `libScreenStream.so` exports:
  - `ScreenStreamStart`
  - `ScreenStreamStop`
  - `ScreenStreamSetWidthHeight`
  - `ScreenStreamProcessData`

## 4. Deployment Strategy

- Bootloader & security state from `getprop` / `getenforce`:
  - `ro.boot.flash.locked = 0`
  - `ro.boot.vbmeta.device_state = unlocked`
  - `ro.boot.verifiedbootstate = orange`
  - `getenforce = Permissive` (no SELinux denials blocking `LD_PRELOAD` or `127.0.0.1:49111`)
  - Android 13 `init_boot` layout: `init_boot.img` (`HEADER_VER 4`, `lz4_legacy` ramdisk) is the Magisk patch target (`boot.img` has `ramdisk_size = 0`).
- Verified Audi MHI2Q Virtual Cockpit `/info` display UUID (from `carplay_revers_info.log`): `C1057E12-A0D1-4E20-B0C0-1057E12A0D10`.
- `OTA.apk` uses standard Android A/B `update_engine` (`payload.bin`), and `install_suding_so.sh` is unused by `init.rc` / `sd-reverse.sh`.
- Because the bootloader is already unlocked, a **Magisk module** (via a Magisk-patched `init_boot.img`) bind-mounts patched `libtbox_forward_shim.so`, `libtbox_reverse_shim.so`, `sd-link.sh`, and `sd-reverse.sh` without modifying `/system` or `/vendor` directly. See `docs/ROOT_AND_FLASH_GUIDE.md`.
