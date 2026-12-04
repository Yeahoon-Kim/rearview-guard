# Rearview Guard

**A rear-camera safety path on QNX that keeps the picture on time - and honest - when the infotainment software or the camera driver fails.**

Backup-camera rules (FMVSS 111) require the rear picture within **2.0 seconds** of shifting into reverse. Recalls for rear cameras that came up late, froze, or showed old pictures keep happening in the millions of vehicles, usually because the camera path shares a fate with the head unit. Rearview Guard is a small reference design plus a measurement kit, running on a QNX 8.0 virtual machine:

- the camera driver, the gear signal, the rear-view application, the supervisor and the infotainment simulator are **separate QNX processes** (the driver is a resource manager, not kernel code);
- the rear view shows **only fresh, valid frames** (captured within 200 ms, new sequence number, valid checksum, not black) and otherwise raises a **"camera fault" warning within 500 ms** (measured about 250 ms) instead of showing an old picture;
- a supervisor at priority 50 restarts any process that dies and kills a driver that is alive but silent (100 ms probe, 300 ms stall decision);
- fault-injection tools and a bench compare it with a **monolithic baseline** where the rear view lives inside the infotainment process.

## The claim (and what we do not claim)
> Even when the infotainment software or a camera driver misbehaves, QNX keeps the rear-camera 2.0 s requirement because the driver is a process and is isolated and recovered like one. Linux can also be built that way (user-space driver: 100% in our test; a hardened kernel-module driver can pass too) but that needs a separate design; with the driver **inside the Linux kernel** at default settings, a spin or lock bug stops the picture (0% of events get a picture in time).

We do **not** claim that Linux cannot do it, that this is certified or compliant with FMVSS 111, that any recalled vehicle used QNX or any particular OS (no recall document names the OS), or that the monolithic baseline is any manufacturer's real software (it is our model of how the recall descriptions read).

## Results (QNX 8.0 x86_64 VM, 2 vCPU; synthetic camera frames; simulated faults)

### 1. Infotainment and driver faults: isolated vs. monolithic (`make bench`)
| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 4.0 ms, max 8 ms) | **20/20 = 100%** (p50 11.8 ms, max 129 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 4.0 ms, max 9 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 7.9 ms, max 10 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 6.7 ms, max 10 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 20 ms) | **20/20 = 100%** (p50 15.1 ms, max 76 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 40.1 ms, max 197 ms) | **20/20 = 100%** (p50 55.0 ms, max 205 ms) |
| camera driver blocked | **20/20 = 100%** (p50 40.1 ms, max 188 ms) | **20/20 = 100%** (p50 56.0 ms, max 183 ms) |


n = 20 gear-R events per cell (24 for the crash row), one run, 2026-12-04. Camera-driver faults are 100% in both structures because in both the driver is already a separate process under the same supervisor; the structural difference is the head unit. The monolithic model fails when the head unit is frozen, hung, or restarting for 5 s (our assumed slow start-up; recalls describe 6 to 11 s).

Full earlier measurement (n = 100 x 3 per cell, same code lineage): isolated 100% in every infotainment-fault condition including cold start with a 6-11 s slow head-unit start; monolithic baseline 0% when the head unit is frozen, hung, or restarting for 5 s or more. The simple bench above reproduces the same split with fewer events.

### 2. Stale picture and warning (requirement "C4", `make c4`)
Requirement: with no fresh frame, never send an old one, and raise the warning within 500 ms. n = 90 episodes per row (30 x 3 repetitions). Timing A = fault first, then R; timing B = R first, camera healthy, then the fault. "Latched" = the supervisor is told not to bring the driver back, so the fault persists.

| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| black | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| black | B | 90 | 90/90 | 232 | 263 | 263 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| block | A | 90 | 90/90 | 252 | 253 | 253 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| block | B | 90 | 90/90 | 240 | 251 | 252 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| corrupt | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| corrupt | B | 90 | 90/90 | 235 | 264 | 265 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| crash_auto | B | 90 | (self-heal: warning shown in 0/90) | nan | nan | nan | 90 | 0 | 0 | 0 | 0 |  |
| dead | A | 90 | 90/90 | 252 | 254 | 256 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| dead | B | 90 | 90/90 | 241 | 251 | 251 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| freeze | A | 90 | 90/90 | 252 | 260 | 260 | 0 | 0 | 0 | 0 | 0 | no camera data 73, stale 17 |
| freeze | B | 90 | 90/90 | 239 | 252 | 259 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| freeze_auto | B | 90 | (self-heal: warning shown in 90/90) | 234 | 263 | 265 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| none (healthy control) | A | 90 | - | - | - | - | - | 0 | 0 | 0 | 0 | - |

Video outage after the fault (last good frame -> first good frame again), self-healing rows only informative:
- crash_auto/B: p50 36 ms, max 72 ms, warning shown in 0/90 episodes
- freeze_auto/B: p50 384 ms, max 404 ms, warning shown in 90/90 episodes

C4 verdict (latched faults, every episode, all four checks): PASS


Reading: every latched fault gave the warning in 223 to 265 ms (limit 500 ms), with **0 stale frames, 0 bad frames, 0 repeated frames sent** (checked on the host against the exact synthetic image) and no false warning on the healthy control. In the self-healing rows a driver crash is recovered in about 40 ms without any warning, and a frozen driver is detected and restarted in about 0.38 s, during which the warning is shown. The criterion was not changed after seeing results. Note: the three repetitions ran on the shared VM in separate sessions; one earlier repetition set was discarded and re-run after a code fix (the camera driver now refuses reads before its first frame, the gear service reports the gear state to the display itself), so all numbers here come from the final code.

### 3. Where does the driver live? Linux kernel module (default) vs. QNX user-space driver (details: `docs/linux_comparison.md`)
Share of events with a fresh valid picture within 2.0 s (n = 90 per cell; R arrives 0.2 to 3.0 s after the fault):

| Driver placement and OS | crash | spin (endless loop) | block (lock held forever) |
|---|---|---|---|
| **Linux, driver as a kernel module, default settings** | 100% | **0%** | **0%** |
| **QNX, driver as a user-space process (resource manager)** | 100% | **100%** | **100%** |

**Linux can also pass:** with the driver as a user-space daemon it reaches 100% on all three, and a kernel-module driver can be brought to a pass with hardening. Both need a deliberate separate design (user-space driver plus supervisor, or panic/watchdog/reboot tuning and core pinning); on QNX this isolation is simply how every driver already runs. We do not claim that Linux cannot do it.

<details><summary>Appendix: other Linux configurations (same fault injection, same thresholds)</summary>

| Linux configuration | crash | spin | block | irqoff (no QNX counterpart) |
|---|---|---|---|---|
| user-space driver daemon (control) | 100% | 100% | 100% | - |
| kernel module, default | 100% | 0% | 0% | 0% (host reset needed) |
| kernel module, hardened (panic on oops/lockup, hardware watchdog, auto reboot) - registered | 100% | 90.0% | 88.9% | 90.0% |
| kernel module, best effort `Lk_best` (hardened + supervisor and driver thread pinned to different cores + immediate forced reboot on stall) - **supplementary, not pre-registered** | 100% | 96.7% | 100% | 100% |

Failures of the hardened and best-effort kernel-module configurations are events where R arrived while the guest was still rebooting (about 1 to 1.7 s in our VM, which boots faster than a real head unit; with +3 s start-up the hardened configuration fell to 0 to 3%, `Lk_best` not tested). The two hardening variants were designed by us and favour Linux (core pinning, fast reboot machine type).
</details>

## How it is built
See `docs/architecture.md`. Short version:

