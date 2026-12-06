#!/usr/bin/env bash
# One-line demo:  make demo     (needs: VM running, `make build deploy` done; opens nothing by itself)
# Starts the host viewer (http://localhost:7831), then walks through the faults. Watch the browser page and this terminal.
# DEMO_PAUSE=seconds per step (default 4). RG_SUP=plms (default: QNX PLMS restarts the camera driver) or builtin (the supervisor does).
set -uo pipefail
source "$(dirname "$0")/env.sh"
P=${DEMO_PAUSE:-4}
step() { echo; echo "=== $*"; }
ctl() { vm_ssh "$RG_REMOTE/rg_ctl $*"; }
start_stack() { vm_ssh "slay -9 -f plms 2>/dev/null; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.5; RG_CAM=${RG_CAM:-default} RG_SCREEN=${RG_SCREEN:-auto} RG_AI=${RG_AI:-auto} RG_DEPTH=${RG_DEPTH:-auto} nohup $RG_REMOTE/supervisor $1 0 $RG_HOST_IP ${RG_SUP:-plms} </dev/null >/dev/null 2>&1 & sleep 1.5; exit 0"; }
python3 "$RG_DIR/host/viewer.py" --text & V=$!
trap 'kill $V 2>/dev/null; bash "$RG_DIR/scripts/stackstop.sh" >/dev/null 2>&1' EXIT
sleep 1
echo ">>> open http://localhost:7831 in a browser (rear display). Rules: picture <= 2.0 s after R, never an old picture."
[ "${RG_SCREEN:-auto}" != off ] && echo ">>> QNX Screen output in the VM (RG_SCREEN=${RG_SCREEN:-auto}): any VNC viewer to $(vm_ip):5900, or python3 host/rfb_grab.py $(vm_ip) 5900 shot.png"

step "1. ISOLATED stack up (gear_svc, cam_drv, rear_view, infotainment as separate processes)"
start_stack iso; ctl status
step "2. Normal: gear R -> picture appears"; ctl gear R; sleep "$P"; ctl gear D; sleep 1
step "3. Infotainment FROZEN (SIGSTOP). Gear R -> picture still appears"; ctl info stop; sleep 0.5; ctl gear R; sleep "$P"; ctl gear D; ctl info cont; sleep 1
step "4. Infotainment CRASH (SIGKILL) and endless loop (CPU hog). Gear R -> picture still appears"
ctl info crash; sleep 0.5; ctl gear R; sleep "$P"; ctl gear D; sleep 5; ctl info hang; sleep 0.5; ctl gear R; sleep "$P"; ctl gear D; sleep 1
step "5. Camera DRIVER faults while driving in reverse (driver is a process: crash / endless loop / blocked -> the supervisor kills a stalled driver and QNX PLMS restarts it; with RG_SUP=builtin the supervisor restarts it)"
ctl gear R; sleep 2; for f in crash spin block; do echo "-- cam $f"; ctl cam $f; sleep 2.5; done; ctl gear D; sleep 1
step "6. Camera gives no fresh picture (driver frozen, restart blocked): NO old picture, warning within 500 ms"
ctl latch on; ctl gear R; sleep 2; echo "-- cam freeze"; ctl cam freeze; sleep "$P"; echo "-- release: driver restarts, picture returns"; ctl latch off; sleep 2; ctl gear D; sleep 1
step "7. Camera sends fresh-looking but BLACK frames (content fault): rejected + warning"
ctl latch on; ctl gear R; sleep 2; ctl cam black; sleep "$P"; ctl latch off; ctl gear D; sleep 1
step "8. For comparison: MONOLITHIC baseline (rear view inside the infotainment process). Infotainment frozen -> no picture within 2.0 s"
bash "$RG_DIR/scripts/stackstop.sh" >/dev/null; start_stack mono; ctl info stop; sleep 0.5; ctl gear R; sleep 6; ctl gear D
echo; echo "Demo finished."
