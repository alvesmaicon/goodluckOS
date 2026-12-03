#!/bin/sh
# gpu-driver.sh status|install|uninstall|mali|lima: ARM's Mali-400 driver beside Mesa's lima. install takes ARM's
# user-space driver (libMali.so, r6p2 fbdev; not shipped: its licence) from HOME into /usr/lib/mali, as it is; mali and lima
# move the GPU between the two kernel drivers, which appd does around an app that runs on Mali.
D=/usr/lib/mali
SRC=/home/player/libMali.so
GPU=1c40000.gpu
LIMA=/sys/bus/platform/drivers/lima
MD5_ARM=6eaec1a71a2bf2beab30b9e443bf7acf      # r6p2-01rel0 fbdev armhf, as in Bootlin's mali-blobs
MD5_NOEXEC=57ad4c663aa553f052854893c685450d   # the same with its executable-stack flag cleared, as some kits ship it

installed() { [ -f "$D/libMali.so" ] && [ -f "$D/mali.ko" ]; }
# ARM's library under the names apps load from LD_LIBRARY_PATH; its EGL goes behind the overlay's libEGL (/usr/lib/libEGL.so.1)
links() {
    rm -f "$D/libEGL.so" "$D/libEGL.so.1"
    for l in libEGL-driver.so.1 libGLESv2.so libGLESv2.so.2 libGLESv1_CM.so libGLESv1_CM.so.1; do
        ln -sf libMali.so "$D/$l"
    done
}
# ARM's driver draws into the framebuffer, and the screen falls back to it between apps
blank() { dd if=/dev/zero of=/dev/fb0 bs=64k 2>/dev/null; return 0; }   # dd always ends on a full device

case $1 in
status)
    if [ -e /dev/mali ]; then echo active
    elif installed; then echo installed
    elif [ ! -f "$D/mali.ko" ]; then echo unavailable
    elif [ -f "$SRC" ]; then echo in-home
    else echo missing
    fi
    ;;
install)
    [ -f "$D/mali.ko" ] && [ -f "$SRC" ] || exit 1
    # its licence forbids changing it: appd lets it have the executable stack it asks for (GLIBC_TUNABLES)
    sum=$(md5sum "$SRC" | cut -d ' ' -f 1)
    [ "$sum" = "$MD5_ARM" ] || [ "$sum" = "$MD5_NOEXEC" ] || { echo "$SRC is not ARM's r6p2 fbdev build ($sum)"; exit 1; }
    cp "$SRC" "$D/libMali.so.new"
    [ "$(md5sum "$D/libMali.so.new" | cut -d ' ' -f 1)" = "$sum" ] || { rm -f "$D/libMali.so.new"; exit 1; }
    chmod 755 "$D/libMali.so.new"
    mv -f "$D/libMali.so.new" "$D/libMali.so"
    links
    sync
    ;;
uninstall)
    [ ! -e /dev/mali ] || exit 1
    rm -f "$D/libMali.so" "$D"/libEGL.so* "$D/libEGL-driver.so.1" "$D"/libGLESv2.so* "$D"/libGLESv1_CM.so*
    sync
    ;;
mali)
    installed || exit 1
    [ ! -e /dev/mali ] || exit 0
    # installed before the overlay's libEGL
    [ -L "$D/libEGL-driver.so.1" ] && [ ! -e "$D/libEGL.so.1" ] || links
    # lima suspends the GPU once the launcher's last jobs are done: unbind it then, not under them
    i=0
    while [ "$(cat /sys/bus/platform/devices/$GPU/power/runtime_status 2>/dev/null)" = active ] && [ $i -lt 20 ]; do
        sleep 0.1; i=$((i + 1))
    done
    [ ! -e "$LIMA/$GPU" ] || echo "$GPU" > "$LIMA/unbind" || exit 1
    insmod "$D/mali.ko" || { echo "$GPU" > "$LIMA/bind"; exit 1; }
    i=0
    while [ ! -e /dev/mali ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    chmod 666 /dev/mali
    blank
    ;;
lima)
    # the module stays busy until the app's last process has let go of /dev/mali
    i=0
    while [ -e /sys/module/mali ] && ! rmmod mali 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    [ ! -e /sys/module/mali ] || exit 1
    blank
    [ -e "$LIMA/$GPU" ] || echo "$GPU" > "$LIMA/bind"
    ;;
*)
    sed -n '2,4s/^# //p' "$0"
    exit 2
    ;;
esac
