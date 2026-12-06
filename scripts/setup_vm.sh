#!/usr/bin/env bash
# Create the QNX 8.0 x86_64 QEMU VM with mkqnximage (from the SDP). No graphics, 2 CPUs (scripts/vm.sh start can run it with RG_VCPUS=4 without rebuilding), 1 GB RAM, your ssh key for root.
# Result: $RG_VM_DIR (default ~/qnxvm). Then: make vm-start
set -euo pipefail
source "$(dirname "$0")/env.sh"
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
[ -d "$RG_VM_DIR" ] && { echo "$RG_VM_DIR exists, nothing to do"; exit 0; }
mkdir -p "$RG_VM_DIR"; cd "$RG_VM_DIR"
mkqnximage --type=qemu --arch=x86_64 --graphics=no --cpu=2 --ram=1G --data-size=60 --ssh-ident="$HOME/.ssh/id_ed25519.pub" --build
echo "VM image built in $RG_VM_DIR"
