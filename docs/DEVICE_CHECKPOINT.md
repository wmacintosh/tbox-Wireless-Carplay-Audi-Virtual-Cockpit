# Device checkpoint — 2026-12-02

## Working baseline

The v0.2 Zygisk observer is installed and regular wireless CarPlay works.
All five observer slots reported `protection_restored=1`. The app is labeled
AutoKit but runs as `com.suding.speedplay`, with ARM32 native libraries.
The observer does not inject streams or modify encryption. The old
`tbox_audi_vc_carplay` module remains disabled.

The observed main stream starts with argument 110. Advertisement arguments
were 0, 0, 1: the previous type/fps/flags labels are not verified semantics.
Use explicit stream identity rather than assuming start order identifies VC.

## Audi display metadata

Decoded from the owner's `carplay_revers_info.log` binary-plist hex dump.
MMI reports HARMAN / AUDI4930, sourceVersion 210.81.

| Display | Pixels | Maximum fps | Physical mm | UUID |
| --- | --- | --- | --- | --- |
| Main | 1024 × 480 | 30 | 188 × 88 | e5f7a68d-7b0f-4305-984b-974f677a150b |
| Instrument Cluster | 1440 × 542 | 30 | 292 × 110 | C1057E12-A0D1-4E20-B0C0-1057E12A0D10 |

Cluster type is 111. Its initial video stream has the same UUID, origin 0
and z-order 0. Three full-size view areas have safe rectangles
`(x=270,y=90,w=900,h=290)`, `(90,90,360,300)`, and `(540,90,360,300)`.
Initial URL:
`maps:/car/instrumentcluster?showETA=yes&maneuverLayout=rightAligned&showSpeedLimit=no`.
The old 1280 × 480 / 60 fps defaults do not describe this car.

## Transport and diagnostics

A working USB session puts the Tbox in host mode and enumerates the Audi
as `1a96:2018` (iAP2 NCM Accessory), behind hub `0424:2514`.
The gadget UDC path may disappear in host mode; that alone is not a failure.
MMI traffic uses IPv6 link-local addresses on usb0; preserve scope IDs.
ADB can disconnect when wireless CarPlay changes the Tbox Wi-Fi connection.
Do not interpret that alone as a device reboot.

## Encryption research in progress

System libSdBridge SHA-256:
`bd4c977956b466ce0609a96df4415d363977fced064d743445654b6ad98383d6`.
Offsets below refer only to this binary, and are research references,
not production hooks.

- Near 0x17820–0x17960, screen setup hashes salt strings and a 16-byte
  session key with SHA-512, copies the first 16 bytes into key/IV fields,
  then calls AES_CTR_Init. Salt construction and session ownership still
  require verification before implementing a second stream.
- `simGetStreamSecurityKeys` at 0x1b37c derives DataStream input/output
  encryption material. Its existing shim prototype is incompatible and
  must not be treated as the verified screen AES derivation function.
- `carplay_reverse_video_push_frame` at 0x17dd8 has AES-CTR and authenticated
  encryption branches, plus separate configuration packet handling.
  Exact packet framing must be preserved; the experimental sender has
  not been validated against it.

No second-screen success is claimed. Remaining work includes verified
screen key/session capture, advertisement timing, correct CF object
lifetimes, and end-to-end type-111 negotiation and forwarding.

## Validated build

Observer source commit: `089128055d7e18e3ff1998f1e835485d20eb3f13`.
GitHub Actions run: 47028833311; artifact: `tbox-autokit-observer-v02`.
Host observer forwarding and IPv6 scope tests passed, and the Android build
completed. Device logs confirm all five observers loaded and main CarPlay
started and stopped successfully.
