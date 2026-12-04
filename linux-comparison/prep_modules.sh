#!/bin/bash
# linux-modules deb(약 170 MB)를 받아 필요한 모듈(softdog, i6300esb)만 꺼낸다. 나머지는 버린다.
set -e
W=${V6L_WORK:-/root/v6l}
mkdir -p $W/mod; cd $W/mod
[ -f linux-modules*.deb ] || apt-get download linux-modules-7.0.0-44-generic
rm -rf ext; mkdir ext
dpkg-deb -x linux-modules-7.0.0-44-generic*.deb ext
find ext -name 'softdog*' -o -name 'i6300esb*' -o -name 'pretimeout*' | head
which zstd || apt-get install -y zstd >/dev/null
mkdir -p $W/guestmods
for m in softdog i6300esb; do f=$(find ext -name "$m.ko*" | head -1); case $f in *.zst) zstd -d -f -o $W/guestmods/$m.ko $f;; *) cp $f $W/guestmods/$m.ko;; esac; done
ls -la $W/guestmods
modinfo -F vermagic $W/guestmods/softdog.ko
