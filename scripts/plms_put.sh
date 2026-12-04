#!/usr/bin/env bash
# C8 only: copy QNX PLMS (plms, plmsctrl, libplms.so.1 from the installed SDP; they are not in the mkqnximage VM image) and our
# PLMS configuration (scripts/rg_plms.cfg) to the VM, then dry-run (-d) the configuration. Nothing from the SDP is stored in this repository.
set -euo pipefail
source "$(dirname "$0")/env.sh"
T="$QNX_SDP/target/qnx/x86_64"
for f in "$T/usr/sbin/plms" "$T/usr/sbin/plmsctrl" "$T/usr/lib/libplms.so.1"; do [ -f "$f" ] || { echo "missing $f (QNX SDP 8.0 PLMS)"; exit 1; }; done
ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start"; exit 1; }
vm_ssh "mkdir -p $RG_REMOTE"
scp "${SSH_OPTS[@]}" "$T/usr/sbin/plms" "$T/usr/sbin/plmsctrl" "$T/usr/lib/libplms.so.1" "$RG_DIR/scripts/rg_plms.cfg" "root@$ip:$RG_REMOTE/" >/dev/null
vm_ssh "cd $RG_REMOTE && chmod +x plms plmsctrl && LD_LIBRARY_PATH=$RG_REMOTE ./plms -d $RG_REMOTE/rg_plms.cfg; echo plms_dry_run_rc=\$?"
