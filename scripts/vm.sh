#!/usr/bin/env bash
# Start/stop the QNX 8.0 QEMU VM created by scripts/setup_vm.sh.  Usage: vm.sh start|stop|ip
set -uo pipefail
source "$(dirname "$0")/env.sh"
source "$QNX_SDP/qnxsdp-env.sh" >/dev/null
cd "$RG_VM_DIR" || { echo "$RG_VM_DIR missing: run scripts/setup_vm.sh first"; exit 1; }
# The mkqnximage disk descriptor (output/disk-qemu.vmdk) has no "CID=" line, so QEMU's vmdk driver writes the new CID after the
# first "CID" it finds ("parentCID=") and the 512-byte descriptor grows by one line per boot until the extent line is cut off;
# the guest then sees an empty disk ("Can't mount /system ... Invalid argument"). Rewrite it in the standard form (CID line
# first, which QEMU then updates in place). The data (output/disk-qemu) is not touched.
fix_vmdk() {
  local d=output/disk-qemu.vmdk f=output/disk-qemu
  [ -f "$d" ] && [ -f "$f" ] || return 0
  if [ "$(grep -c '^parentCID=' "$d")" -le 1 ] && grep -q '^CID=' "$d" && grep -q '^RW [0-9]* FLAT "disk-qemu" 0' "$d"; then return 0; fi
  cp "$d" "$d.bak"
  printf '# Disk DescriptorFile\nversion=1\nencoding="UTF-8"\nCID=fffffffe\nparentCID=ffffffff\nisNativeSnapshot="no"\ncreateType="monolithicFlat"\n\n# Extent description\nRW %d FLAT "disk-qemu" 0\n' \
    $(( $(stat -c %s "$f") / 512 )) > "$d"
  echo "vm.sh: repaired $RG_VM_DIR/$d (old copy: $d.bak)"
}
case "${1:-start}" in
  start)
    fix_vmdk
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
