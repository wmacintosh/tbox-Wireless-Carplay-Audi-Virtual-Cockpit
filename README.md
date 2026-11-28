# Wireless CarPlay on the Audi Virtual Cockpit (Carlinkit TBox)

Bringing dual-screen Wireless CarPlay (**center MMI + Audi Virtual Cockpit**, `altScreen` / stream `111`) to a **Carlinkit TBox (`CPC200-TboxPlus`)** running Suding's Android CarPlay stack.

## About Me & Background

I previously built and proved out the Virtual Cockpit `altScreen` (stream `111`) mod on a Suding **AK3918AN** dongle in [wmacintosh/ak3918-Wireless-Carplay-Audi-Virtual-Cockpit](https://github.com/wmacintosh/ak3918-Wireless-Carplay-Audi-Virtual-Cockpit). While that project got Virtual Cockpit maps displaying reliably with zero crashes on my car, the AK3918AN's single-core 400 MHz ARM926EJ-S (with no hardware crypto acceleration) hit a hard CPU ceiling under dual-screen software ChaCha20 + AES-CTR + audio, resulting in choppy Virtual Cockpit video and audio stutter even at 30–50 fps.

I'm moving the effort to my **Carlinkit TBox Ambient (`CPC200-TboxPlus`)**, which runs the exact same Suding/Apple CarPlay codebase on an **8-core Qualcomm Snapdragon (`bengal`)** — giving plenty of CPU headroom for smooth dual-screen CarPlay and audio.

### My Setup
- **Car**: 2018 Audi A5 with Harman MHI2Q head unit (`MHI2Q_US_AUG22_P5087` / `MU1316`)
- **Audi-side mod**: LukaDev Virtual Cockpit wired CarPlay mod already active and verified over USB
- **TBox**: Carlinkit `CPC200-TboxPlus` (`TBOX Ambient`, `bengal_515`, `arm64-v8a` host running 32-bit `armeabi-v7a` CarPlay stack)
- **OS**: Android 13 (`TKQ1.230110.001`, `user/release-keys`, `selinux: 1`, factory-unlocked bootloader `ro.boot.flash.locked=0` / `ro.boot.vbmeta.device_state=unlocked`)
- **Stock CarPlay stack**:
  - Reverse (TBox → Audi MMI): `sdCarplaySvc` (`2025:04:28:21:35:09`) + `libSdBridge.so` + `libSdCarplay.so`
  - Forward (iPhone → TBox): `SpeedPlay_chelianyi.apk` (`com.suding.speedplay`) + `sd_carplay`

## Two-Process Architecture

Unlike the AK3918AN (where both CarPlay halves lived inside one `sdDongle` binary), the TBox splits CarPlay across two ARM32 processes:

1. **Forward Side (`SpeedPlay` / `libSdCarplay.so` + `libAirPlay.so` + `libScreenStream.so`)**:
   - Receives Wireless CarPlay from the iPhone.
   - `libAirPlay.so` already exports `AirPlayAltScreenDictCreate`, `AirPlayReceiverSessionHasFeatureAltScreen`, and `AirPlayReceiverSessionCopyAltScreenURLs`, and `libSdCarplay.so` already contains `gSupportsAltScreen` and `maps:/car/instrumentcluster/*` strings.
   - Missing link: `_AirPlayHandleServerCopyProperty` only advertises the main display (`AirPlayMainScreenDictCreate`, stream `110`) to the iPhone and does not forward stream `111` frames.
2. **Reverse Side (`sdCarplaySvc` / `libSdBridge.so`)**:
   - Emulates an iPhone over USB (`iAP2 NCM Accessory`) to the Audi MMI.
   - `libSdBridge.so` already sends `altScreenURLs` (`maps:/car/instrumentcluster/map`, `maps:/car/instrumentcluster`, `maps:/car/instrumentcluster/instructioncard`) and parses the MMI `/info` `displays` array.
   - Missing link: It only records `gMainScreenUUID` and opens stream `110` (`AirplayClientSendCmdSetupScreen`), ignoring the MMI's secondary `altScreen` display and stream `111`.

### Planned Bridge
Two lightweight ARM32 `.so` shims connected over local loopback (`127.0.0.1` / Unix socket), deployed cleanly via a Magisk module overlay (since the TBox bootloader is factory-unlocked):
- **Forward shim**: Advertises `altScreen` + stream `111` to the iPhone, triggers `showUI` + `forceKeyFrame`, and taps stream `111` H.264 NAL units from `ScreenStreamProcessData`.
- **Reverse shim**: Captures the Audi MMI's `altScreen` `displayUUID` from `/info`, appends stream `111` to `SETUP`, derives the stream-`111` `AES_CTR` key via `simGetStreamSecurityKeys`, caches/replays the initial IDR, and encrypts + streams frames from the Forward shim to the Audi MMI.

## Project Status & Roadmap

- [x] **Phase 0**: Wireless ADB / `scrcpy` (`c2.android.avc.encoder`) capture and full offline dump of TBox CarPlay binaries, APKs, and init scripts; confirmed factory-unlocked bootloader (`ro.boot.flash.locked=0`).
- [x] **Phase 1**: Offline reverse engineering & hook-point mapping (`scripts/inspect_tbox_symbols.py`, `docs/ARCHITECTURE_AND_SYMBOLS.md`).
- [ ] **Phase 2**: Forward & Reverse ARM32 hook shims + host unit/regression tests (IPC framing, stream routing, and IDR replay verified on host via `make test`).
- [ ] **Phase 3**: Magisk module packaging and live Audi MHI2Q + Virtual Cockpit validation.

## Repository Layout

- `docs/ARCHITECTURE_AND_SYMBOLS.md` — Verified stock library SHA-256 hashes, symbol addresses, and deployment strategy.
- `scripts/inspect_tbox_symbols.py` — Offline inspection and verification script for the dumped TBox libraries.

## Credits

- [OMKE](https://github.com/OMKE/wireless-carplay-virtual-cockpit) for the original wireless Virtual Cockpit research and CarPlay stream-`111` protocol analysis.
- [luka-dev](https://github.com/luka-dev) for the Audi MHI2Q Virtual Cockpit mod.
