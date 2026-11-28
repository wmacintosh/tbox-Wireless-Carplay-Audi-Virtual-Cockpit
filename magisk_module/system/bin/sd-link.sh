#!/system/bin/sh

#############################################
CHANNEL=xiaoqiang
EXE_PATH=/system/bin/
#############################################

export LD_LIBRARY_PATH=/data/data/com.suding.speedplay/lib
export LD_PRELOAD=/system/lib/libtbox_forward_shim.so

while true;do
	setprop persist.sys.speedplay.cp.wired.disa 1
	setprop sys.suding.speedplay.apk com.suding.speedplay
	if [ -f /data/data/com.suding.speedplay/lib/libspeedplay.so ]; then
		$EXE_PATH/sd_carplay -c $CHANNEL
	fi
	sleep 1
done
