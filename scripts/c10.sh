#!/usr/bin/env bash
# C10 test (4 vCPUs with core pinning; docs/concept.md C10, pre-registered). Usage: c10.sh [test ...]   (default: test bench c4 c9 c9c; optional c7 c8)
# The VM must run with 4 vCPUs (RG_VCPUS=4 scripts/vm.sh start) and the stack pins itself (RG_PIN=auto): safety path on cores 0-1,
# ai_dist / ai_depth on cores 2-3 (src/rg.h). Re-runs the earlier tests with the same criteria and repetitions:
#   test = make test (smoke), bench = 20 gear-R events per condition (as published), c4 / c9 / c9c / c7 / c8 = 30 x 3 (as published).
# bench, test and c4 run with both AIs on (RG_AI=on RG_DEPTH=on: the 4-core product configuration; c9 / c9c set them per condition).
# Every run also records which CPU each stack thread ran on (RG_CPUS=1 -> <tag>.cpus.txt) for C10-3.
# Results go to results/c10/<test>/; an existing folder is never overwritten (the test is skipped). Analysis: host/analyze_c10.py.
set -uo pipefail
source "$(dirname "$0")/env.sh"
OUT=$RG_DIR/results/c10; mkdir -p "$OUT"
TESTS=${*:-test bench c4 c9 c9c}
ncpu=$(vm_ssh "pidin info" | grep -ci '^ *processor[0-9]')
[ "${ncpu:-0}" -ge 4 ] || { echo "ERROR: the VM has ${ncpu:-?} CPUs; start it with RG_VCPUS=4 (make vm-stop; RG_VCPUS=4 make vm-start; make deploy)"; exit 1; }
export RG_CPUS=1 RG_PIN=auto
{ echo "c10.sh $(date -Is) tests: $TESTS RG_VCPUS=$RG_VCPUS commit $(git -C "$RG_DIR" rev-parse --short HEAD 2>/dev/null)$(git -C "$RG_DIR" diff --quiet 2>/dev/null || echo ' (+ uncommitted changes)')"
  vm_ssh "pidin info; df -k /data"; } >> "$OUT/config.txt" 2>&1
# QNX Screen and vncserv keep running between runs (screen_view starts them once). Stop them so the first pinned screen_view
# restarts them with the safety-core mask (a copy started earlier without pinning ran on all 4 cores).
vm_ssh "slay -9 -f screen_view vncserv screen 2>/dev/null; i=0; while pidin ar | grep -v grep | grep -qE 'screen_view|vncserv|screen.conf' && [ \$i -lt 40 ]; do sleep 0.25; i=\$((i+1)); done; rm -f /dev/shmem/rg_disp; exit 0"
echo "c10.sh: Screen / vncserv stopped (restarted pinned by the first run)" >> "$OUT/config.txt"
for t in $TESTS; do
  D=$OUT/$t
  if [ -e "$D" ]; then echo "results/c10/$t exists: not overwritten, skipped"; continue; fi
  echo "== $t $(date -Is)" | tee -a "$OUT/${t}_run.log"
  case $t in
    test)  RG_PING=1 RG_AI=on RG_DEPTH=on bash "$RG_DIR/scripts/smoke.sh" "$D" ;;
    bench) RG_PING=1 RG_AI=on RG_DEPTH=on bash "$RG_DIR/scripts/bench.sh" 20 "$D" ;;
    c4)    RG_PING=1 RG_AI=on RG_DEPTH=on bash "$RG_DIR/scripts/c4.sh" 30 3 "$D" ;;
    c9)    bash "$RG_DIR/scripts/c9.sh" 30 3 "$D" ;;
    c9c)   bash "$RG_DIR/scripts/c9c.sh" 30 3 "$D" ;;
    c7)    RG_AI=on RG_DEPTH=on bash "$RG_DIR/scripts/c7.sh" 30 3 "$D" ;;
    c8)    RG_AI=on RG_DEPTH=on bash "$RG_DIR/scripts/c8.sh" 30 3 "$D" ;;
    *) echo "unknown test $t"; continue ;;
  esac 2>&1 | tee -a "$OUT/${t}_run.log"
  echo "== $t done $(date -Is) rc=${PIPESTATUS[0]}" | tee -a "$OUT/${t}_run.log"
done
python3 "$RG_DIR/host/analyze_c10.py" "$RG_DIR/results" | tee "$OUT/analysis_c10.md"
