#!/usr/bin/env bash
# C9 test (AI distance on the same QNX computer; docs/concept.md C9, pre-registered). Usage: c9.sh [n=30] [reps=3] [outdir=results/run/c9]
# Conditions: N0 = AI off (RG_AI=off, baseline), N1 = AI on, healthy; AI faults A-crash, A-spin (raises itself to priority 45, budget
# stays), A-block, A-mem (allocates up to its RLIMIT_AS). Each episode: phase P1 (fault while the distance is shown: time to NO DISTANCE)
# and phase P2 (fault, then R at 0.2 to 3.0 s: T_img). Camera: the photo frame (RG_CAM=raw:.../ai/photo.raw) so that the detector has
# objects to find; if it is not on the VM, the default synthetic frame (then the AI mostly reports "no obstacle").
# The published measurement is copied to results/c9/ by hand (this script never writes into a committed results folder).
set -uo pipefail
source "$(dirname "$0")/env.sh"
export RG_DEPTH=off   # C9 is the configuration without the depth model (C9c adds it)
N=${1:-30}; REPS=${2:-3}; OUT=${3:-$RG_DIR/results/run/c9}; rm -rf "$OUT"; mkdir -p "$OUT"
PHOTO=$RG_REMOTE/ai/photo.raw
if vm_ssh "test -f $PHOTO"; then export RG_CAM="raw:$PHOTO"; else export RG_CAM=default; echo "NOTE: $PHOTO missing, using the synthetic camera frame"; fi
echo "RG_CAM=$RG_CAM N=$N REPS=$REPS" | tee "$OUT/config.txt"
vm_ssh "pidin info | head -4; df -k /data; ls -la $RG_REMOTE/ai_dist $RG_REMOTE/ai" >> "$OUT/config.txt" 2>&1
for rep in $(seq 1 "$REPS"); do
  for c in N0:none N1:none A-crash:crash A-spin:spin A-block:block A-mem:mem; do
    name=${c%%:*}; cond=${c#*:}; ai=on; [ "$name" = N0 ] && ai=off
    RG_AI=$ai RG_PING=1 RG_TIMEOUT=$((N * 16 + 120)) bash "$RG_DIR/scripts/run_test.sh" "$OUT" "${name}_r${rep}" c9 "$cond" "$N" $((rep * 100 + 29))
  done
done
vm_ssh "ls -la /data/var/dumper; df -k /data" > "$OUT/vm_after.txt" 2>&1
python3 "$RG_DIR/host/analyze_c9.py" "$OUT" | tee "$OUT/analysis_c9.md"
