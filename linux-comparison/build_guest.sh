#!/bin/bash
# Build the guest user-space programs (static) and the initramfs. Prerequisites: prep_guest_files.sh, prep_modules.sh, build_module.sh
set -e
D=$(cd "$(dirname "$0")" && pwd); W=${V6L_WORK:-/root/v6l}
B=$W/rootfs; rm -rf $B; mkdir -p $B/bin $B/lib $B/proc $B/sys $B/dev $B/run $B/etc
for p in cam view sup drv hb; do gcc -O2 -static -pthread -Wall -Wno-unused-function -o $B/bin/rc6_$p $D/src/rc6_$p.c; done
cp $W/x/usr/bin/busybox $B/bin/busybox 2>/dev/null || cp $(find $W/x -name busybox -type f | head -1) $B/bin/busybox
for a in sh mount ifconfig route insmod sleep echo cat grep sed ls ps kill; do ln -sf busybox $B/bin/$a; done
cp $W/rccam.ko $W/guestmods/softdog.ko $W/guestmods/i6300esb.ko $B/lib/
cp $D/guest_init.sh $B/init; chmod +x $B/init
python3 $D/mkcpio.py $B $W/rc6.cpio.gz
cp $W/x/boot/vmlinuz-7.0.0-44-generic $W/vmlinuz
ls -la $W/rc6.cpio.gz $W/vmlinuz
