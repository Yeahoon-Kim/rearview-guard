#!/usr/bin/env bash
# C9c test (depth distance added next to the AI detection; docs/concept.md C9c, pre-registered). Usage: c9c.sh [n=30] [reps=3] [outdir=results/run/c9c]
# Conditions: D0 = both AIs off (RG_AI=off RG_DEPTH=off, baseline), D1 = both on, healthy; ai_depth faults (ai_dist runs untouched):
# D-crash, D-spin (every depth compute thread raises itself to priority 45; the SCHED_SPORADIC budget stays), D-block, D-mem (allocates up to
# its RLIMIT_AS). Each episode: phase P1 (fault while depth results are shown: time to "no depth distance") and phase P2 (fault, then R at
# 0.2 to 3.0 s: T_img). Camera: the synthetic scene (RG_CAM=scene: a floor and a wall that comes closer), so that depth has something to
# measure; no photo or recorded video is used. Host-side watch as in C7 / C9b: every run has a time limit; after each run the VM must answer
# ssh, otherwise this is recorded in vm_events.txt and the VM is restarted and re-deployed (the depth model lives in RAM and needs the deploy).
# Before the runs, the scheduling of every ai_depth thread is sampled from the kernel (rg_ctl threads: normal and during D-spin) -> threads.txt.
# The published measurement is copied to results/c9c/ by hand (this script never writes into a committed results folder).
set -uo pipefail
source "$(dirname "$0")/env.sh"
N=${1:-30}; REPS=${2:-3}; OUT=${3:-$RG_DIR/results/run/c9c}; rm -rf "$OUT"; mkdir -p "$OUT"
export RG_CAM=${RG_C9C_CAM:-scene}
vm_ok() { local ip; ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || return 1; timeout 20 ssh "${SSH_OPTS[@]}" -n "root@$ip" true; }
vm_ssh "test -x $RG_REMOTE/ai_depth && test -s /dev/shmem/$(grep -o '"rg_depth_[0-9x]*"' "$RG_DIR/src/rg.h" | tr -d '"').bin" \
  || { echo "ERROR: ai_depth or its model is missing on the VM (scripts/build_ncnn.sh omp; make build deploy RG_DEPTH=on)"; exit 1; }
echo "RG_CAM=$RG_CAM N=$N REPS=$REPS" | tee "$OUT/config.txt"
vm_ssh "pidin info | head -4; df -k /data; ls -la $RG_REMOTE/ai_depth $RG_REMOTE/ai_dist /dev/shmem/rg_depth*" >> "$OUT/config.txt" 2>&1
# thread evidence (kernel-sampled at priority 60): ai_depth healthy, ai_dist, ai_depth during D-spin
R=$RG_REMOTE/rg_ctl
timeout 120 ssh "${SSH_OPTS[@]}" -n "root@$(vm_ip)" "slay -9 -f plms supervisor gear_svc cam_drv rear_view infotainment screen_view ai_dist ai_depth dist_tx can_vloop 2>/dev/null; sleep 0.5; \
  RG_CAM=$RG_CAM RG_SCREEN=${RG_SCREEN:-auto} RG_AI=on RG_DEPTH=on nohup $RG_REMOTE/supervisor iso 0 $RG_HOST_IP plms </dev/null >/dev/null 2>&1 & sleep 15; $R gear R; sleep 2; \
  echo '# healthy ai_depth (gear R)'; $R threads depth 200 10; echo '# ai_dist'; $R threads ai 200 10; \
  echo '# ai_depth during D-spin (rg_ctl depth spin, sampled 1 s later)'; $R depth spin; sleep 1; $R threads depth 200 10; \
  echo '# ai_depth log (inherited policy before the explicit set, D-spin)'; grep -E 'inherited|sched:|FAULT|loaded' /tmp/rg_ai_depth.log | tail -12; $R gear D; exit 0" > "$OUT/threads.txt" 2>&1
bash "$RG_DIR/scripts/stackstop.sh" >/dev/null 2>&1
TL=$((N * 32 + 180))
for rep in $(seq 1 "$REPS"); do
  for c in D0:none D1:none D-crash:crash D-spin:spin D-block:block D-mem:mem; do
    name=${c%%:*}; cond=${c#*:}; on=on; [ "$name" = D0 ] && on=off; TAG="${name}_r${rep}"; t0=$(date +%s)
    RG_AI=$on RG_DEPTH=$on RG_PING=1 RG_TIMEOUT=$TL bash "$RG_DIR/scripts/run_test.sh" "$OUT" "$TAG" c9c "$cond" "$N" $((rep * 100 + 37)); rc=$?
    [ $rc = 124 ] && echo "$(date -Is) $TAG run exceeded the host time limit ($TL s), ssh cut" >> "$OUT/vm_events.txt"
    ok=0; for i in 1 2 3 4; do vm_ok && { ok=1; break; }; sleep 10; done
    if [ $ok = 0 ]; then
      echo "$(date -Is) $TAG VM did not answer ssh for about 2 min after the run (started $(date -d @$t0 -Is)) -> VM restarted" >> "$OUT/vm_events.txt"
      bash "$RG_DIR/scripts/vm.sh" stop; sleep 3; bash "$RG_DIR/scripts/vm.sh" start; sleep 5; RG_DEPTH=on bash "$RG_DIR/scripts/deploy.sh"
    fi
  done
done
[ -f "$OUT/vm_events.txt" ] || echo "none" > "$OUT/vm_events.txt"
vm_ssh "ls -la /data/var/dumper; df -k /data; pidin info | head -3" > "$OUT/vm_after.txt" 2>&1
python3 "$RG_DIR/host/analyze_c9c.py" "$OUT" | tee "$OUT/analysis_c9c.md"
