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
for p in supervisor gear_svc cam_drv rear_view infotainment rg_ctl rg_test hog dist_tx; do
  qcc -V$V -O2 -Wall -Wextra -Wno-unused-function -Wno-incompatible-pointer-types -Isrc -o build/$p src/$p.c -lsocket
done
# Virtual loopback CAN device for the AI distance message (links the SDP libcan; no CAN hardware needed).
qcc -V$V -O2 -Wall -Wextra -Isrc -o build/can_vloop src/can_vloop.c -lcan -lslog2 -lsecpol || { rm -f build/can_vloop; echo "NOTE: can_vloop not built (libcan missing?): the distance message then goes over UDP"; }
# Optional QNX Screen output (screen_view, links libscreen). Skipped with a message if the SDP has no Screen; everything else still works.
if [ -f "$QNX_TARGET/usr/include/screen/screen.h" ]; then
  qcc -V$V -O2 -Wall -Wextra -Wno-unused-function -Isrc -o build/screen_view src/screen_view.c -lscreen -Wl,-rpath,/data/home/root/rg/screen
else
  rm -f build/screen_view; echo "NOTE: QNX Screen headers not found in the SDP ($QNX_TARGET/usr/include/screen): screen_view not built (RG_SCREEN output unavailable)"
fi
# Optional AI distance (ai_dist, RG_AI=auto|on|off): needs the ncnn library built for QNX by scripts/build_ncnn.sh (NCNN_QNX).
# Not built (with a note) if it is missing or RG_AI=off; with RG_AI=on a missing library is an error. x86_64 only for now.
NCNN_QNX="${NCNN_QNX:-$HOME/cnnqnx/install-qnx-slim}"; AI="${RG_AI:-auto}"
if [ "$AI" != off ] && [ "$ARCH" = x86_64 ] && [ -f "$NCNN_QNX/lib/libncnn.a" ]; then
  x86_64-pc-nto-qnx8.0.0-g++ -O2 -std=gnu++11 -Wall -Wno-unused-function -ffunction-sections -fdata-sections -Isrc -I"$NCNN_QNX/include/ncnn" \
    -o build/ai_dist src/ai_dist.cpp "$NCNN_QNX/lib/libncnn.a" -Wl,--gc-sections -lsocket
  x86_64-pc-nto-qnx8.0.0-strip build/ai_dist
  # Control configuration for test C9b (RG_AI=inline only): rear_view with the same detector linked in (src/ai_inline.cpp).
  # The default rear_view above is built without -DRG_INLINE and contains none of it.
  T=$(mktemp -d)
  qcc -V$V -O2 -Wall -Wextra -Wno-unused-function -Wno-incompatible-pointer-types -DRG_INLINE -Isrc -c -o "$T/rv.o" src/rear_view.c
  x86_64-pc-nto-qnx8.0.0-g++ -O2 -std=gnu++11 -Wall -Wno-unused-function -ffunction-sections -fdata-sections -Isrc -I"$NCNN_QNX/include/ncnn" \
    -c -o "$T/ai_inline.o" src/ai_inline.cpp
  x86_64-pc-nto-qnx8.0.0-g++ -o build/rear_view_inline "$T/rv.o" "$T/ai_inline.o" "$NCNN_QNX/lib/libncnn.a" -Wl,--gc-sections -lsocket
  x86_64-pc-nto-qnx8.0.0-strip build/rear_view_inline; rm -rf "$T"
else
  rm -f build/ai_dist build/rear_view_inline
  msg="ai_dist not built (ncnn for QNX not found at $NCNN_QNX: run scripts/ai_download.sh and scripts/build_ncnn.sh; or RG_AI=off; x86_64 only)"
  [ "$AI" = on ] && { echo "ERROR: $msg" >&2; exit 1; }
  echo "NOTE: $msg. Everything else works without it."
fi
# Optional depth distance (ai_depth, RG_DEPTH=auto|on|off): needs ncnn WITH OpenMP for QNX (scripts/build_ncnn.sh omp -> NCNN_QNX_OMP) and the
# SDP's static libgomp.a (the SDP has no libgomp.spec, so -fopenmp is used for compiling only and libgomp.a is linked by name).
NCNN_QNX_OMP="${NCNN_QNX_OMP:-$HOME/cnnqnx/install-qnx-omp-slim}"; DEP="${RG_DEPTH:-auto}"; GOMP="$QNX_TARGET/x86_64/lib/gcc/12.2.0/libgomp.a"
if [ "$DEP" != off ] && [ "$ARCH" = x86_64 ] && [ -f "$NCNN_QNX_OMP/lib/libncnn.a" ] && [ -f "$GOMP" ]; then
  T=$(mktemp -d)
  x86_64-pc-nto-qnx8.0.0-g++ -O2 -std=gnu++11 -fopenmp -Wall -Wno-unused-function -ffunction-sections -fdata-sections -Isrc -I"$NCNN_QNX_OMP/include/ncnn" \
    -c -o "$T/ai_depth.o" src/ai_depth.cpp
  x86_64-pc-nto-qnx8.0.0-g++ -o build/ai_depth "$T/ai_depth.o" "$NCNN_QNX_OMP/lib/libncnn.a" "$GOMP" -Wl,--gc-sections -lsocket
  x86_64-pc-nto-qnx8.0.0-strip build/ai_depth; rm -rf "$T"
else
  rm -f build/ai_depth
  msg="ai_depth not built (ncnn with OpenMP for QNX not found at $NCNN_QNX_OMP, or no libgomp.a in the SDP: run scripts/ai_download.sh and scripts/build_ncnn.sh omp; or RG_DEPTH=off; x86_64 only)"
  [ "$DEP" = on ] && { echo "ERROR: $msg" >&2; exit 1; }
  echo "NOTE: $msg. Everything else works without it."
fi
ls build
