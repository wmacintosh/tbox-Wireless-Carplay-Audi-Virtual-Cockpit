# AutoKit process-loading probe

Uses official Zygisk API v4 header from topjohnwu/zygisk-module-sample commit
7bb941ac8edfcffd1d23761e401c45ca95409dc1, with its original license.

Requires Magisk with Zygisk API v4 support (Magisk 26+) and Zygisk enabled.
Build with ANDROID_NDK_HOME set, then bash scripts/build_zygisk_probe.sh.

The module logs TBOX_PROBE only in the main com.suding.speedplay process.
It installs no hooks, changes no USB/ADB settings, and unloads after the
specialization callbacks. It does not enable Virtual Cockpit video.

Install build/tbox_autokit_probe.zip from Magisk Modules, keeping the old
tbox_audi_vc_carplay module disabled. Restart Android, then open AutoKit.
Read the result with adb logcat -d -s TBOX_PROBE:I '*:S'.

If needed, disable the probe by creating:
/data/adb/modules/tbox_autokit_probe/disable
Then restart Android. Its id differs from the old VC module.
