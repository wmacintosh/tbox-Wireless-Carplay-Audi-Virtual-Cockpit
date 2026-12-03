# AutoKit APK inspection (2026-12-02)

Inspected the owner's extracted SpeedPlay_chelianyi APK (14,648,009 bytes).
Its UI is called AutoKit on the device; package is com.suding.speedplay.

libSdCarplay.so SHA-256 matches the original symbol map:
74df7279985752bfcf55f91cfbdfb9101689ac9516d7048696dd74427d11810e

Live mappings show libAirPlay, libSdCarplay, and libScreenStream in the APK's
main process, not either sd_carplay process. The stock sd-link.sh launches
sd_carplay only, and cannot by itself inject hooks into the APK process.

## Verified calling convention defects

- libAirPlay 0x11956..0x1195e passes three arguments to ScreenStreamStart;
  libScreenStream 0x1506..0x1528 consumes arg1 as a word and arg2 as a CFString.
  ScreenStreamStop is a void cleanup function. These signatures are corrected
  in the forward shim and the pass-through observer.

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
System libCoreUtils (469,588 bytes), SHA-256:
7f31048a8121bbbeb898c19c940c7592bc4738174ee78282891a9d011ee67352
confirms the same plist signatures at 0x187d4 and 0x1804c. Both reverse
declarations are now corrected. Keep recovery mode enabled: other blockers remain.

System libSdBridge (1,701,744 bytes), SHA-256:
bd4c977956b466ce0609a96df4415d363977fced064d743445654b6ad98383d6
differs from the original documented pin. Do not use the old offsets.
simGetStreamSecurityKeys is at 0x1b37c; its code formats a 64-bit connection ID
with DataStream-Salt, derives 32-byte DataStream-Output/Input-Encryption-Key
material, and is called via direct BL within libSdBridge (0x14f40, 0x17992).
The current shim's salt-string prototype is incompatible, and LD_PRELOAD
symbol interposition will not intercept those direct internal calls.
It is not a verified screen AES-CTR key derivation entry point.

## Remaining deployment blockers

- Need verified app-process injection (no global preload into zygote).
- Need verified screen-key derivation and pairing-session capture. The current
  simGetStreamSecurityKeys hook is incompatible with this system library;
  do not enable VC until it is replaced with a verified mechanism.
- Reverse library must support IPv6 link-local peers and interface scope;
  actual MMI connections use IPv6 on usb0, not IPv4.
- Stream identity currently relies on start order and is not verified.
- CoreFoundation containers created with null callbacks have object-lifetime
  hazards when appended objects are released; use the shipped CFL callbacks.
- Forward display metadata connection happens too late for advertisement;
  remove placeholder UUID fallback and fetch a verified display before use.
- Host IPC tests do not validate Android hooking or Audi stream negotiation.
