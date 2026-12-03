#!/system/bin/sh
# Keep Wi-Fi ADB listening on port 5555 without disturbing USB CarPlay during boot
setprop persist.adb.tcp.port 5555
sleep 45
if ! grep -qi ":15B3 " /proc/net/tcp /proc/net/tcp6 2>/dev/null; then
  setprop service.adb.tcp.port 5555
  stop adbd
  start adbd
fi
