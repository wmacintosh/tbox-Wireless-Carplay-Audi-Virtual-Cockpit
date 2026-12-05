# AutoKit VC metadata test (v0.3)

Experimental correction for the immediate iPhone teardown observed with e2fdf5d.
The failure log shows authentication and advertisement, then teardown before
ScreenStreamStart. Disabling this module restores main video. This does not
prove which metadata field the iPhone rejected.

The previous advertisement used a minimal alternate-screen dictionary without
view areas, and omitted the matching initial display panel. This version uses
an embedded binary plist of the captured Audi VC display, with all three view
areas, safe rectangles and initial URL. The separate initial panel uses uid,
dimensions, initialVideoStreams and properties, matching the shipped
AirPlayCreateInitialDisplayPanelDict implementation at libAirPlay 0x1f824.
It appends each entry only to the corresponding array, preserving the stock
main entry and return value. Panel classification checks initialVideoStreams
(the actual native helper key), as well as videoStreams for compatibility.

The fixture is Audi-specific: injection requires reverse IPC to confirm the
UUID, 1440x542 size and 30 fps. Failed parsing or missing helpers leaves the
stock entry intact. No session key material or phone identifiers are embedded.
The existing stream-111 forwarder and reverse shim are unchanged.

Build: ANDROID_NDK_HOME=/path/to/ndk bash scripts/build_zygisk_probe.sh.
Output: build/tbox_autokit_metadata_v03.zip. Module id remains
tbox_autokit_probe; versionCode is 3. The separately installed reverse module
must already be working. This package does not install or replace that module.

Tests cover actual embedded plist decoding, matching display/panel identities,
production advertisement callbacks with mocked CF helpers, parse failure,
unexpected metadata, original error preservation, main-stream forwarding,
stream-111 forwarding, IPC, and IPv6 scope. They do not establish iPhone or
Audi acceptance. A parked-car test is still required.

Keep the installed test disabled until ready. When testing, expect logs:
`VC metadata-v03 appended display`, `VC metadata-v03 appended panel`, then
main `stream start ... arg1=110`. A type-111 start depends on iPhone negotiation.
If main CarPlay fails, create /data/adb/modules/tbox_autokit_probe/disable and
physically power-cycle the Tbox. Do not reset USB GPIOs.
