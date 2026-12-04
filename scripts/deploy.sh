#!/usr/bin/env bash
# Copy the built binaries to the VM (/data/home/root/rg/) and stop any old stack there.
set -euo pipefail
source "$(dirname "$0")/env.sh"
[ -d "$RG_DIR/build" ] || bash "$RG_DIR/scripts/build.sh"
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start"; exit 1; }
vm_ssh "slay -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog 2>/dev/null; sleep 0.3; slay -9 -f supervisor gear_svc cam_drv rear_view infotainment rg_test hog 2>/dev/null; mkdir -p $RG_REMOTE; exit 0"
scp "${SSH_OPTS[@]}" "$RG_DIR"/build/* "root@$ip:$RG_REMOTE/" >/dev/null
echo "deployed to $ip:$RG_REMOTE"
