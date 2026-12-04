#!/usr/bin/env bash
# Simple bench: isolated vs monolithic (rear view inside the infotainment process), same QNX VM, same code for the camera.
# Usage: bench.sh [n=20] [outdir=results/run/bench; the committed results/bench is the published measurement]     (n = gear-R events per condition; a few minutes in total, NOT a full re-measurement)
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-20}; OUT=${2:-$RG_DIR/results/run/bench}; rm -rf "$OUT"; mkdir -p "$OUT"
for cond in normal stop hang crash camcrash camspin camblock; do
  for mode in iso mono; do
    bash "$RG_DIR/scripts/run_test.sh" "$OUT" "${mode}_${cond}" bench "$mode" "$cond" "$N" 11
  done
done
python3 "$RG_DIR/host/analyze_bench.py" "$OUT" | tee "$OUT/bench.md"
