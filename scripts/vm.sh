#!/usr/bin/env bash
# Start/stop the QNX 8.0 QEMU VM created by scripts/setup_vm.sh.  Usage: vm.sh start|stop|ip
# RG_VCPUS (scripts/env.sh): number of virtual CPUs for `start`. If it differs from the image's build value, the VM is started with the
# same QEMU command and only -smp changed (no image rebuild, /data kept); with 4 vCPUs also a boot image with CPU clusters (see cluster_ifs).
# See docs/install.md.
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
# With 4 vCPUs the stack pins the safety path to cores 0-1 and the AI to cores 2-3 (src/rg.h). QNX 8.0 accepts a runmask only if it matches a
# CPU cluster defined by the startup program, and the image's startup defines only "all CPUs" and one cluster per CPU. So a second boot image is
# made from the image's own IFS build file (output/build/ifs.build) with one change, `startup-x86 -c rgsafe:0x3,rgai:0xc`, into
# $RG_VM_DIR/rg_clusters/ifs.bin (mkifs from the SDP; output/ifs.bin, the disk and /data are not touched).
cluster_ifs() {
  local d=rg_clusters
  [ -s $d/ifs.bin ] && [ $d/ifs.bin -nt output/ifs.bin ] && [ $d/ifs.bin -nt output/build/ifs.build ] && grep -q 'rgsafe:0x3,rgai:0xc' $d/ifs.build && return 0
  mkdir -p $d/output && ln -sfn ../../output/build $d/output/build && ln -sfn ../../output/inc $d/output/inc && ln -sfn ../local $d/local || return 1
  sed -E 's/^(\s*startup-x86) /\1 -c rgsafe:0x3,rgai:0xc /' output/build/ifs.build > $d/ifs.build
  grep -q 'startup-x86 -c rgsafe:0x3,rgai:0xc' $d/ifs.build || return 1
  ( cd $d && mkifs ifs.build ifs.bin > mkifs.log 2>&1 ) && echo "vm.sh: built $RG_VM_DIR/$d/ifs.bin (boot image with CPU clusters rgsafe 0x3, rgai 0xc)"
}
case "${1:-start}" in
  start)
    fix_vmdk
    brctl show 2>/dev/null | grep -q '^virbr0' || virsh -c qemu:///system net-start default >/dev/null 2>&1 || true
    img=$(sed -n "s/^OPT_CPU='\([0-9]*\)'$/\1/p" local/options 2>/dev/null)
    [ "$RG_VCPUS" -ge 1 ] 2>/dev/null && [ "$RG_VCPUS" -le 4 ] || { echo "vm.sh: RG_VCPUS must be 1..4 (mkqnximage limit)"; exit 1; }
    if [ "$RG_VCPUS" = "${img:-$RG_VCPUS}" ] && [ "$RG_VCPUS" -lt 4 ]; then
      MKQNXIMAGE_NOPROMPT=1 setsid nohup mkqnximage --run=-h > output/run.log 2>&1 < /dev/null &
    else
      # RG_VCPUS differs from the image's build option (mkqnximage --cpu, OPT_CPU), or is 4. Changing OPT_CPU would make mkqnximage rebuild
      # the image (new disk: /data contents lost). OPT_CPU is used only as `-smp` in mkqnximage's QEMU command, so run that same command
      # (as mkqnximage last printed it into output/run.log; built from local/options if there is none yet) with only -smp changed.
      # With 4 vCPUs the boot image (IFS) is a second copy with two CPU clusters (cores 0-1, cores 2-3), see cluster_ifs(). No VM file is changed.
      [ -s output/qemu.pid ] && kill -0 "$(cat output/qemu.pid)" 2>/dev/null && { echo "vm.sh: the VM is already running (vm.sh stop first)"; exit 1; }
      cmd=$(sed -n 's/^QEMU Command: //p' output/run.log 2>/dev/null | tail -1)
      if [ -z "$cmd" ]; then
        opt() { sed -n "s/^$1='\(.*\)'$/\1/p" local/options; }
        cmd="qemu-system-x86_64 -smp $img --enable-kvm --cpu host -m $(opt OPT_RAM) -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 -netdev bridge,br=virbr0,id=net0 -device virtio-net-pci,netdev=net0,mac=$(opt OPT_MACADDR) -pidfile output/qemu.pid -nographic -kernel output/ifs.bin -serial file:output/qemu.out -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 -nographic $(cat output/build/qemu_options 2>/dev/null)"
      fi
      cmd=$(sed -E "s/ -smp [0-9]+ / -smp $RG_VCPUS /" <<< "$cmd")
      if [ "$RG_VCPUS" -ge 4 ]; then
        cluster_ifs || { echo "vm.sh: could not build the boot image with CPU clusters (see $RG_VM_DIR/rg_clusters/mkifs.log)"; exit 1; }
        cmd=$(sed -E "s# -kernel output/ifs.bin # -kernel rg_clusters/ifs.bin #" <<< "$cmd")
      fi
      rm -f output/qemu.out
      echo "QEMU Command: $cmd" > output/run_smp.log
      setsid nohup $cmd >> output/run_smp.log 2>&1 < /dev/null &
      echo "vm.sh: starting with $RG_VCPUS vCPUs (image value $img; same QEMU command as mkqnximage's except -smp$([ "$RG_VCPUS" -ge 4 ] && echo ' and the boot image with CPU clusters'); output/run_smp.log)"
    fi
    sleep 3
    for _ in $(seq 1 24); do ip=$(mkqnximage --getip 2>/dev/null | tail -1); [[ "$ip" =~ ^[0-9.]+$ ]] && break
      grep -q "Unable to configure networking" output/run.log 2>/dev/null && { echo "QEMU network not set up: run make setup-host (see docs/install.md, Troubleshooting)"; break; }; sleep 5; done
    echo "IP=${ip:-none} vCPUs=$RG_VCPUS";;
  stop) mkqnximage --stop;;
  ip) mkqnximage --getip 2>/dev/null | tail -1;;
  *) echo "usage: vm.sh start|stop|ip"; exit 1;;
esac