```
 gear lever --> gear_svc(48) --event--> rear_view(40) --UDP--> host viewer (picture / red banner)
                                           |  reads fresh frames        ^
                                           v                            | events
                                        cam_drv(45) = /dev/rg_cam0     supervisor(50) restarts, probes
 infotainment(10) = the thing that fails (frozen / hung / crashed / slow start)
```
QNX features used: resource manager (`/dev/rg_cam0`), process isolation and message passing, fixed priorities (SCHED_RR), `waitpid` death notification and restart, POSIX shared memory for the gear state.

## Install and run
Requirements: Ubuntu 22.04+ or WSL2 Ubuntu, **QNX Software Development Platform 8.0** (free non-commercial license; not included), QEMU with KVM, Python 3 (standard library only). Details and the clean-install procedure: `docs/install.md`.
```
make setup-host setup-vm vm-start   # once: packages, QNX VM (mkqnximage), boot
make deploy                          # build with qcc + copy to the VM
make demo                            # one-line demo; open http://localhost:7831
make test                            # 2 min pass/fail check
make bench                           # isolated vs monolithic table
make c4                              # stale-picture/warning matrix (about 90 min)
```
Camera source options (`RG_CAM`, default = the plain synthetic square used for all measurements): `RG_CAM=scene make demo` shows a synthetic reversing scene (guide lines, an obstacle that approaches, frame number and time stamped on every frame, so a frozen picture is visible at a glance); `RG_CAM=raw:/data/home/root/rg/clip.raw` plays a real video converted by `scripts/video_to_raw.sh clip.mp4` (needs ffmpeg; run the viewer with `--video`; no video is included in this repository). Frame size, 30 fps and the freshness rules are identical for all sources; the pre-registered tests were measured with the default source and the scene source was re-checked with a short C4 run (all frames verified, warnings 235-251 ms).

Manual fault injection on the VM (`rg_ctl`): `gear R|D`, `info stop|cont|hang|crash`, `cam crash|spin|block|freeze|black|corrupt|clear`, `latch on|off`, `status`.

## Reading the numbers carefully
- The hardened and best-effort Linux numbers (about 90% and 96.7%, appendix) are the share of events that **did** get a picture within 2.0 s under *our* configurations; they depend on those configurations, the fault shapes and the (fast) guest reboot. A different or better Linux hardening may score differently, and we do not claim a Linux ceiling. They apply to spin/block/irqoff, not to crash (100% everywhere).
- "0 stale frames sent" is an effect of the freshness filter, which both our isolated rear view and the monolithic model use. It shows the filter works, not that isolation prevents stale frames. The warning path is what the isolated structure adds.
- The isolated structure's ~0 ms time-to-picture (also after a slow head-unit start) follows from how it is configured (staged start, rear view independent of the head unit); it is a consequence of the design, not a QNX speed result.
- The QNX driver-fault 100% is only weakly discriminating: recovery takes about 0.3 s, so in the main runs only a few gear-R events arrived before recovery; a narrower-timing supplementary run (not pre-registered) had all such events within 137 ms.
- Not tested: hardware interrupt handlers (ISR) or other code that runs inside the QNX kernel; the claim is about drivers written as user-space processes.

## Honest notes and limits
- **Simulated faults.** Driver and head-unit faults are injected by hooks (signals, a fault command to the driver). They imitate bug shapes (NULL dereference, endless loop, lock held forever, frozen output, black frames) but are not real driver bugs.
- **One VM, synthetic video.** A single QNX 8.0 virtual machine on one PC, a synthetic 256x192 grayscale camera at 30 fps, no real camera, no display hardware: the "display path" ends at a UDP packet to a host viewer. Timing around a few milliseconds is not reliable on this VM; the 2.0 s and 500 ms margins are hundreds of times larger.
- **FMVSS is our summary.** We read 49 CFR 571.111 S5.5.3 as "image within 2.0 s of the start of a backing event" and S14.2 as a test that starts with the camera system powered down. This is an interpretation for engineering purposes, not legal text and not a conformance claim; the project does not test the real compliance procedure.
- **The baseline is a model.** Monolithic = rear view inside the infotainment process (our reading of recall descriptions). It uses the same freshness filter, so stale-picture suppression is not what separates the two; availability and the warning path are. Its failures under "5 s restart" depend on the assumed slow start-up (recalls describe 6 to 11 s).
- **The Linux comparison** was run in a separate research harness (QEMU Ubuntu guests, a kernel module we wrote, a hardening we designed); an independent kernel expert may harden better. It is not reproduced by `make bench`.
- Short outages are by design not warnings: the supervisor restarts a crashed driver in about 40 ms, below the 250 ms warning delay. A frame can be shown up to about 250 ms after the camera stops before the warning replaces it.
- Safety: priority-45 endless-loop fault (`cam spin`) stops itself after 3 s and is killed by the supervisor after about 0.3 s; do not run busy loops above priority 35 elsewhere on the VM.

