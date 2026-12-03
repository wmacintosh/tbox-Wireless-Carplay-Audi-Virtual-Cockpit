# AutoKit APK inspection (2026-12-02)

Inspected the owner's extracted SpeedPlay_chelianyi APK (14,648,009 bytes).
Its UI is called AutoKit on the device; package is com.suding.speedplay.

libSdCarplay.so SHA-256 matches the original symbol map:
74df7279985752bfcf55f91cfbdfb9101689ac9516d7048696dd74427d11810e

Live mappings show libAirPlay, libSdCarplay, and libScreenStream in the APK's
main process, not either sd_carplay process. The stock sd-link.sh launches
sd_carplay only, and cannot by itself inject hooks into the APK process.

## Verified calling convention defects

- libAirPlay AirPlayInfoArrayAddVideoStream at 0x1f768 passes its second argument
  to CFDictionarySetValue (0x1f7b2..0x1f7bc): UUID is a CFStringRef, not a C string.
- libAirPlay at 0x11454..0x1146a calls ScreenStreamProcessData with a 64-bit
  timestamp at stack +0, another word at +8, completion at +12, and context at
  +16. libScreenStream 0x17cc..0x17d2 invokes completion(context). The old
  five-argument wrapper omitted the final two arguments on the main stream.
- APK libCoreUtils CFBinaryPlistV0CreateWithData at 0x339dc consumes bytes in r0,
  length in r1, and error output in r2; there is no allocator argument.
- APK libCoreUtils CFBinaryPlistV0CreateData at 0x339b8 calls
  CFBinaryPlistV0Create(obj, &length, error), then wraps the allocated bytes in
  CFData. The existing reverse hook declares a different, two-argument ABI.

The forward UUID and ScreenStreamProcessData declarations are corrected.
The reverse plist declarations MUST be checked against the system copy of
libCoreUtils before enabling the reverse hooks; the APK copy is not proof
of the system library's ABI. Keep recovery mode enabled until this is done.

## Remaining deployment blockers

- Need verified app-process injection (no global preload into zygote).
- Reverse library must support IPv6 link-local peers and interface scope;
  actual MMI connections use IPv6 on usb0, not IPv4.
- Stream identity currently relies on start order and is not verified.
- CoreFoundation containers created with null callbacks have object-lifetime
  hazards when appended objects are released; use the shipped CFL callbacks.
- Forward display metadata connection happens too late for advertisement;
  remove placeholder UUID fallback and fetch a verified display before use.
- Host IPC tests do not validate Android hooking or Audi stream negotiation.
