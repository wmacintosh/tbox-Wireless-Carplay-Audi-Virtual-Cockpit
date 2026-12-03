#!/system/bin/sh

#############################################
CHANNEL=sd_msm6225
EXE_PATH=/vendor/bin/
#############################################

logcat -G 20M
qpdata_frame=`cat /sys/devices/platform/soc/soc:qpdata_driver/qpdata_frame`
setprop ro.sd.qpdata_frame "$qpdata_frame"
disable_sdcarplay=`getprop persist.sdcarplay.reverse.disable`
product_mode=`cat /sys/devices/platform/soc/soc:qpdata_driver/cp_aa`
if [ $disable_sdcarplay = "2" ];then
setprop persist.carplay.auto 0
setprop persist.vendor.usb.config "diag,serial_cdev,rmnet,dpl,qdss,adb"
settings put global carplay.car_isconnected 1
settings put global carplay.car_isconnected 1 
setprop vendor.qcom.main.start 1
echo 501  > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio501/direction
echo 1   > /sys/class/gpio/gpio501/value

echo 504  > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio504/direction
echo 0   > /sys/class/gpio/gpio504/value

sleep 1
echo "host" > /sys/devices/platform/soc/4e00000.ssusb/mode

setprop sys.usb.ffs.ready 1
setprop sys.usb.configfs 1
adb.sh

while true
do
	sleep 2
done
fi
if [ $disable_sdcarplay = "1" ];then
setprop persist.carplay.auto 0
setprop persist.vendor.usb.config "diag,serial_cdev,rmnet,dpl,qdss,adb"
settings put global carplay.car_isconnected 1
sleep 30
echo "peripheral" > /sys/devices/platform/soc/4e00000.ssusb/mode

settings put global carplay.car_isconnected 1 
setprop vendor.qcom.main.start 1
echo 501  > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio501/direction
echo 0   > /sys/class/gpio/gpio501/value
sleep 1
echo "peripheral" > /sys/devices/platform/soc/4e00000.ssusb/mode
setprop sys.usb.ffs.ready 1
setprop sys.usb.configfs 1
adb.sh

while true
do
	sleep 2
done
fi

gps=`getprop persist.local_car.gps`
if [ "$gps" ];then
    echo "no empty"
else
    echo "empty default use local gps data"
    setprop persist.local_car.gps 1
    setprop persist.origin_car.gps 0
fi
echo 494 > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio494/direction
echo 1 > /sys/class/gpio/gpio494/value

if [ $product_mode = "2000" ];then
	setprop persist.carplay.auto 2
	setprop persist.vendor.usb.config "autoReverseTemp"
	export LD_LIBRARY_PATH=/system/lib:/system/lib64:/apex/com.android.i18n/lib
	$EXE_PATH/sd_mdnsd&
	$EXE_PATH/sdAutoReverse -c $CHANNEL
else
	setprop persist.vendor.usb.config "appleSvcTemp"
	setprop persist.carplay.auto 1
	setprop sys.suding.reverse.multi.touch 1
	insmod /system/lib/modules/usb_f_sd_ptp.ko
	insmod /system/lib/modules/usb_f_sd_hid.ko
	insmod /system/lib/modules/usb_f_sd_mux.ko
	insmod /system/lib/modules/usb_f_sd_uac1.ko
	insmod /system/lib/modules/usb_f_sd_vsc.ko

	mkdir /config/usb_gadget/g1/functions/ptp_sd.usb0
	mkdir /config/usb_gadget/g1/functions/audio_sd.usb0
	mkdir /config/usb_gadget/g1/functions/hid_sd.usb0
	mkdir /config/usb_gadget/g1/functions/mux_sd.usb0
	mkdir /config/usb_gadget/g1/functions/vsc_sd.usb0
	mkdir /config/usb_gadget/g1/configs/b.2 0770
	mkdir /config/usb_gadget/g1/configs/b.2/strings/0x409 0770
	mkdir /config/usb_gadget/g1/configs/b.3 0770
	mkdir /config/usb_gadget/g1/configs/b.3/strings/0x409 0770
	mkdir /config/usb_gadget/g1/configs/b.4 0770
	mkdir /config/usb_gadget/g1/configs/b.4/strings/0x409 0770

	echo "86364000">/proc/sys/net/core/rmem_max
	echo '1' > /config/usb_gadget/g1/configs/b.1/MaxPower

	export LD_LIBRARY_PATH=/system/lib:/system/lib64:/apex/com.android.i18n/lib
	$EXE_PATH/sd_mdnsd&
	cp /vendor/bin/sdCarplaySvc /data/local/tmp/sdCarplaySvc
	chmod 755 /data/local/tmp/sdCarplaySvc
	unset LD_LIBRARY_PATH
	TBOX_VC_ENABLE=1 LD_PRELOAD=/system/lib/libtbox_reverse_shim.so /data/local/tmp/sdCarplaySvc -c $CHANNEL
fi

