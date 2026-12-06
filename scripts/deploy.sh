#!/usr/bin/env bash
# Copy the built binaries to the VM (/data/home/root/rg/) and stop any old stack there.
# Default (RG_SUP=plms): also copy QNX PLMS from the installed SDP (scripts/plms_put.sh), which restarts cam_drv.
# RG_SUP=builtin: skip PLMS; the supervisor restarts cam_drv itself.
# QNX Screen output (scripts/screen_put.sh): RG_SCREEN=auto (default, copied if the SDP has it), on (required), off (skipped).
# AI distance (scripts/ai_put.sh): RG_AI=auto (default, model copied from ~/dl if ai_dist was built), on (required), off (skipped).
# Depth distance (scripts/depth_put.sh): RG_DEPTH=auto (default, model copied into the VM's RAM file system /dev/shmem), on, off.
set -euo pipefail
source "$(dirname "$0")/env.sh"
SUP="${RG_SUP:-plms}"
case "$SUP" in plms|builtin) ;; *) echo "RG_SUP must be plms (default) or builtin" >&2; exit 2;; esac
[ -d "$RG_DIR/build" ] || bash "$RG_DIR/scripts/build.sh"
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start"; exit 1; }
vm_ssh "slay -9 -f plms 2>/dev/null; slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog plms screen_view ai_dist ai_depth dist_tx can_vloop rear_view_inline 2>/dev/null; sleep 0.5; mkdir -p $RG_REMOTE; exit 0"
# /data is a small qnx6 partition (about 63 MB, about 16 to 24 MB free) that gives back the space of deleted or overwritten files only after
# `sync`, and a copy into a full partition can leave a damaged binary. So each file is copied only if its checksum (cksum) differs, the old
# copy is removed and synced first, and every copy is verified afterwards.
rsum() { vm_ssh "cd $RG_REMOTE 2>/dev/null && cksum $(cd "$RG_DIR/build" && echo *) 2>/dev/null; exit 0" | awk '{print $1, $2, $3}'; }
lsum() { (cd "$RG_DIR/build" && for f in *; do echo "$(cksum < "$f" | awk '{print $1, $2}') $f"; done); }
changed() { comm -23 <(lsum | sort) <(rsum | sort) | awk '{print $3}'; }
todo=$(changed)
for f in $todo; do
  vm_ssh "rm -f $RG_REMOTE/$f; sync; exit 0"
  scp "${SSH_OPTS[@]}" "$RG_DIR/build/$f" "root@$ip:$RG_REMOTE/" >/dev/null || { echo "ERROR: copying $f to the VM failed (VM /data full? df -k /data)" >&2; exit 1; }
done
vm_ssh "sync; exit 0"
bad=$(changed); [ -z "$bad" ] || { echo "ERROR: damaged copy of $bad on the VM; free space on the VM /data (df -k /data) and run make deploy again" >&2; exit 1; }
echo "deployed to $ip:$RG_REMOTE ($(echo $todo | wc -w) changed files copied, $(vm_ssh "df -k /data | tail -1" | awk '{print $4}') KB free on /data)"
if [ "$SUP" = plms ]; then bash "$RG_DIR/scripts/plms_put.sh"; else echo "RG_SUP=builtin: PLMS not copied (the supervisor restarts cam_drv)"; fi
bash "$RG_DIR/scripts/screen_put.sh"
bash "$RG_DIR/scripts/ai_put.sh"
bash "$RG_DIR/scripts/depth_put.sh"
