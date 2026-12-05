#!/usr/bin/env bash
# C9b control test (docs/concept.md C9b, pre-registered): the AI INSIDE rear_view (RG_AI=inline: rear_view_inline runs the same NanoDet
# code in its own sending thread; no ai_dist process, no budget, no memory cap). Same harness, phases, camera picture and fault hooks as
# C9 (scripts/c9.sh): I-N1 = no fault, I-crash, I-spin (raises itself to priority 45, stops itself after 3 s), I-block.
# Phase 2: fault, then R at 0.2 to 3.0 s (random); T_img as in C9. Usage: c9b.sh [n=30] [reps=1] [outdir=results/run/c9b]
# Host-side watch (as in C7): every run has a time limit; after each run the VM must answer ssh, otherwise this is recorded in
# vm_events.txt and the VM is restarted. The published measurement is copied to results/c9b/ by hand.
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-30}; REPS=${2:-1}; OUT=${3:-$RG_DIR/results/run/c9b}; rm -rf "$OUT"; mkdir -p "$OUT"
vm_ok() { local ip; ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || return 1; timeout 20 ssh "${SSH_OPTS[@]}" -n "root@$ip" true; }
PHOTO=$RG_REMOTE/ai/photo.raw
if vm_ssh "test -f $PHOTO"; then export RG_CAM="raw:$PHOTO"; else export RG_CAM=default; echo "NOTE: $PHOTO missing, using the synthetic camera frame"; fi
vm_ssh "test -x $RG_REMOTE/rear_view_inline" || { echo "ERROR: $RG_REMOTE/rear_view_inline missing (make build deploy with the AI installed)"; exit 1; }
echo "RG_CAM=$RG_CAM N=$N REPS=$REPS RG_AI=inline" | tee "$OUT/config.txt"
vm_ssh "pidin info | head -4; df -k /data; ls -la $RG_REMOTE/rear_view_inline $RG_REMOTE/rear_view $RG_REMOTE/ai; ls -la /data/var/dumper" >> "$OUT/config.txt" 2>&1
for rep in $(seq 1 "$REPS"); do
  for c in I-N1:none I-crash:crash I-spin:spin I-block:block; do
    name=${c%%:*}; cond=${c#*:}; TAG="${name}_r${rep}"; t0=$(date +%s)
    RG_AI=inline RG_PING=1 RG_TIMEOUT=$((N * 16 + 120)) bash "$RG_DIR/scripts/run_test.sh" "$OUT" "$TAG" c9 "$cond" "$N" $((rep * 100 + 29)); rc=$?
    [ $rc = 124 ] && echo "$(date -Is) $TAG run exceeded the host time limit ($((N * 16 + 120)) s), ssh cut" >> "$OUT/vm_events.txt"
    ok=0; for i in 1 2 3 4; do vm_ok && { ok=1; break; }; sleep 10; done
    if [ $ok = 0 ]; then
      echo "$(date -Is) $TAG VM did not answer ssh for about 2 min after the run (started $(date -d @$t0 -Is)) -> VM restarted" >> "$OUT/vm_events.txt"
      bash "$RG_DIR/scripts/vm.sh" stop; sleep 3; bash "$RG_DIR/scripts/vm.sh" start; sleep 5; bash "$RG_DIR/scripts/deploy.sh"
    fi
  done
done
[ -f "$OUT/vm_events.txt" ] || echo "none" > "$OUT/vm_events.txt"
vm_ssh "ls -la /data/var/dumper; df -k /data" > "$OUT/vm_after.txt" 2>&1
python3 "$RG_DIR/host/analyze_c9b.py" "$OUT" "$RG_DIR/results/c9" | tee "$OUT/analysis_c9b.md"
