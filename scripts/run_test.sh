#!/usr/bin/env bash
# One recorded test run: host recorder + rg_test on the VM.
#   run_test.sh <outdir> <tag> c4 <fault> <A|B> <n> <seed>      |   run_test.sh <outdir> <tag> bench <iso|mono> <cond> <n> <seed>
#   run_test.sh <outdir> <tag> c7 <A|B|C> <n> <seed>            |   run_test.sh <outdir> <tag> c8 <crash|spin|block> <n> <seed>
#   run_test.sh <outdir> <tag> c9 <none|crash|spin|block|mem> <n> <seed>   (RG_AI=off for the N0 baseline)
#   run_test.sh <outdir> <tag> c9c <none|crash|spin|block|mem> <n> <seed>  (RG_AI=off RG_DEPTH=off for the D0 baseline)
# Writes <outdir>/<tag>.csv (host-side packet record) and <tag>.drv.txt (target-side log).
# Optional environment: RG_AI=auto|on|off (AI distance), RG_DEPTH=auto|on|off (depth distance), RG_CAM (camera source), RG_SUP=plms (default: QNX PLMS restarts cam_drv) or builtin (the supervisor restarts it), RG_PING=1 (host pings the VM every 0.2 s -> <tag>.ping.txt),
# RG_PIN=auto|off (C10 CPU pinning, see src/rg.h), RG_CPUS=1 (record which CPU each stack thread ran on -> <tag>.cpus.txt),
# RG_TIMEOUT=<s> (host-side limit for the run; on expiry the ssh session is cut and rc=124 is reported).
set -uo pipefail
source "$(dirname "$0")/env.sh"
OUT=$1; TAG=$2; shift 2; mkdir -p "$OUT"
STOP="slay -9 -f plms 2>/dev/null; slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; exit 0"
vm_ssh "$STOP"
VID=""; case "${RG_CAM:-default}" in raw:*) VID=--video;; esac   # a picture / video source cannot be compared with the synthetic frame
python3 "$RG_DIR/host/viewer.py" --http-port 0 --csv "$OUT/$TAG.csv" $VID & V=$!
P=""; if [ "${RG_PING:-0}" = 1 ]; then ping -D -i 0.2 -n "$(vm_ip)" > "$OUT/$TAG.ping.txt" 2>&1 & P=$!; fi
sleep 0.7
for _ in $(seq 1 100); do ss -lun 2>/dev/null | grep -q ':7830 ' && break; sleep 0.1; done   # the recorder must be listening before the run starts
ip=$(vm_ip)
# RG_CPUS=1 (test C10-3): sample on the VM which CPU every stack thread runs on (rg_ctl cpus, priority 60) for the whole run -> <tag>.cpus.txt
if [ "${RG_CPUS:-0}" = 1 ]; then timeout 30 ssh "${SSH_OPTS[@]}" -n "root@$ip" "slay -9 -f rg_ctl 2>/dev/null; nohup $RG_REMOTE/rg_ctl cpus 36000 20 > /tmp/rg_cpus.txt 2>&1 < /dev/null & exit 0"; fi
timeout "${RG_TIMEOUT:-0}" ssh "${SSH_OPTS[@]}" -o ServerAliveInterval=5 -o ServerAliveCountMax=6 -n "root@$ip" \
  "RG_HOST=$RG_HOST_IP RG_CAM=${RG_CAM:-default} RG_SUP=${RG_SUP:-plms} RG_SCREEN=${RG_SCREEN:-auto} RG_AI=${RG_AI:-auto} RG_DEPTH=${RG_DEPTH:-auto} RG_PIN=${RG_PIN:-auto} $RG_REMOTE/rg_test $*" > "$OUT/$TAG.drv.txt"
rc=$?
sleep 0.5; kill -TERM $V; wait $V 2>/dev/null
if [ "${RG_CPUS:-0}" = 1 ]; then timeout 30 ssh "${SSH_OPTS[@]}" -n "root@$ip" "slay -s TERM -f rg_ctl 2>/dev/null; sleep 1; cat /tmp/rg_cpus.txt" > "$OUT/$TAG.cpus.txt" || echo "$TAG: could not read the CPU samples"; fi
[ -n "$P" ] && { kill -INT $P; wait $P 2>/dev/null; }
timeout 30 ssh "${SSH_OPTS[@]}" -n "root@$ip" "$STOP" || echo "$TAG: cleanup ssh failed (VM not answering?)"
# host-side check: report if the recorder got its first packet only after the first gear-R (then the first events have no host record)
python3 - "$OUT/$TAG" <<'EOF' || true
import csv, sys
t = sys.argv[1]; R = [int(l.split()[2]) for l in open(t + '.drv.txt') if l.startswith('R ')]
ts = [int(r['t_send']) for r in csv.DictReader(open(t + '.csv')) if r.get('t_send') and int(r['t_send']) > 0]
if R and (not ts or min(ts) > R[0]): print(f"RECORDER-GAP {t.split('/')[-1]}: first host packet {((min(ts) - R[0]) / 1e9) if ts else float('nan'):.2f} s after the first R")
EOF
echo "$TAG rc=$rc R=$(grep -c '^R ' "$OUT/$TAG.drv.txt") rows=$(($(wc -l < "$OUT/$TAG.csv")-1))"
exit $rc
