#!/system/bin/sh
# Keep Wi-Fi ADB listening on port 5555 on every boot without touching USB CarPlay gadget mode
sleep 10
setprop persist.adb.tcp.port 5555
setprop service.adb.tcp.port 5555
stop adbd
start adbd