## Verification status
- bash scripts/build.sh
cam_drv
gear_svc
infotainment
rear_view
rg_ctl
rg_test
supervisor
bash scripts/deploy.sh
deployed to 192.168.122.168:/data/home/root/rg
bash scripts/smoke.sh
iso_stop rc=0 R=5 rows=97
mono_stop rc=0 R=5 rows=11
dead_B_r1 rc=0 R=3 rows=145
Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| infotainment frozen (SIGSTOP) | **5/5 = 100%** (p50 8.0 ms, max 8 ms) | **0/5 = 0%** (no image at all) |
| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| dead | B | 3 | 3/3 | 248 | 248 | 253 | 0 | 0 | 0 | 0 | 0 | no camera data 3 |

C4 verdict (latched faults, every episode, all four checks): PASS
isolated + infotainment frozen: all pictures within 2.0 s: PASS
monolithic + infotainment frozen: no picture within 2.0 s (the problem reproduces): PASS
camera dead: warning <= 500 ms and no stale picture: PASS, bash scripts/bench.sh 20
iso_normal rc=0 R=20 rows=363
mono_normal rc=0 R=20 rows=161
iso_stop rc=0 R=20 rows=362
mono_stop rc=0 R=20 rows=41
iso_hang rc=0 R=20 rows=359
mono_hang rc=0 R=20 rows=41
iso_crash rc=0 R=24 rows=388
mono_crash rc=0 R=24 rows=53
iso_camcrash rc=0 R=20 rows=498
mono_camcrash rc=0 R=20 rows=181
iso_camspin rc=0 R=20 rows=476
mono_camspin rc=0 R=20 rows=201
iso_camblock rc=0 R=20 rows=479
mono_camblock rc=0 R=20 rows=201
Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 4.0 ms, max 8 ms) | **20/20 = 100%** (p50 11.8 ms, max 129 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 4.0 ms, max 9 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 7.9 ms, max 10 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 6.7 ms, max 10 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 20 ms) | **20/20 = 100%** (p50 15.1 ms, max 76 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 40.1 ms, max 197 ms) | **20/20 = 100%** (p50 55.0 ms, max 205 ms) |
| camera driver blocked | **20/20 = 100%** (p50 40.1 ms, max 188 ms) | **20/20 = 100%** (p50 56.0 ms, max 183 ms) |, bash scripts/c4.sh 30 3
dead_A_r1 rc=0 R=30 rows=686
dead_B_r1 rc=0 R=30 rows=1413
freeze_A_r1 rc=0 R=30 rows=719
freeze_B_r1 rc=0 R=30 rows=1443
block_A_r1 rc=0 R=30 rows=718
block_B_r1 rc=0 R=30 rows=1436
black_A_r1 rc=0 R=30 rows=663
black_B_r1 rc=0 R=30 rows=1360
corrupt_A_r1 rc=0 R=30 rows=663
corrupt_B_r1 rc=0 R=30 rows=1359
none_A_r1 rc=0 R=30 rows=1629
freeze_auto_B_r1 rc=0 R=30 rows=2124
crash_auto_B_r1 rc=0 R=30 rows=2316
dead_A_r2 rc=0 R=30 rows=688
dead_B_r2 rc=0 R=30 rows=1413
freeze_A_r2 rc=0 R=30 rows=729
freeze_B_r2 rc=0 R=30 rows=1443
block_A_r2 rc=0 R=30 rows=718
block_B_r2 rc=0 R=30 rows=1439
black_A_r2 rc=0 R=30 rows=659
black_B_r2 rc=0 R=30 rows=1361
corrupt_A_r2 rc=0 R=30 rows=659
corrupt_B_r2 rc=0 R=30 rows=1359
none_A_r2 rc=0 R=30 rows=1633
freeze_auto_B_r2 rc=0 R=30 rows=2125
crash_auto_B_r2 rc=0 R=30 rows=2315
dead_A_r3 rc=0 R=30 rows=692
dead_B_r3 rc=0 R=30 rows=1412
freeze_A_r3 rc=0 R=30 rows=724
freeze_B_r3 rc=0 R=30 rows=1442
block_A_r3 rc=0 R=30 rows=722
block_B_r3 rc=0 R=30 rows=1439
black_A_r3 rc=0 R=30 rows=668
black_B_r3 rc=0 R=30 rows=1358
corrupt_A_r3 rc=0 R=30 rows=667
corrupt_B_r3 rc=0 R=30 rows=1357
none_A_r3 rc=0 R=30 rows=1641
freeze_auto_B_r3 rc=0 R=30 rows=2124
crash_auto_B_r3 rc=0 R=30 rows=2315
| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| black | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| black | B | 90 | 90/90 | 232 | 263 | 263 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| block | A | 90 | 90/90 | 252 | 253 | 253 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| block | B | 90 | 90/90 | 240 | 251 | 252 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| corrupt | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| corrupt | B | 90 | 90/90 | 235 | 264 | 265 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| crash_auto | B | 90 | (self-heal: warning shown in 0/90) | nan | nan | nan | 90 | 0 | 0 | 0 | 0 |  |
| dead | A | 90 | 90/90 | 252 | 254 | 256 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| dead | B | 90 | 90/90 | 241 | 251 | 251 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| freeze | A | 90 | 90/90 | 252 | 260 | 260 | 0 | 0 | 0 | 0 | 0 | no camera data 73, stale 17 |
| freeze | B | 90 | 90/90 | 239 | 252 | 259 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| freeze_auto | B | 90 | (self-heal: warning shown in 90/90) | 234 | 263 | 265 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| none (healthy control) | A | 90 | - | - | - | - | - | 0 | 0 | 0 | 0 | - |

