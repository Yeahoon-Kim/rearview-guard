#!/usr/bin/env bash
# Copy QNX PLMS (Process Launcher and Monitor Service: plms, plmsctrl, libplms.so.1) from the installed QNX SDP 8.0 to the VM,
# together with our PLMS configuration (scripts/rg_plms.cfg), then dry-run (-d) the configuration on the VM.
# Called by `make deploy` (PLMS restarts cam_drv by default) and by `make c8`. PLMS is not part of the mkqnximage VM image, and
# nothing from the SDP is stored in this repository. In the SDP, PLMS comes from the packages com.qnx.qnx800.target.qplms
# (plms, libplms) and com.qnx.qnx800.target.qplms.utils (plmsctrl).
set -euo pipefail
source "$(dirname "$0")/env.sh"
T="$QNX_SDP/target/qnx/x86_64"
miss=0
for f in "$T/usr/sbin/plms" "$T/usr/sbin/plmsctrl" "$T/usr/lib/libplms.so.1"; do [ -f "$f" ] || { echo "ERROR: missing $f" >&2; miss=1; }; done
if [ $miss = 1 ]; then
  cat >&2 <<EOF
ERROR: QNX PLMS was not found in the QNX SDP at $QNX_SDP (set QNX_SDP if the SDP is elsewhere).
  Rearview Guard lets QNX PLMS restart the camera driver by default. Install the SDP packages
  com.qnx.qnx800.target.qplms and com.qnx.qnx800.target.qplms.utils with the QNX Software Center,
  or use the own-supervisor restart instead:  RG_SUP=builtin make deploy  (and RG_SUP=builtin for demo/test/bench/c4/c7).
EOF
  exit 1
fi
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start" >&2; exit 1; }
vm_ssh "mkdir -p $RG_REMOTE"
scp "${SSH_OPTS[@]}" "$T/usr/sbin/plms" "$T/usr/sbin/plmsctrl" "$T/usr/lib/libplms.so.1" "$RG_DIR/scripts/rg_plms.cfg" "root@$ip:$RG_REMOTE/" >/dev/null
out=$(vm_ssh "cd $RG_REMOTE && chmod +x plms plmsctrl && LD_LIBRARY_PATH=$RG_REMOTE ./plms -d $RG_REMOTE/rg_plms.cfg; echo plms_dry_run_rc=\$?")
echo "$out"
grep -q '^plms_dry_run_rc=0$' <<<"$out" || { echo "ERROR: PLMS dry run of rg_plms.cfg failed on the VM (see above)" >&2; exit 1; }
echo "PLMS copied to $ip:$RG_REMOTE (configuration dry run OK)"
