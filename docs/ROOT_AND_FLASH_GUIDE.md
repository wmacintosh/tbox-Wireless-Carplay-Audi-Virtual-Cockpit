# Carlinkit TBox (`CPC200-TboxPlus`) Root, Persistent ADB & Magisk Module Guide

Verified on `CPC200-TboxPlus` (`TBOX Ambient`, `bengal_515`, Android 13, `chelianyi-led`, `2025-05-29` / `eng.suding.20250529.171821`).

## Verified Device Facts
- **Bootloader**: Factory unlocked (`ro.boot.flash.locked=0`, `ro.boot.vbmeta.device_state=unlocked`).
- **SELinux**: `Permissive` (`getenforce`).
- **Magisk Target Partition**: `init_boot_a` / `init_boot_b` (Android boot header v4, `kernel_size=0`, `ramdisk_size=2,021,571`, `lz4_legacy`; `boot.img` has `ramdisk_size=0`).
- **Audi MHI2Q Virtual Cockpit Display UUID** (from `carplay_revers_info.log`): `C1057E12-A0D1-4E20-B0C0-1057E12A0D10`.

---

## Part 1: In the Car (Enable Persistent USB-ADB Boot Mode)
1. Connect your Mac and TBox to the same Wi-Fi/hotspot.
2. On the TBox (MMI screen): **Settings → System → Developer options → Wireless debugging → ON**.
3. Connect over ADB and enable Suding's built-in USB-ADB boot mode (`sd-reverse.sh` lines 51–69):
   ```sh
   adb connect <TBOX_IP>:<PORT>
   adb shell setprop persist.sdcarplay.reverse.disable 1
   adb shell getprop persist.sdcarplay.reverse.disable   # must print 1
   adb shell getprop ro.boot.slot_suffix                 # e.g. _b after 2025-05-29 OTA
   ```
4. Unplug the TBox and bring it to your Mac.

## Part 2: At Your Mac (Flash Magisk-Patched `init_boot`)
1. Plug the TBox into your Mac over USB-C and wait ~40 seconds for USB ADB to start.
2. Reboot to `fastboot` and flash the active `init_boot` slot (replace `_b` with `_a` if `ro.boot.slot_suffix` printed `_a`):
   ```sh
   adb devices
   adb reboot bootloader
   fastboot devices
   fastboot flash init_boot_b magisk_patched_init_boot.img
   fastboot reboot
   ```
3. Wait ~40 seconds for Android to boot back up over USB ADB, then enable persistent Wi-Fi ADB (`:5555`) and return USB to Audi CarPlay mode:
   ```sh
   adb devices
   adb shell setprop persist.adb.tcp.port 5555
   adb shell setprop persist.sdcarplay.reverse.disable 0
   adb shell getprop persist.sdcarplay.reverse.disable   # must print 0
   ```
4. Unplug the TBox from your Mac.

## Part 3: Back in the Car (Install Virtual Cockpit Magisk Module)
1. Plug the TBox into your Audi MMI with your SD card inserted.
2. Open **Magisk** — confirm it shows **Installed** (accept "Additional Setup" if prompted).
3. Go to **Modules → Install from storage** and select `tbox_audi_vc_carplay_magisk.zip`.
4. Reboot, connect your iPhone to SpeedPlay, start navigation, and switch your Audi Virtual Cockpit to the map.

## Reverting to Stock
- Disable or remove the module in **Magisk → Modules**, or flash stock `init_boot.img` back to the active `init_boot` slot via `fastboot`.