Video outage after the fault (last good frame -> first good frame again), self-healing rows only informative:
- crash_auto/B: p50 36 ms, max 72 ms, warning shown in 0/90 episodes
- freeze_auto/B: p50 384 ms, max 404 ms, warning shown in 90/90 episodes

C4 verdict (latched faults, every episode, all four checks): PASS (n=30, 1 repetition) and bash scripts/demo.sh
viewer: http://localhost:7831  (UDP 7830)
DISPLAY STANDBY 
>>> open http://localhost:7831 in a browser (rear display). Rules: picture <= 2.0 s after R, never an old picture.

=== 1. ISOLATED stack up (gear_svc, cam_drv, rear_view, infotainment as separate processes)
EVENT supervisor: stack up (isolated: gear_svc, cam_drv, rear_view, infotainment)
mode=iso gear=0 pids sup=51441685 gear_svc=51453975 cam=51453976 view=51453978 info=51453980 restarts cam=0 view=0 info=0 latch=0 host=192.168.122.1

=== 2. Normal: gear R -> picture appears
DISPLAY WAIT 
DISPLAY LIVE 
DISPLAY STANDBY 

=== 3. Infotainment FROZEN (SIGSTOP). Gear R -> picture still appears
DISPLAY WAIT 
DISPLAY LIVE 
DISPLAY STANDBY 

=== 4. Infotainment CRASH (SIGKILL) and endless loop (CPU hog). Gear R -> picture still appears
EVENT supervisor: infotainment died -> restarted
DISPLAY WAIT 
DISPLAY LIVE 
DISPLAY STANDBY 
DISPLAY WAIT 
DISPLAY LIVE 
DISPLAY STANDBY 

