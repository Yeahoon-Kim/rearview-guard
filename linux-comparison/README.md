# Linux comparison kit (driver fault: inside the kernel vs. outside)

This folder is the Linux side of the "where does the camera driver live" comparison quoted in the top-level README. It is **research code kept as it was used for the measurements**: it needs a Linux host with QEMU/KVM, root, and about 207 MB of Ubuntu kernel packages downloaded by `prep_guest_files.sh` / `prep_modules.sh`. Some source comments are in Korean. It is not part of `make demo|test|bench`.

What it builds (all inside QEMU guests, one new guest boot per episode, `-smp 2`):
- **L-user**: the same rear-view structure on Linux with the camera as a user-space daemon (SCHED_FIFO, same relative priorities as the QNX build) - the control that separates "OS" from "driver placement".
- **L-kernel**: the camera driver as a kernel module (`km/rccam.c`, `/dev/rccam0`); two settings: Ubuntu defaults, and a hardened one (`oops=panic`, soft-lockup/hung-task panic with 1 s thresholds, i6300esb hardware watchdog fed only while the supervisor is healthy, `panic=-1` auto reboot).
- Faults: crash (NULL dereference), spin (endless loop, not preemptible), block (hold the frame lock forever), irqoff (interrupts off, Linux kernel only; no QNX counterpart because user-space code cannot do it).
- Same supervisor thresholds as QNX (100 ms probe, 300 ms stall), same R timing (R at fault + U(0.2, 3.0) s), same metric (R to first fresh valid frame, <= 2.0 s).

Run: see the header of `run6.py`, `run_all6.sh`; typical: `bash prep_guest_files.sh; bash prep_modules.sh; bash build_module.sh; bash build_guest.sh; python3 run6.py --cfg Luser|Lk_def|Lk_hard --fault crash|spin|block|irqoff --n 30 --rep 1`. Result summary: the top-level README and `docs/linux_comparison.md`.

License: `km/rccam.c` is GPL-2.0-only (kernel module, see `km/LICENSE-GPL-2.0.md`); the other files here are MIT like the rest of the repository.
