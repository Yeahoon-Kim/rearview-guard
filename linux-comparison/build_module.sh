#!/bin/bash
# 커널 모듈 빌드: 소스를 WSL 로컬 디스크로 복사해 게스트 커널 헤더(prep_guest_files.sh로 푼 것)에 맞춰 빌드.
set -e
D=$(cd "$(dirname "$0")" && pwd); W=${V6L_WORK:-/root/v6l}
rm -rf $W/km; mkdir -p $W/km; cp $D/km/rccam.c $D/km/Makefile $W/km/
cd $W/km && make 2>&1 | tail -20
cp rccam.ko $W/; modinfo rccam.ko | grep -E "vermagic|filename"
