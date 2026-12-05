#!/usr/bin/env bash
# Copy the built binaries to the VM (/data/home/root/rg/) and stop any old stack there.
# Default (RG_SUP=plms): also copy QNX PLMS from the installed SDP (scripts/plms_put.sh), which restarts cam_drv.
# RG_SUP=builtin: skip PLMS; the supervisor restarts cam_drv itself.
# QNX Screen output (scripts/screen_put.sh): RG_SCREEN=auto (default, copied if the SDP has it), on (required), off (skipped).
# AI distance (scripts/ai_put.sh): RG_AI=auto (default, model copied from ~/dl if ai_dist was built), on (required), off (skipped).
set -euo pipefail
source "$(dirname "$0")/env.sh"
SUP="${RG_SUP:-plms}"
case "$SUP" in plms|builtin) ;; *) echo "RG_SUP must be plms (default) or builtin" >&2; exit 2;; esac
[ -d "$RG_DIR/build" ] || bash "$RG_DIR/scripts/build.sh"
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start"; exit 1; }
vm_ssh "slay -9 -f plms 2>/dev/null; slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.5; mkdir -p $RG_REMOTE; exit 0"
scp "${SSH_OPTS[@]}" "$RG_DIR"/build/* "root@$ip:$RG_REMOTE/" >/dev/null
echo "deployed to $ip:$RG_REMOTE"
if [ "$SUP" = plms ]; then bash "$RG_DIR/scripts/plms_put.sh"; else echo "RG_SUP=builtin: PLMS not copied (the supervisor restarts cam_drv)"; fi
bash "$RG_DIR/scripts/screen_put.sh"
bash "$RG_DIR/scripts/ai_put.sh"
