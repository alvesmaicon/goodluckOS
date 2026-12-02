#!/bin/sh
set -e

TARGET_DIR=$1
INITTAB="${TARGET_DIR}/etc/inittab"

# Add USB serial gadget console if it doesn't already exist
if ! grep -q "^ttyGS0" "$INITTAB"; then
    echo "" >> "$INITTAB"
    echo "# USB Gadget Serial - Standard login" >> "$INITTAB"
    echo "ttyGS0::respawn:/sbin/getty -L ttyGS0 115200 vt100" >> "$INITTAB"
fi

# Disable default getty on tty1
sed -i 's/^tty1::respawn/#tty1::respawn/' "${INITTAB}"

# Modify the triggerhappy init.d script so that it runs as root instead of 'nobody'
sed -i 's/ --user nobody//' "$TARGET_DIR"/etc/init.d/S*triggerhappy
# Move triggerhappy daemon launch way later in the boot process.
# It behaves badly when it's too early.
if [ -f "$TARGET_DIR/etc/init.d/S10triggerhappy" ]; then
    mv ${TARGET_DIR}/etc/init.d/S10triggerhappy ${TARGET_DIR}/etc/init.d/S99triggerhappy
fi

mkdir -p ${TARGET_DIR}/etc/player-flags

# mpv's OSD font (no fontconfig)
ln -sf /usr/share/fonts/Inter_24pt-Medium.ttf ${TARGET_DIR}/etc/mpv/subfont.ttf

# /bin/sh from a copy of busybox without the setuid bit: started by a user, the setuid one has glibc drop
# LD_LIBRARY_PATH, which an app's scripts pass on to its programs (apps on ARM's Mali driver find it there)
cp "$TARGET_DIR/bin/busybox" "$TARGET_DIR/bin/busybox-sh"
chmod 0755 "$TARGET_DIR/bin/busybox-sh"
ln -sf busybox-sh "$TARGET_DIR/bin/sh"

# apps load the overlay's libEGL (package/egl-overlay), and it loads Mesa's behind it as libEGL-driver.so.1
if [ -f "$TARGET_DIR/usr/lib/libEGL-overlay.so.1" ]; then
    ln -sf libEGL.so.1.0.0 "$TARGET_DIR/usr/lib/libEGL-driver.so.1"
    ln -sf libEGL-overlay.so.1 "$TARGET_DIR/usr/lib/libEGL.so.1"
    ln -sf libEGL-overlay.so.1 "$TARGET_DIR/usr/lib/libEGL.so"
fi
