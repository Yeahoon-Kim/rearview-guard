# Linux comparison: where the camera driver lives

Question: is the 2.0 s picture kept when the **camera driver itself** has a bug, and does it matter whether the driver is a kernel module or a user-space process? Measured with the same structure (supervisor / driver / rear view / display path), the same fault injection, and the same probe thresholds on three configurations. Raw logs and the harness are in the authors' research workspace; the Linux sources are in `linux-comparison/`.

| Configuration | crash (NULL pointer) | spin (endless loop) | block (lock held forever) | irqoff (interrupts off) |
|---|---|---|---|---|
| **QNX**: driver = user-space resource manager | 100% | 100% | 100% | no counterpart |
| **Linux user-space driver** (daemon) | 100% | 100% | 100% | - |
| **Linux kernel-module driver, default settings** | 100% | **0%** | **0%** | 0% (host reset needed) |
| **Linux kernel-module driver, hardened** (panic on oops/lockup, hardware watchdog, auto-reboot) | 100% | **90.0%** | **88.9%** | 90.0% |
| **Linux kernel-module driver, best effort `Lk_best`** (hardened + core pinning + immediate forced reboot on stall; supplementary, not pre-registered) | 100% | 96.7% | 100% | 100% |

Default-kernel 0% applies to synthetic faults shaped like a non-preemptible loop or a lock held forever, not to every kind of driver bug. Entries = share of gear-R events that got a fresh valid picture within 2.0 s; n = 90 per cell (30 episodes x 3 repetitions), R arrives at a random time 0.2 to 3.0 s after the fault.

What it shows and what it does not:
- The difference comes from **where the driver runs**, not from the OS brand: Linux with a user-space driver also reaches 100%. Linux can do this; it needs a deliberate design (user-space driver, supervisor) that QNX gives by default because every driver is a process. We do not claim "Linux cannot".
- With the driver inside the kernel, a spin or lock bug takes the whole machine down or stops it. The default configuration never recovered within the 8 s observation window (a lock bug gave no warning in 45 s; a spin only produced a soft-lockup message after about 28 s). The hardened configuration recovers by rebooting; the failures are R arriving while it reboots (reboot median 0.75 to 1.7 s in our VM, which boots faster than a real head unit; with 3 s extra start-up the hardened spin/block/irqoff results fell to 0 to 3% in a sensitivity run, n = 30).
- A crash (oops) in a kernel driver is survivable on Linux (100%): the kernel kills the offending task.
- The hardened configuration was designed by us (limits listed in `linux-comparison/README.md`); we used the smallest thresholds the kernel accepts and fed the watchdog only while healthy, but an independent Linux-kernel expert may do better. The NMI hard-lockup detector is not available in the nested-virtualization guest.

Limits: simulated driver faults (not real driver bugs), one machine, QNX and Linux runs shared the host CPU, timing in the low-millisecond range is not reliable on this VM, no real camera/display hardware.
