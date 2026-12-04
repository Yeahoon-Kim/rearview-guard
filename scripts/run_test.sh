#!/usr/bin/env bash
# One recorded test run: host recorder + rg_test on the VM.
#   run_test.sh <outdir> <tag> c4 <fault> <A|B> <n> <seed>      |   run_test.sh <outdir> <tag> bench <iso|mono> <cond> <n> <seed>
# Writes <outdir>/<tag>.csv (host-side packet record) and <tag>.drv.txt (target-side log).
set -uo pipefail
source "$(dirname "$0")/env.sh"
OUT=$1; TAG=$2; shift 2; mkdir -p "$OUT"
vm_ssh "slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test 2>/dev/null; exit 0"
python3 "$RG_DIR/host/viewer.py" --http-port 0 --csv "$OUT/$TAG.csv" & V=$!
sleep 0.7
vm_ssh "RG_HOST=$RG_HOST_IP RG_CAM=${RG_CAM:-default} $RG_REMOTE/rg_test $*" > "$OUT/$TAG.drv.txt"
rc=$?
sleep 0.5; kill -TERM $V; wait $V 2>/dev/null
vm_ssh "slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test 2>/dev/null; exit 0"
echo "$TAG rc=$rc R=$(grep -c '^R ' "$OUT/$TAG.drv.txt") rows=$(($(wc -l < "$OUT/$TAG.csv")-1))"
