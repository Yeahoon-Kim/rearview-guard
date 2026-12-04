#!/bin/bash
# 게스트 커널·헤더·busybox를 Ubuntu 패키지(.deb)에서 받아 풀어 둔다(설치 아님, 호스트 시스템 변경 없음).
set -e
W=${V6L_WORK:-/root/v6l}
mkdir -p $W/debs $W/x; cd $W/debs
apt-get download linux-image-7.0.0-44-generic linux-headers-7.0.0-44-generic linux-headers-7.0.0-44 busybox-static
for d in *.deb; do dpkg-deb -x "$d" $W/x; done
ls $W/x/boot
