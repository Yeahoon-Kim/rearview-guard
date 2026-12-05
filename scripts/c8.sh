#!/usr/bin/env bash
# C8 test (cam_drv restart by QNX PLMS instead of our supervisor). Usage: c8.sh [n=30] [reps=3] [outdir=results/run/c8; the committed results/c8 is the published measurement]
# Faults F-crash, F-spin, F-block (same injection as test C6); R at 0.2 to 3.0 s after the fault.
# Runs both restart configurations: plms (judged) and builtin (our own supervisor restart, for the side-by-side recovery time). PLMS is the default restart since 2026-12-05.
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-30}; REPS=${2:-3}; OUT=${3:-$RG_DIR/results/run/c8}; rm -rf "$OUT"; mkdir -p "$OUT"
bash "$RG_DIR/scripts/plms_put.sh" | tee "$OUT/plms_put.txt"
for rep in $(seq 1 "$REPS"); do
  for f in crash spin block; do
    for sup in plms builtin; do
      RG_SUP=$sup RG_PING=1 RG_TIMEOUT=$((N * 10 + 90)) bash "$RG_DIR/scripts/run_test.sh" "$OUT" "${sup}_${f}_r${rep}" c8 "$f" "$N" $((rep * 100 + 23))
    done
  done
done
python3 "$RG_DIR/host/analyze_c8.py" "$OUT" | tee "$OUT/analysis_c8.md"