=== 5. Camera DRIVER faults while driving in reverse (driver is a process: crash / endless loop / blocked -> supervisor restarts it)
DISPLAY WAIT 
DISPLAY LIVE 
-- cam crash
EVENT supervisor: cam_drv died -> restarted
-- cam spin
DISPLAY FAULT no camera data (driver dead or blocked)
EVENT supervisor: cam_drv unresponsive for 200 ms -> SIGKILL
EVENT supervisor: cam_drv died -> restarted
DISPLAY LIVE 
-- cam block
DISPLAY FAULT no camera data (driver dead or blocked)
EVENT supervisor: cam_drv unresponsive for 212 ms -> SIGKILL
EVENT supervisor: cam_drv died -> restarted
DISPLAY LIVE 
DISPLAY STANDBY 

=== 6. Camera gives no fresh picture (driver frozen, restart blocked): NO old picture, warning within 500 ms
DISPLAY WAIT 
DISPLAY LIVE 
-- cam freeze
DISPLAY FAULT camera frames stale / frozen
EVENT supervisor: cam_drv unresponsive for 303 ms -> SIGKILL
EVENT supervisor: cam_drv died, latched OFF (no restart)
DISPLAY FAULT no camera data (driver dead or blocked)
-- release: driver restarts, picture returns
EVENT supervisor: latch released, cam_drv started
DISPLAY LIVE 
DISPLAY STANDBY 

=== 7. Camera sends fresh-looking but BLACK frames (content fault): rejected + warning
DISPLAY WAIT 
DISPLAY LIVE 
DISPLAY FAULT camera frames invalid (black or corrupt)
DISPLAY STANDBY 

=== 8. For comparison: MONOLITHIC baseline (rear view inside the infotainment process). Infotainment frozen -> no picture within 2.0 s
EVENT supervisor: stack up (MONO baseline: rear view inside infotainment)
DISPLAY WAIT 
DISPLAY FAULT no video from rear_view
DISPLAY STANDBY 

Demo finished. were run on the author machine (WSL2 Ubuntu 26.04, QNX SDP 8.0 x86_64 VM, QEMU 10.2 + KVM, 2026-12-04); bash scripts/smoke.sh
iso_stop rc=0 R=5 rows=97
mono_stop rc=0 R=5 rows=11
dead_B_r1 rc=0 R=3 rows=145
Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| infotainment frozen (SIGSTOP) | **5/5 = 100%** (p50 4.1 ms, max 8 ms) | **0/5 = 0%** (no image at all) |
| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| dead | B | 3 | 3/3 | 251 | 251 | 251 | 0 | 0 | 0 | 0 | 0 | no camera data 3 |

C4 verdict (latched faults, every episode, all four checks): PASS
isolated + infotainment frozen: all pictures within 2.0 s: PASS
monolithic + infotainment frozen: no picture within 2.0 s (the problem reproduces): PASS
camera dead: warning <= 500 ms and no stale picture: PASS passes 3/3.
- A fresh-checkout build/deploy/test (, committed files only, against the running VM) was run; see . A full clean-machine install (new SDP, new VM image, new OS) was **not** done: the exact steps are documented but unproven.
- The results were produced by the code in this repository, but an independent reviewer has not yet re-checked them. The pre-registered C4 criterion is in the project plan, not in this repository.
- Not covered: aarch64 build (script supports cam_drv
gear_svc
infotainment
rear_view
rg_ctl
rg_test
supervisor, untested), real hardware, real camera.

## License
MIT (see `LICENSE`). The QNX SDP is not included and is licensed separately.

## Repository layout
`src/` QNX C sources | `host/` viewer and analysis (Python) | `scripts/` build, VM, demo, tests | `docs/` architecture, install, Linux comparison | `linux-comparison/` Linux-side research harness | `results/` measurement outputs.
