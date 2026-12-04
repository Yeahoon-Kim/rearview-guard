#!/usr/bin/env bash
# C4 test (stale picture -> no old frame, warning within 500 ms). Usage: c4.sh [n=30] [reps=3] [outdir=results/run/c4; the committed results/c4 is the published measurement]
# Conditions: latched faults dead/freeze/block/black/corrupt x timing A (fault, then R) and B (R, then fault); healthy control none/A;
# self-healing rows freeze_auto/crash_auto (B) are informative. Each chunk is a separate short VM run (a few minutes).
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-30}; REPS=${2:-3}; OUT=${3:-$RG_DIR/results/run/c4}; rm -rf "$OUT"; mkdir -p "$OUT"
for rep in $(seq 1 "$REPS"); do
  for spec in dead:A dead:B freeze:A freeze:B block:A block:B black:A black:B corrupt:A corrupt:B none:A freeze_auto:B crash_auto:B; do
    f=${spec%:*}; t=${spec#*:}
    bash "$RG_DIR/scripts/run_test.sh" "$OUT" "${f}_${t}_r${rep}" c4 "$f" "$t" "$N" $((rep*100+7))
  done
done
python3 "$RG_DIR/host/analyze_c4.py" "$OUT" | tee "$OUT/analysis_c4.md"
