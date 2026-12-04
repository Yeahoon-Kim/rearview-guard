#!/usr/bin/env bash
# C7 test (CPU budget cap with SCHED_SPORADIC). Usage: c7.sh [n=30] [reps=3] [outdir=results/run/c7; the committed results/c7 is the published measurement]
# Infotainment CPU load "hog" (one busy thread per CPU, 3 s, self-terminating) in three variants:
#   A = priority 10 (control), B = priority 45 uncapped (negative control), C = priority 45 SCHED_SPORADIC 30 ms / 100 ms, low priority 10.
# Host-side watchdog: each run has a time limit; after each run the VM must answer ssh, otherwise the event is recorded in
# vm_events.txt and the VM is restarted (scripts/vm.sh stop/start + deploy).
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-30}; REPS=${2:-3}; OUT=${3:-$RG_DIR/results/run/c7}; rm -rf "$OUT"; mkdir -p "$OUT"
vm_ok() { local ip; ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || return 1; timeout 20 ssh "${SSH_OPTS[@]}" -n "root@$ip" true; }
for rep in $(seq 1 "$REPS"); do
  for v in A B C; do
    TAG="${v}_r${rep}"; t0=$(date +%s)
    RG_PING=1 RG_TIMEOUT=$((N * 9 + 90)) bash "$RG_DIR/scripts/run_test.sh" "$OUT" "$TAG" c7 "$v" "$N" $((rep * 100 + 17)); rc=$?
    [ $rc = 124 ] && echo "$(date -Is) $TAG run exceeded the host time limit ($((N * 9 + 90)) s), ssh cut" >> "$OUT/vm_events.txt"
    ok=0; for i in 1 2 3 4; do vm_ok && { ok=1; break; }; sleep 10; done
    if [ $ok = 0 ]; then
      echo "$(date -Is) $TAG VM did not answer ssh for about 2 min after the run (started $(date -d @$t0 -Is)) -> VM restarted" >> "$OUT/vm_events.txt"
      bash "$RG_DIR/scripts/vm.sh" stop; sleep 3; bash "$RG_DIR/scripts/vm.sh" start; sleep 5; bash "$RG_DIR/scripts/deploy.sh"
    fi
  done
done
[ -f "$OUT/vm_events.txt" ] || echo "none" > "$OUT/vm_events.txt"
python3 "$RG_DIR/host/analyze_c7.py" "$OUT" | tee "$OUT/analysis_c7.md"
