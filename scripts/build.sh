#!/usr/bin/env bash
# Build all QNX binaries (run inside WSL/Ubuntu with the QNX SDP installed). Output: build/
# Usage: scripts/build.sh [x86_64|aarch64le]   (default x86_64 = the mkqnximage QEMU VM)
set -euo pipefail
cd "$(dirname "$0")/.."
QNX_SDP="${QNX_SDP:-$HOME/qnx800}"
[ -f "$QNX_SDP/qnxsdp-env.sh" ] || { echo "QNX SDP not found at $QNX_SDP (set QNX_SDP). QNX Software Development Platform 8.0 required."; exit 1; }
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
ARCH="${1:-x86_64}"; case "$ARCH" in x86_64) V=gcc_ntox86_64;; aarch64le) V=gcc_ntoaarch64le;; *) echo "arch?"; exit 2;; esac
mkdir -p build
for p in supervisor gear_svc cam_drv rear_view infotainment rg_ctl rg_test hog; do
  qcc -V$V -O2 -Wall -Wextra -Wno-unused-function -Wno-incompatible-pointer-types -Isrc -o build/$p src/$p.c -lsocket
done
ls build
