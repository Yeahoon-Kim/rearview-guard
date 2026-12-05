#!/usr/bin/env bash
# Install host-side prerequisites on Ubuntu 22.04+/WSL2 (needs sudo). The QNX SDP itself is NOT installed by this script:
# download QNX Software Development Platform 8.0 from QNX (free non-commercial license, requires a myQNX account) and install it
# (default location expected: ~/qnx800, override with QNX_SDP).
set -euo pipefail
sudo apt-get update
sudo apt-get install -y qemu-system-x86 qemu-utils libvirt-daemon-system libvirt-clients bridge-utils python3 openssh-client make
# QEMU's bridge helper must be setuid root and bridge.conf must allow virbr0 (an apt upgrade of qemu resets the setuid bit)
BH=/usr/lib/qemu/qemu-bridge-helper
[ -u "$BH" ] || sudo chmod u+s "$BH"
sudo mkdir -p /etc/qemu; grep -qs '^allow virbr0' /etc/qemu/bridge.conf || echo 'allow virbr0' | sudo tee -a /etc/qemu/bridge.conf >/dev/null
sudo virsh -c qemu:///system net-start default >/dev/null 2>&1 || true   # libvirt default network (virbr0, 192.168.122.1)
for g in kvm libvirt; do id -nG | grep -qw "$g" || { sudo usermod -aG "$g" "$USER"; echo "NOTE: added $USER to group $g: restart the shell (wsl --shutdown) before make vm-start"; }; done
[ -f "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" ] || echo "WARNING: QNX SDP 8.0 not found at ${QNX_SDP:-$HOME/qnx800} (see README, Install)"
[ -f "${QNX_SDP:-$HOME/qnx800}/target/qnx/x86_64/usr/sbin/plms" ] || echo "WARNING: QNX PLMS not found in the SDP (packages com.qnx.qnx800.target.qplms and .qplms.utils); make deploy needs it by default, or use RG_SUP=builtin (see docs/install.md)"
[ -e "$HOME/.ssh/id_ed25519.pub" ] || ssh-keygen -t ed25519 -N "" -f "$HOME/.ssh/id_ed25519"
ls /dev/kvm >/dev/null 2>&1 || echo "NOTE: /dev/kvm not available: the VM will run without KVM acceleration (slower; timing results less meaningful)"
echo "host prerequisites OK"
