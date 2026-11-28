#!/system/bin/sh
set_perm_recursive "$MODPATH" 0 0 0755 0644
set_perm "$MODPATH/system/bin/sd-reverse.sh" 0 2000 0755
set_perm "$MODPATH/system/bin/sd-link.sh" 0 2000 0755
set_perm "$MODPATH/system/lib/libtbox_forward_shim.so" 0 0 0644
set_perm "$MODPATH/system/lib/libtbox_reverse_shim.so" 0 0 0644
