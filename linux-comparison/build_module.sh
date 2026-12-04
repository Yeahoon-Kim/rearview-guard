#!/bin/bash
# Build the kernel module: copy the source to the WSL local disk and build against the guest kernel headers (unpacked by prep_guest_files.sh).
set -e
D=$(cd "$(dirname "$0")" && pwd); W=${V6L_WORK:-/root/v6l}
rm -rf $W/km; mkdir -p $W/km; cp $D/km/rccam.c $D/km/Makefile $W/km/
cd $W/km && make 2>&1 | tail -20
cp rccam.ko $W/; modinfo rccam.ko | grep -E "vermagic|filename"
