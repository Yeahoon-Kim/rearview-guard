#!/usr/bin/env bash
# Copy the depth model (Depth Anything V2 Small, community ncnn export; NOT stored in this repository) to the VM for ai_depth (RG_DEPTH).
# Called by `make deploy`. Steps:
#   1. model file for a fixed 350x196 input: WORK/depth/dptv2_s_196x350.param/.bin (WORK=~/cnnqnx); if missing, made from the downloaded
#      518x518 export DL/depth/dptv2_s.param/.bin (DL=~/dl, scripts/ai_download.sh) by scripts/depth_make_model.py; sha256 checked.
#   2. copied to the VM's RAM file system /dev/shmem (DEPTH_DIR in src/rg.h) as rg_depth_196x350.param/.bin.
# Why /dev/shmem: the VM's /data partition has about 24 MB free and the model is 49 MB. /dev/shmem is RAM (readable and writable, no
# sub-directories, programs cannot be executed from it - ai_depth itself stays in /data/home/root/rg). It is EMPTY after every VM boot:
# run `make deploy` again after `make vm-start` (the supervisor then says "depth distance not available"). It uses about 49 MB of the VM's
# 1 GB RAM.
# RG_DEPTH=auto (default): if ai_depth was not built or the model is missing, print a note and continue (no depth distance).
# RG_DEPTH=on: that is an error. RG_DEPTH=off: nothing is copied (and an old copy on the VM is removed).
set -euo pipefail
source "$(dirname "$0")/env.sh"
MODE="${RG_DEPTH:-auto}"; DL="${DL:-$HOME/dl}"; WORK="${WORK:-$HOME/cnnqnx}"
case "$MODE" in auto|on|off) ;; *) echo "RG_DEPTH must be auto (default), on or off" >&2; exit 2;; esac
REMOTE=/dev/shmem/rg_depth_196x350
if [ "$MODE" = off ]; then echo "RG_DEPTH=off: depth model not deployed"; vm_ssh "rm -f $REMOTE.param $REMOTE.bin; exit 0" || true; exit 0; fi
M="$WORK/depth/dptv2_s_196x350"
SHA_P=ce1d730a538c9e57ce4d3b27bd0933e54ccba1cb5531c25720eec4b0b7837fef   # what depth_make_model.py makes from the downloaded files
SHA_B=f5aadd8735e20ec9fad73ef5f8932a0a3633a81ee523216800fcb7da487e4a92
miss=""
[ -x "$RG_DIR/build/ai_depth" ] || miss="build/ai_depth (not built: run scripts/build_ncnn.sh omp, then make build)"
if [ ! -f "$M.bin" ] || [ ! -f "$M.param" ]; then
  if [ -f "$DL/depth/dptv2_s.param" ] && [ -f "$DL/depth/dptv2_s.bin" ]; then
    echo "making the 350x196 depth model from $DL/depth (scripts/depth_make_model.py, about 1 min)"
    python3 -I "$RG_DIR/scripts/depth_make_model.py" "$DL/depth" "$WORK/depth" 14 25 >/dev/null
  else
    miss="${miss:+$miss; }depth model $M.param/.bin and its source $DL/depth/dptv2_s.param/.bin (run scripts/ai_download.sh)"
  fi
fi
if [ -f "$M.bin" ] && [ "$(sha256sum < "$M.bin" | cut -d' ' -f1)" != "$SHA_B" ]; then miss="${miss:+$miss; }$M.bin has an unexpected sha256 (expected $SHA_B; delete it to re-make it)"; fi
if [ -f "$M.param" ] && [ "$(sha256sum < "$M.param" | cut -d' ' -f1)" != "$SHA_P" ]; then miss="${miss:+$miss; }$M.param has an unexpected sha256 (expected $SHA_P)"; fi
if [ -n "$miss" ]; then
  if [ "$MODE" = on ]; then echo "ERROR: depth distance (RG_DEPTH=on) cannot be deployed: $miss" >&2; exit 1; fi
  echo "NOTE: depth distance not deployed: $miss. Everything else works without it (RG_DEPTH=off silences this note)."
  vm_ssh "rm -f $REMOTE.param $REMOTE.bin; exit 0" || true
  exit 0
fi
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start" >&2; exit 1; }
vm_ssh "rm -f $REMOTE.param $REMOTE.bin; exit 0"
scp "${SSH_OPTS[@]}" "$M.param" "root@$ip:$REMOTE.param" >/dev/null
scp "${SSH_OPTS[@]}" "$M.bin" "root@$ip:$REMOTE.bin" >/dev/null
sz=$(vm_ssh "ls -l $REMOTE.bin | awk '{print \$5}'")
[ "$sz" = "$(stat -c %s "$M.bin")" ] || { echo "ERROR: copy of the depth model to the VM is incomplete ($sz bytes)" >&2; exit 1; }
echo "depth model copied to $ip:$REMOTE.param/.bin (RAM file system, $((sz / 1048576)) MB; gone after a VM reboot -> make deploy again); $(vm_ssh "pidin info | grep -o 'FreeMem:[^ ]*'")"
