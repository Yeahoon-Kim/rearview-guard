#!/usr/bin/env bash
# Copy the NanoDet model (from DL=~/dl, see scripts/ai_download.sh; NOT stored in this repository) to the VM (BASE/ai/), and make the
# optional test picture build/../ai/photo.raw on the VM from the photo inside the ncnn source archive (RG_CAM=raw:/data/home/root/rg/ai/photo.raw).
# Called by `make deploy`. RG_AI=auto (default): if ai_dist was not built or the model is missing, print a note and continue (the stack
# then runs without AI distance). RG_AI=on: that is an error. RG_AI=off: nothing is copied.
set -euo pipefail
source "$(dirname "$0")/env.sh"
MODE="${RG_AI:-auto}"; DL="${DL:-$HOME/dl}"
case "$MODE" in auto|on|off) ;; *) echo "RG_AI must be auto (default), on or off" >&2; exit 2;; esac
[ "$MODE" = off ] && { echo "RG_AI=off: AI distance not deployed"; exit 0; }
P="$DL/nanodet/x/nanodet-plus-m_416.param"; B="$DL/nanodet/x/nanodet-plus-m_416.bin"; IMG="$DL/ncnn/src/tools/darknet/output.jpg"
miss=""
[ -x "$RG_DIR/build/ai_dist" ] || miss="build/ai_dist (not built: run scripts/build_ncnn.sh, then make build)"
[ -f "$P" ] && [ -f "$B" ] || miss="${miss:+$miss; }model files $P / .bin (run scripts/ai_download.sh)"
if [ -n "$miss" ]; then
  if [ "$MODE" = on ]; then echo "ERROR: AI distance (RG_AI=on) cannot be deployed, missing: $miss" >&2; exit 1; fi
  echo "NOTE: AI distance not deployed, missing: $miss. Everything else works without it (RG_AI=off silences this note)."
  vm_ssh "rm -rf $RG_REMOTE/ai; exit 0" || true
  exit 0
fi
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start" >&2; exit 1; }
vm_ssh "mkdir -p $RG_REMOTE/ai"
scp "${SSH_OPTS[@]}" "$P" "$B" "root@$ip:$RG_REMOTE/ai/" >/dev/null
if [ -f "$IMG" ]; then
  scp "${SSH_OPTS[@]}" "$IMG" "root@$ip:/tmp/rg_photo.jpg" >/dev/null
  vm_ssh "$RG_REMOTE/ai_dist img2raw /tmp/rg_photo.jpg $RG_REMOTE/ai/photo.raw && rm -f /tmp/rg_photo.jpg"
fi
echo "AI model copied to $ip:$RG_REMOTE/ai ($(vm_ssh "du -k $RG_REMOTE/ai_dist $RG_REMOTE/ai | tr '\n' ' '"))"
