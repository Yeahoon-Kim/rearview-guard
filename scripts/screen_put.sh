#!/usr/bin/env bash
# Copy QNX Screen (server, software blitter, libscreen, vncserv) from the installed QNX SDP 8.0 to the VM (BASE/screen/), with our
# configuration scripts/rg_screen.conf. Called by `make deploy`. The mkqnximage VM image (graphics=no) has no Screen, and nothing
# from the SDP is stored in this repository. In the SDP these files come from the Screen packages (e.g. com.qnx.qnx800.target.screen.base, .screen.vncserv;
# names from the Software Center metadata, the exact file-to-package mapping was not checked). In our SDP 8.0 install they were present.
# RG_SCREEN=auto (default): if Screen is missing in the SDP, print a note and continue (the stack then runs without Screen output).
# RG_SCREEN=on: missing Screen is an error.  RG_SCREEN=off: nothing is copied.
set -euo pipefail
source "$(dirname "$0")/env.sh"
MODE="${RG_SCREEN:-auto}"
case "$MODE" in auto|on|off) ;; *) echo "RG_SCREEN must be auto (default), on or off" >&2; exit 2;; esac
[ "$MODE" = off ] && { echo "RG_SCREEN=off: QNX Screen not copied (no Screen output)"; exit 0; }
T="$QNX_SDP/target/qnx/x86_64"
FILES=(sbin/screen bin/vncserv lib/libscrmem.so.1 lib/libmemobj.so.1 usr/lib/libscreen.so.1 usr/lib/libswblit.so.1 usr/lib/libswblit.so usr/lib/libWFD.so.1
       usr/lib/libpng16.so.16 lib/dll/screen-sw.so lib/dll/screen-stdbuf.so)
miss=0
for f in "${FILES[@]}"; do [ -e "$T/$f" ] || { echo "missing: $T/$f" >&2; miss=1; }; done
[ -x "$RG_DIR/build/screen_view" ] || { echo "missing: build/screen_view (not built: no Screen headers in the SDP)" >&2; miss=1; }
if [ $miss = 1 ]; then
  if [ "$MODE" = on ]; then
    echo "ERROR: QNX Screen was not found in the QNX SDP at $QNX_SDP (RG_SCREEN=on). Install the SDP Screen packages (e.g. com.qnx.qnx800.target.screen.base and com.qnx.qnx800.target.screen.vncserv) with the QNX Software Center, or use RG_SCREEN=off." >&2
    exit 1
  fi
  echo "NOTE: QNX Screen not found in the QNX SDP at $QNX_SDP: Screen output disabled, everything else works (web viewer, tests). RG_SCREEN=off silences this note."
  exit 0
fi
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start" >&2; exit 1; }
# Stop the old Screen processes and wait until they are gone. The files are copied into a new directory that then replaces the
# old one, so a file that a just-killed Screen server still holds open is never overwritten in place.
vm_ssh "slay -9 -f screen_view vncserv screen 2>/dev/null; i=0; while pidin ar | grep -v grep | grep -qE 'screen_view|vncserv|screen.conf' && [ \$i -lt 40 ]; do sleep 0.25; i=\$((i+1)); done; rm -f /dev/shmem/rg_disp; rm -rf $RG_REMOTE/screen.new; mkdir -p $RG_REMOTE/screen.new; exit 0"
src=(); for f in "${FILES[@]}"; do src+=("$T/$f"); done
scp "${SSH_OPTS[@]}" "${src[@]}" "root@$ip:$RG_REMOTE/screen.new/" >/dev/null
scp "${SSH_OPTS[@]}" "$RG_DIR/scripts/rg_screen.conf" "root@$ip:$RG_REMOTE/screen.new/screen.conf" >/dev/null
vm_ssh "cd $RG_REMOTE && rm -rf screen.old && { [ ! -d screen ] || mv screen screen.old; } && mv screen.new screen && rm -rf screen.old"
echo "QNX Screen copied to $ip:$RG_REMOTE/screen (screen-sw virtual display; started by screen_view, view: VNC to the VM port 5900)"
