#!/bin/sh
# Guest init (busybox). Kernel command line: rc.mode=user|kernel rc.hard=0|1 rc.hostport=<display UDP port> etc.
export PATH=/bin
mount -t proc proc /proc; mount -t sysfs sys /sys; mount -t devtmpfs dev /dev; mount -t tmpfs tmp /run; mkdir -p /dev/shm; mount -t tmpfs shm /dev/shm
ifconfig lo 127.0.0.1 up
ifconfig eth0 10.0.2.15 netmask 255.255.255.0 up
route add default gw 10.0.2.2
mount -t debugfs none /sys/kernel/debug 2>/dev/null
echo "RCINFO nmi_watchdog=$(cat /proc/sys/kernel/nmi_watchdog) preempt=$(cat /sys/kernel/debug/sched/preempt 2>/dev/null) softlockup_panic=$(cat /proc/sys/kernel/softlockup_panic) panic_on_oops=$(cat /proc/sys/kernel/panic_on_oops) hung_panic=$(cat /proc/sys/kernel/hung_task_panic) hung_to=$(cat /proc/sys/kernel/hung_task_timeout_secs) wdthresh=$(cat /proc/sys/kernel/watchdog_thresh) panic=$(cat /proc/sys/kernel/panic)"
MODE=user; HARD=0; BD=0
for x in $(cat /proc/cmdline); do case $x in rc.mode=*) MODE=${x#rc.mode=};; rc.hard=*) HARD=${x#rc.hard=};; rc.bootdelay=*) BD=${x#rc.bootdelay=};; esac; done
[ "$BD" != 0 ] && sleep $BD     # for the slow-boot sensitivity test (default 0)
if [ "$MODE" = kernel ]; then insmod /lib/rccam.ko; fi
if [ "$HARD" != 0 ]; then
  echo 1 > /proc/sys/kernel/sysrq
  echo 1 > /proc/sys/kernel/hung_task_timeout_secs
  echo 1 > /proc/sys/kernel/watchdog_thresh
  insmod /lib/i6300esb.ko heartbeat=1
fi
echo "RCINFO2 hung_to=$(cat /proc/sys/kernel/hung_task_timeout_secs) wdthresh=$(cat /proc/sys/kernel/watchdog_thresh) mode=$MODE hard=$HARD"
rc6_hb &
while true; do rc6_sup $MODE $HARD; sleep 0.1; done &
rc6_drv &
while true; do sleep 3600; done
