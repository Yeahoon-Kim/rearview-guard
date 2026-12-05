#!/usr/bin/env bash
# Quick pass/fail check (about 2 minutes): isolated stack survives infotainment freeze, monolithic baseline does not,
# camera loss gives a warning <= 500 ms and no stale picture. Usage: smoke.sh [outdir]. Restart of cam_drv: RG_SUP (default plms).
set -uo pipefail
source "$(dirname "$0")/env.sh"
OUT=${1:-$RG_DIR/results/smoke}; rm -rf "$OUT"; mkdir -p "$OUT"
bash "$RG_DIR/scripts/run_test.sh" "$OUT" iso_stop bench iso stop 5 3 || exit 1
bash "$RG_DIR/scripts/run_test.sh" "$OUT" mono_stop bench mono stop 5 3 || exit 1
bash "$RG_DIR/scripts/run_test.sh" "$OUT" dead_B_r1 c4 dead B 3 3 || exit 1
python3 "$RG_DIR/host/analyze_bench.py" "$OUT"
python3 "$RG_DIR/host/analyze_c4.py" "$OUT"
echo "restart service (who started the running cam_drv):"; grep -h "^PAR end" "$OUT"/*.drv.txt
python3 "$RG_DIR/host/smoke_check.py" "$OUT"
