#!/usr/bin/env bash
# Install host-side prerequisites on Ubuntu 22.04+/WSL2 (needs sudo). The QNX SDP itself is NOT installed by this script:
# download QNX Software Development Platform 8.0 from QNX (free non-commercial license, requires a myQNX account) and install it
# (default location expected: ~/qnx800, override with QNX_SDP).
set -euo pipefail
sudo apt-get update
sudo apt-get install -y qemu-system-x86 qemu-utils libvirt-daemon-system libvirt-clients bridge-utils python3 openssh-client make
[ -f "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" ] || echo "WARNING: QNX SDP 8.0 not found at ${QNX_SDP:-$HOME/qnx800} (see README, Install)"
[ -e "$HOME/.ssh/id_ed25519.pub" ] || ssh-keygen -t ed25519 -N "" -f "$HOME/.ssh/id_ed25519"
ls /dev/kvm >/dev/null 2>&1 || echo "NOTE: /dev/kvm not available: the VM will run without KVM acceleration (slower; timing results less meaningful)"
echo "host prerequisites OK"
