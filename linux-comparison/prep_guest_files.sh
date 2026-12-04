#!/bin/bash
# Download the guest kernel, headers and busybox from Ubuntu packages (.deb) and unpack them (not installed; the host system is not changed).
set -e
W=${V6L_WORK:-/root/v6l}
mkdir -p $W/debs $W/x; cd $W/debs
apt-get download linux-image-7.0.0-44-generic linux-headers-7.0.0-44-generic linux-headers-7.0.0-44 busybox-static
for d in *.deb; do dpkg-deb -x "$d" $W/x; done
ls $W/x/boot
