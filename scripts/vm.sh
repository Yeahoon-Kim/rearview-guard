#!/usr/bin/env bash
# Start/stop the QNX 8.0 QEMU VM created by scripts/setup_vm.sh.  Usage: vm.sh start|stop|ip
set -uo pipefail
source "$(dirname "$0")/env.sh"
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
cd "$RG_VM_DIR" || { echo "$RG_VM_DIR missing: run scripts/setup_vm.sh first"; exit 1; }
case "${1:-start}" in
  start)
    brctl show 2>/dev/null | grep -q '^virbr0' || virsh -c qemu:///system net-start default >/dev/null 2>&1 || true
    MKQNXIMAGE_NOPROMPT=1 setsid nohup mkqnximage --run=-h > output/run.log 2>&1 < /dev/null &
    sleep 3
    for _ in $(seq 1 24); do ip=$(mkqnximage --getip 2>/dev/null | tail -1); [[ "$ip" =~ ^[0-9.]+$ ]] && break
      grep -q "Unable to configure networking" output/run.log 2>/dev/null && { echo "QEMU network not set up: run make setup-host (see docs/install.md, Troubleshooting)"; break; }; sleep 5; done
    echo "IP=${ip:-none}";;
  stop) mkqnximage --stop;;
  ip) mkqnximage --getip 2>/dev/null | tail -1;;
  *) echo "usage: vm.sh start|stop|ip"; exit 1;;
esac
