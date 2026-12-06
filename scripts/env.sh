# sourced by the other scripts. Override with environment variables.
QNX_SDP="${QNX_SDP:-$HOME/qnx800}"          # QNX Software Development Platform 8.0 install dir
RG_VM_DIR="${RG_VM_DIR:-$HOME/qnxvm}"       # mkqnximage VM directory (see scripts/setup_vm.sh)
RG_HOST_IP="${RG_HOST_IP:-192.168.122.1}"   # the host as seen from the VM (libvirt default network)
RG_VCPUS="${RG_VCPUS:-2}"                  # virtual CPUs for scripts/vm.sh start (2 or 4; see docs/install.md "Number of virtual CPUs")
RG_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SSH_OPTS=(-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10 -o BatchMode=yes)
vm_ip() { ( source "$QNX_SDP/qnxsdp-env.sh" >/dev/null; cd "$RG_VM_DIR" && mkqnximage --getip 2>/dev/null | tail -1 ); }
vm_ssh() { local ip; ip=$(vm_ip); [[ "$ip" =~ ^[0-9.]+$ ]] || { echo "VM not running: scripts/vm.sh start" >&2; return 1; }; ssh "${SSH_OPTS[@]}" -n "root@$ip" "$@"; }
RG_REMOTE=/data/home/root/rg
