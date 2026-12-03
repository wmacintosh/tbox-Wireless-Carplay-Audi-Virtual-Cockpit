# AutoKit pass-through observer (v0.2)

Uses official Zygisk API v4 header from topjohnwu/zygisk-module-sample commit
7bb941ac8edfcffd1d23761e401c45ca95409dc1, with its original license.

Requires Magisk with Zygisk API v4 support (Magisk 26+) and Zygisk enabled.
Build with ANDROID_NDK_HOME set, then bash scripts/build_zygisk_probe.sh.

The module selects only the 32-bit main com.suding.speedplay process.
Other processes unload it immediately. It remains loaded in the selected
process and watches for the APK's libSdCarplay.so and libAirPlay.so.
For 90 seconds it searches their ARM32 PLT relocation slots for five known
screen functions. It replaces these slots with logging wrappers that forward
every argument and preserve return values; the original function retains
completion-callback ownership. Original page protections are restored.
It changes no USB/ADB settings and does not enable Virtual Cockpit video.
No video payload, key material, or location data is logged.

Build and host tests cannot prove safety on the device. Disable this module
and restart if normal CarPlay becomes unstable. Do not enable the old VC module.

Install build/tbox_autokit_observer_v02.zip from Magisk Modules, keeping the old
tbox_audi_vc_carplay module disabled. Restart Android, then open AutoKit.
Read the result with adb logcat -d -s TBOX_PROBE:I TBOX_DIAG:I '*:S'.

If needed, disable the probe by creating:
/data/adb/modules/tbox_autokit_probe/disable
Then restart Android. Its id differs from the old VC module.
