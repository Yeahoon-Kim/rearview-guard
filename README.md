# Rearview Guard

**A rear-camera safety path on QNX that keeps the picture on time - and honest - when the infotainment software or the camera driver fails.**

Backup-camera rules (FMVSS 111) require the rear picture within **2.0 seconds** of shifting into reverse. Recalls for rear cameras that came up late, froze, or showed old pictures keep happening in the millions of vehicles. The recall documents often leave the cause blank, so we do not know the causes; a plausible common pattern, and the one this project models, is a camera path that shares its fate with the head unit. Rearview Guard is a small reference design plus a measurement kit, running on a QNX 8.0 virtual machine:

- the camera driver, the gear signal, the rear-view application, the supervisor and the infotainment simulator are **separate QNX processes** (the driver is a resource manager, not kernel code);
- the rear view shows **only fresh, valid frames** (captured within 200 ms, new sequence number, valid checksum, not black) and otherwise raises a **"camera fault" warning within 500 ms** (measured about 250 ms) instead of showing an old picture;
- the camera driver is started and restarted by **QNX PLMS** (Process Launcher and Monitor Service, from the QNX SDP); our supervisor at priority 50 kills a driver that is alive but silent (100 ms probe, 300 ms stall decision) and restarts the other processes if they die (option `RG_SUP=builtin`: the supervisor also restarts the driver itself, as in the earlier measurements);
- fault-injection tools and a bench compare it with a **monolithic baseline** where the rear view lives inside the infotainment process;
- optionally, the same QNX computer also runs a **camera-only AI obstacle distance** (object detector + ground-plane geometry) as a low-priority, CPU-budgeted, memory-capped process, shown as an overlay and sent as an 8-byte CAN-format message; a distance older than 500 ms is never shown (section 7). It is assistive, not a replacement for ultrasonic parking sensors.

## The claim (and what we do not claim)
> Even when the infotainment software or a camera driver misbehaves, QNX keeps the rear-camera 2.0 s requirement because the driver is a process and is isolated and recovered like one. Linux can also be built that way (user-space driver: 100% in our test) but that needs a separate design; with the driver **inside the Linux kernel** at default settings, a synthetic spin or lock fault (shaped like a non-preemptible loop or a lock held forever) stops the picture (0% of events get a picture in time). Hardening the kernel-module driver (panic, watchdog, core pinning, fast reboot) raised this to 90% and 96.7% in our tests, still below our 99% criterion, with the reboot time eating into the 2.0 s budget.

We do **not** claim that Linux cannot do it, that this is certified or compliant with FMVSS 111, that any recalled vehicle used QNX or any particular OS (no recall document names the OS), or that the monolithic baseline is any manufacturer's real software (it is our model of how the recall descriptions read).

## Results (QNX 8.0 x86_64 VM, 2 vCPU; synthetic camera frames; simulated faults)
**Restart configuration of these numbers.** Sections 1, 2 and 4 were measured with the earlier default, in which our supervisor restarts the camera driver itself (now `RG_SUP=builtin`; `make bench RG_SUP=builtin` etc. reproduce exactly that configuration). Section 5 measured both. Since 2026-12-05 the default is the PLMS restart (section 5); with it, `make test` (3/3) and short runs of `make bench`, `make c4` and `make c8` were re-run and gave the same pass/fail picture (see "Verification status"), but the full-size tables were not re-measured with PLMS.

### 1. Infotainment and driver faults: isolated vs. monolithic (`make bench`)
This is a **structure effect (confirmed on our model), not a QNX-specific effect**: the same separation could be built on any OS. The monolithic column is our model of how recall descriptions read.
| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 4.0 ms, max 8 ms) | **20/20 = 100%** (p50 11.8 ms, max 129 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 4.0 ms, max 9 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop (hang) | **20/20 = 100%** (p50 7.9 ms, max 10 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 6.7 ms, max 10 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 20 ms) | **20/20 = 100%** (p50 15.1 ms, max 76 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 40.1 ms, max 197 ms) | **20/20 = 100%** (p50 55.0 ms, max 205 ms) |
| camera driver blocked | **20/20 = 100%** (p50 40.1 ms, max 188 ms) | **20/20 = 100%** (p50 56.0 ms, max 183 ms) |


n = 20 gear-R events per cell (24 for the crash row), one run, 2026-12-04. Camera-driver faults are 100% in both structures because in both the driver is already a separate process under the same supervisor; the structural difference is the head unit. The monolithic model fails when the head unit is frozen, hung, or restarting for 5 s (our assumed slow start-up; recalls describe 6 to 11 s).

Earlier, larger measurement of the same structures (earlier code lineage, not this repository's code; repetitions differ by condition: 3 x 100 events for normal, frozen, crash and CPU-hog, 1 x 100 for hang, 200 cold starts per case for the cold-start tests, 2 x 100 per delay for the 6/8/11 s slow-start tests): isolated 100% in every infotainment-fault condition including cold start with a 6-11 s slow head-unit start; monolithic baseline 0% when the head unit is frozen, hung, or restarting for 5 s or more. The simple bench above (`make bench`, `make bench N=100`) reproduces the same split with fewer events; the earlier raw data are not part of this repository. A short reproducible run: `make test` (about 2 min), `make bench N=10`, `make c4 N=10 REPS=1`.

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
| **Linux, driver as a kernel module, default settings** (synthetic spin/block faults shaped like `preempt_disable` loops or a lock held forever) | 100% | **0%** | **0%** |
| **QNX, driver as a user-space process (resource manager)** | 100% | **100%** | **100%** |

**Linux can also pass:** with the driver as a user-space daemon it reaches 100% on all three, and a kernel-module driver can be brought to a pass with hardening. The user-space driver needs a deliberate separate design (driver daemon plus supervisor). Hardening a kernel-module driver (panic/watchdog/reboot tuning, core pinning) reached only 90% to 96.7% in our tests, below our 99% criterion, because the reboot time eats into the 2.0 s budget; on QNX this isolation is simply how every driver already runs. We do not claim that Linux cannot do it.

<details><summary>Appendix: other Linux configurations (same fault injection, same thresholds)</summary>

| Linux configuration | crash | spin | block | irqoff (no QNX counterpart) |
|---|---|---|---|---|
| user-space driver daemon (control) | 100% | 100% | 100% | - |
| kernel module, default | 100% | 0% | 0% | 0% (host reset needed) |
| kernel module, hardened (panic on oops/lockup, hardware watchdog, auto reboot) - registered | 100% | 90.0% | 88.9% | 90.0% |
| kernel module, best effort `Lk_best` (hardened + supervisor and driver thread pinned to different cores + immediate forced reboot on stall) - **supplementary, not pre-registered** | 100% | 96.7% | 100% | 100% |

Failures of the hardened and best-effort kernel-module configurations are events where R arrived while the guest was still rebooting (about 1 to 1.7 s in our VM, which boots faster than a real head unit; with +3 s start-up the hardened configuration fell to 0 to 3%, `Lk_best` not tested). The two hardening variants were designed by us and favour Linux (core pinning, fast reboot machine type).
</details>

### 4. CPU budget cap for the infotainment load: SCHED_SPORADIC (requirement "C7", `make c7`, details `results/c7/analysis_c7.md`)
An infotainment CPU load (`hog`: one busy thread per CPU, 3 s) is started; gear R comes 0.2 to 3.0 s later (random). n = 90 R events per variant (30 x 3 repetitions). Criteria were fixed before the run: C >= 99%, B < 99% (otherwise the test cannot tell anything), A >= 99%.

| infotainment load variant | picture within 2.0 s | p50 / max ms | largest gap between frames, max ms | VM did not answer ping (longest gap) |
|---|---|---|---|---|
| A: priority 10 (normal) | **90/90 = 100%** | 7.6 / 16 | 53 | 0.6 s |
| B: priority 45, no cap (negative control) | **70/90 = 77.8%** | 1214 / 2494 (a) | 48 (b) | 3.2 s per load burst |
| C: priority 45 with SCHED_SPORADIC cap (30 ms per 100 ms, then priority 10) | **90/90 = 100%** | 8.0 / 39 | 80 | 0.5 s |

(a) Over the 86 events that got a picture at all; 4 events got none. (b) In B frames exist only after the load stopped; the 1.2 to 2.5 s wait before the first frame is not counted as a frame gap.

**With a QNX SCHED_SPORADIC budget, an infotainment load running at a priority above the rear view was limited to its budget (30 ms per 100 ms), and the rear view still got its picture within 39 ms (90/90 within 2.0 s), versus 77.8% without the cap.** The cap does not make the load invisible: compared with A, p99 rose from 14 to 38 ms and the largest frame gap from 53 to 80 ms. All three pre-registered checks passed. In B every event whose R came in the first 0.9 s of the load failed; R events after about 1.0 s still passed because the load stops itself at 3.0 s (a safety rule), so 77.8% understates what an endless uncapped load would do. In B the VM stopped answering for about 3.2 s per burst and then recovered by itself; no VM restart was needed (host watchdog: no events). In B the gear event itself (sent over loopback UDP through the QNX network stack `io-sock`, priority 21) could not be delivered until the load stopped; `rear_view` (priority 40) would also be starved, but this test does not separate the two. A real vehicle's gear signal path differs (e.g. CAN), so the size of B's failure is specific to this test rig.

What this does **not** show: SCHED_SPORADIC is a per-thread cap, not an adaptive-partitioning (APS) style guaranteed share for a group of processes (APS is not supported in QNX SDP 8.0, `docs/aps_feasibility.md`). The same kind of cap exists on Linux (`SCHED_DEADLINE`, cgroup `cpu.max`), so this is not a QNX-only capability. It covers CPU time only, not memory, locks or I/O.

### 5. Driver restart by the QNX service PLMS (requirement "C8", `make c8`, details `results/c8/analysis_c8.md`)
PLMS configuration (now the default, `RG_SUP=plms`): QNX PLMS (Process Launcher and Monitor Service, from the SDP) starts `cam_drv` and restarts it whenever it exits; our supervisor only detects a stalled driver (100 ms probe, 300 ms) and kills it. Same driver faults as section 3, R 0.2 to 3.0 s after the fault, n = 90 per cell (30 x 3). Criterion fixed before the run: PLMS configuration >= 99% for every fault.

| restart by | crash | spin (endless loop) | block (lock held forever) |
|---|---|---|---|
| **PLMS** (QNX service) | **90/90 = 100%**, recovery p50 35 / max 94 ms | **90/90 = 100%**, recovery 258 / 321 ms | **90/90 = 100%**, recovery 266 / 318 ms |
| our supervisor (`RG_SUP=builtin`) | 90/90 = 100%, recovery 34 / 78 ms | 90/90 = 100%, recovery 263 / 318 ms | 90/90 = 100%, recovery 267 / 322 ms |

Recovery = fault -> new driver registered. **The restart can be done by the QNX service PLMS instead of our own code with the same result** (pre-registered check passed): in 270 of 270 faults PLMS brought up a new driver process, and recovery times match our supervisor's. Spin and block recovery is dominated by our 300 ms stall decision, which PLMS does not replace. Recovery is fast compared with the R window (0.2 to 3.0 s after the fault), so few R events arrived while the driver was down: 7 of 270 with PLMS (crash 0, spin 2, block 5) and 6 of 270 with our supervisor (crash 0, spin 2, block 4). C8 therefore shows that PLMS restarts the driver as reliably and as fast as our supervisor; it is not a separate test of the 2.0 s deadline while the driver is dead (crash events never landed in the outage).

Because the result was the same, **PLMS is now the default restart for `cam_drv`** (`make deploy` copies it to the VM); `RG_SUP=builtin` keeps the own-supervisor restart. Each test run now logs which process started the running driver (`PAR ... cam_parent=plms` lines in the run logs, read from `/proc/<parent pid>/exefile`); the C8 measurement above predates this and has only indirect evidence (new driver pid each time, the supervisor never calls its restart code in this configuration). Limits: PLMS is not part of the mkqnximage VM image; `scripts/plms_put.sh` (run by `make deploy`) copies it from the installed SDP (packages `com.qnx.qnx800.target.qplms` and `.qplms.utils`). Its configuration syntax was **inferred** from `plms -d` and the binary because the SDP has no PLMS documentation or example; the configuration passes the `plms -d` dry run, but we have not checked it against QNX documentation. Using PLMS here is not a safety certification claim.

### 6. Shown through QNX Screen (optional output, default on if the SDP has it; details `docs/architecture.md` section 10)
The rear view is also drawn into a **QNX Screen** window inside the VM: the live picture, or a red CAMERA FAULT screen with the reason and no old picture.

| gear R, live picture (`RG_CAM=scene`) | latched camera fault: warning, no old picture |
|---|---|
| ![QNX Screen output, live](docs/screen_demo.png) | ![QNX Screen output, camera fault](docs/screen_demo_warning.png) |

What this is: the QNX graphics/composition service (Screen, `libscreen`) with its **software** blitter (`screen-sw`) on a **virtual display**, seen from the host through QNX `vncserv` (screenshots taken with `host/rfb_grab.py`). What it is not: a real display, GPU or hardware scan-out (the SDP installed here has no graphics board-support package), and it is not part of the measured `T_img`, which still ends at `rear_view`'s UDP send. The Screen output is a separate process at priority 12 (below every safety-path process) that only reads a shared-memory copy `rear_view` makes after each send; `rear_view` never waits for it, so a slow, hung or crashed Screen side cannot delay or change the rear view. With the Screen output running, `make test` (3/3) and short `make bench`/`make c4` runs passed (Verification status). `RG_SCREEN=off` turns it off.

### 7. AI obstacle distance on the same QNX computer (requirements "C9" / "C9c", `make c9` / `make c9c`, details `results/c9/analysis_c9.md`, `results/c9c/analysis_c9c.md`, `docs/architecture.md` sections 11-12)
An optional process `ai_dist` reads the copy of each frame that `rear_view` already publishes (`rear_view` never waits for it), runs the object detector NanoDet-Plus-m (COCO, 1 thread, ncnn) at up to 10 frames/s, and turns the bottom centre of the nearest box into a ground distance with a pinhole camera over a flat ground (camera height, pitch and focal length are configuration values; ours are placeholders, so **the distance is not calibrated and its accuracy was not tested**). It runs at priority 11 with a `SCHED_SPORADIC` budget (40 ms per 100 ms, then priority 5) and a 256 MB address-space limit (`RLIMIT_AS`, no core files). The nearest obstacle (class, distance, frame number, time) is shown as a coloured band on the web viewer and the QNX Screen output, and sent 10 times per second as an 8-byte CAN-format message (ID 0x3A0). When the frame the latest AI result was computed from was captured more than 500 ms ago, both show **"NO DISTANCE"** ("거리 정보 없음") instead of a number.

Test: N0 = AI off, N1 = AI on, no fault, and four AI faults: A-crash (killed), A-spin (endless loop that also raises itself to priority 45 - it keeps its budget settings, but its actual CPU use was not recorded; with 2 virtual CPUs and a single-threaded AI, one spinning thread still leaves a CPU free, so this test does not show the budget is needed - the budget's effect is shown in C7), A-block (stops forever), A-mem (allocates until its memory limit). Phase 2: fault, then gear R 0.2 to 3.0 s later (random); phase 1: fault 1.2 s after R while distances are shown. n = 90 per condition (30 x 3), test picture `RG_CAM=raw:` (a real photo with a dog, a bicycle and cars, needed because the synthetic frames contain no COCO objects). Criteria were fixed before the run.

| condition | picture within 2.0 s (phase 2) | p50 / p99 / max ms | old distance shown as fresh (frames / CAN messages) | fault -> NO DISTANCE on screen, p50 / max ms | ... in the CAN message, p50 / max ms |
|---|---|---|---|---|---|
| N0: AI off | **90/90 = 100%** | 4.2 / 8.4 / 8.4 | - | - | - |
| N1: AI on, no fault | **90/90 = 100%** | 4.1 / 8.1 / 8.1 | 0 / 0 | - (no NO DISTANCE after the marker) | - |
| A-crash | **90/90 = 100%** | 4.1 / 8.7 / 9.1 | 0 / 0 | not needed: restarted in time in 90/90 (oldest distance shown 208 ms) | - |
| A-spin (to priority 45) | **90/90 = 100%** | 8.0 / 8.2 / 8.2 | 0 / 0 | 419 / 446 | 442 / 505 |
| A-block | **90/90 = 100%** | 7.9 / 8.3 / 8.4 | 0 / 0 | 423 / 456 | 453 / 513 |
| A-mem (reached 216-221 MB) | **90/90 = 100%** | 7.9 / 8.1 / 8.2 | 0 / 0 | 420 / 455 | 443 / 511 |

C9-1 (AI on, no fault: >= 99% within 2.0 s): **PASS**. C9-2 (every AI fault >= 99%): **PASS**. C9-3 (no distance older than 500 ms shown or sent as current; NO DISTANCE instead): **PASS** (0 old-distance frames and 0 old-distance messages among the 25,932 frames and 8,517 messages that showed or carried a distance or "no obstacle" in the four fault conditions (53,489 frames / 34,799 messages in total); every spin/block/mem episode switched to NO DISTANCE). With all three passed, our pre-registered claim rule allows this sentence: **adding AI distance detection to the same QNX computer kept the 2-second rear picture in the AI faults of this test, and no old distance was shown.** The fault-to-NO-DISTANCE time is shorter than 500 ms because the last result was already about 100 ms old when the fault hit; the CAN message follows up to about 100 ms after the screen because it is sent at 10 Hz (it is never sent with an old distance, it just comes at the next send). With the AI on, the distance shown was computed from a frame captured p50 107 ms / max 246 ms earlier.

**CAN:** the message goes through the QNX SDP's CAN library `libcan` to a **virtual loopback CAN device** we wrote (`can_vloop`, `/dev/can9/tx0` -> `/dev/can9/rx0`, can be read back with `rg_ctl canrx`, but read-back was not recorded in the C9 runs - "sent" there means the transmit call was accepted); in all C9 runs it went this way (no UDP fallback used). There is no CAN hardware or bus: this shows the 8-byte message through the standard QNX CAN client interface, not bus timing. The SDP has no `libcan` documentation; the driver side was worked out from the library's header and object code, and a blocking read on the virtual device is not woken (readers poll). If the virtual device cannot be started (or `RG_CAN=udp`), the same 8 bytes go over UDP port 7837 instead.

What this does **not** show: distance accuracy (uncalibrated placeholders, flat-ground assumption, bottom of the box = contact point); detection of anything outside the 80 COCO classes (e.g. kerbs, poles, low walls, small children lying down); detection quality on this grayscale 256x192 picture (the test photo also has small pre-drawn boxes in it); a replacement for ultrasonic parking sensors - **the AI distance is assistive only**; any certification. A-spin tests a fault that raises its own priority but keeps its budget; a process that could also change its own budget or scheduler is not tested. The fault hooks are in `ai_dist` itself (simulated faults). C9 alone shows this design is sufficient in these faults; the control test C9b below compares it with the AI inside `rear_view`. Picture times fall in two groups (about 4 ms and about 8 ms) in every condition, so the p50 change from about 4 to 8 ms only reflects which group is larger. The A-crash fault restarted the AI before any result got old, so the NO DISTANCE path was not exercised for crashes.

**Control test C9b: the same AI inside `rear_view`** (`make c9b`, details `results/c9b/analysis_c9b.md`). Control configuration `RG_AI=inline` (test only, never the default; the default `rear_view` binary is unchanged, byte-identical): `rear_view_inline` runs the same NanoDet code (`src/ai_inline.cpp` compiles `src/ai_dist.cpp` unchanged) itself, in its own sending thread after each sent frame (at most every 100 ms), with no separate process, no budget and no memory cap; the same fault hooks are polled once per loop iteration, so a fault is active at R as in C9; a crash kills `rear_view`, which the supervisor restarts as in the default configuration. Same harness, photo, phases and R timing as C9; 30 R events per condition (one repetition, fixed before the run as a negative control). Pre-registered criterion C9b-1: at least one of A-block, A-spin, A-crash below 99%.

| condition (AI inside `rear_view`) | picture within 2.0 s (phase 2) | p50 / p99 / max ms (events with a picture) | no picture at all while R was held (2.5 s) |
|---|---|---|---|
| no fault | **30/30 = 100%** | 7.9 / 41.1 / 41.1 | 0 |
| A-crash | **29/30 = 96.7%** (29/29 of the events the host recorder covered, see below) | 8.0 / 12.8 / 12.8 | 1 |
| A-spin (to priority 45, stops itself after 3 s) | **21/30 = 70.0%** | 1285 / 2338 / 2338 | 5 |
| A-block | **0/30 = 0%** | - | 30 |

C9b-1: **holds** (A-block 0%, A-spin 70%). Under our pre-registered claim rule this sentence is allowed, **for the range of this test only**: in the same AI faults, with the AI inside the rear-view program the rear picture was lost, and with the AI in a separate process (C9) it was kept. In the 39 recorder-covered events without a picture in 2.0 s (A-spin 9, A-block 30), `rear_view` also sent no camera-fault warning (its own thread was stuck), so the host viewer showed nothing and the QNX Screen output showed its own "NO SIGNAL" (below). Without a fault, the inline AI made the picture time p99/max 41 ms (C9 with the separate process: 8.1 / 8.1 ms, 90 events), because a frame waits while the detector runs in the same thread. Limits: the A-crash failure is the first phase-2 event of its run, during which the host recorder received no packets of any kind (also none of `dist_tx`'s 10 Hz messages; the VM answered ping; cause not found), so it counts as "no picture" as pre-registered but is not evidence of a crash effect; the inline A-crash otherwise passed because the supervisor restarts `rear_view` (with the model load) before R. A-spin stops itself after 3 s (VM safety), so a real endless loop would have cut the picture for longer. The pass/fail depends on how the AI is put inside `rear_view` (here: synchronously in its one sending thread); **a design with the AI in a separate thread of the same process was not tested, and nothing is claimed about it.** Simulated faults, one VM, n = 30 per condition.

| QNX Screen, AI inside `rear_view`, gear R, no fault (synthetic scene `RG_CAM=scene`) | the same 3 s after `rg_ctl ai block`: no picture |
|---|---|
| ![inline AI, live](docs/screen_inline_live.png) | ![inline AI, blocked: NO SIGNAL](docs/screen_inline_ai_block.png) |

### 8. The same tests on 4 vCPUs with core pinning (requirement "C10", `make c10`, details `results/c10/analysis_c10.md`)
The VM was also started with 4 virtual CPUs (`RG_VCPUS=4`) and, with `RG_PIN=auto` (the default, active with 4 or more CPUs), the safety path pinned to cores 0-1 and the AI processes to cores 2-3. `make test`, the `make bench` conditions at the C2 level, C4, C9-1/2/3 and C9c-1/2/3 were run again with the same criteria and passed again (C10-1: **PASS**; the 2 vCPU verdicts are unchanged). Picture within 2.0 s (phase 2) stayed at 100% in every condition: C9-1 N0 and N1 90/90; C9-2 A-crash, A-spin, A-block, A-mem 90/90 each; C9c-1 D0 and D1 90/90; C9c-2 D-crash, D-spin, D-block, D-mem 90/90 each (p99 at most 17 ms).

4 cores is a test configuration of this QEMU VM, not a reproduction of an automotive chip. The main tables in sections 1-7 remain the 2 vCPU results. `make c10` repeats the runs into `results/c10/` (about 5 h; it never overwrites `results/`).

## How it is built
See `docs/architecture.md`. Short version:

```
 gear lever --> gear_svc(48) --event--> rear_view(40) --UDP--> host viewer (picture / red banner)
                                           |  reads fresh frames        ^
                                           v                            | events
                                        cam_drv(45) = /dev/rg_cam0     supervisor(50) probes, kills a stalled driver,
                                          ^ started/restarted by        restarts the other processes
                                          QNX PLMS (50)
 infotainment(10) = the thing that fails (frozen / hung / crashed / slow start)
```
QNX features used: resource manager (`/dev/rg_cam0`), process isolation and message passing, fixed priorities (SCHED_RR), PLMS (restart service for the driver, default) and `waitpid` death notification and restart for the other processes, POSIX shared memory for the gear state, QNX Screen (`libscreen`, software compositing on a virtual display) and `vncserv` for the optional on-target picture; in test C7 and for the optional AI process `SCHED_SPORADIC` (CPU budget cap); for the AI also `RLIMIT_AS` and the SDP's CAN library `libcan` (a virtual loopback CAN device we wrote, `/dev/can9`).

## Install and run
Requirements: Ubuntu 22.04+ or WSL2 Ubuntu, **QNX Software Development Platform 8.0** (free non-commercial license; not included) including its PLMS packages (`com.qnx.qnx800.target.qplms`, `.qplms.utils`; they were part of our SDP install), QEMU with KVM, Python 3 (standard library only). Details and the clean-install procedure: `docs/install.md`.
```
make setup-host setup-vm vm-start   # once: packages, QNX VM (mkqnximage), boot
make deploy                          # build with qcc + copy to the VM, plus QNX PLMS (stops with a clear error if missing) and QNX Screen (optional) from the SDP
make demo                            # one-line demo; open http://localhost:7831
make test                            # 1-2 min pass/fail check
make bench                           # isolated vs monolithic table (make bench N=4 for a short run)
make c4                              # stale-picture/warning matrix (about 90 min; make c4 N=3 REPS=1 for a 3 min run)
make c7                              # CPU budget cap A/B/C (about 30 min; make c7 N=3 REPS=1 for a 3 min run)
make c8                              # PLMS restart vs. supervisor restart (about 60 min; make c8 N=3 REPS=1 for a 5 min run)
make c9                              # AI distance coexistence (about 2 h; make c9 N=2 REPS=1 for a 5 min run; needs the optional AI, below)
make c9b                             # control: the AI inside rear_view (RG_AI=inline, about 35 min; make c9b N=2 for a few minutes)
```
AI distance option `RG_AI` (default `auto`): needs `bash scripts/ai_download.sh` (ncnn source and the NanoDet-Plus-m 416 model into `~/dl`, outside the repository; the weights are never committed) and `bash scripts/build_ncnn.sh` once, then `make deploy` builds `ai_dist` and copies the model to the VM. Without them everything else works (a note is printed); `RG_AI=on` makes them mandatory, `RG_AI=off` turns the AI off. The synthetic camera frames contain no COCO objects; to see detections use the test picture: `RG_CAM=raw:/data/home/root/rg/ai/photo.raw make demo`.
Restart option `RG_SUP` (default `plms`): `make deploy test RG_SUP=builtin` (or `RG_SUP=builtin` for demo/bench/c4/c7) uses the own-supervisor restart of the camera driver and does not need PLMS. `make c8` always runs both.
Screen output option `RG_SCREEN` (default `auto`): draw the rear view into a QNX Screen window in the VM if `make deploy` found Screen in the SDP (view: any VNC viewer to `<VM IP>:5900`, or `python3 host/rfb_grab.py <VM IP> 5900 shot.png`); `off` = never, `on` = required. Without Screen in the SDP everything else works and a note is printed.
Camera source options (`RG_CAM`, default = the plain synthetic square used for all measurements): `RG_CAM=scene make demo` shows a synthetic reversing scene (guide lines, an obstacle that approaches, frame number and time stamped on every frame, so a frozen picture is visible at a glance); `RG_CAM=raw:/data/home/root/rg/clip.raw` plays a real video converted by `scripts/video_to_raw.sh clip.mp4` (needs ffmpeg; run the viewer with `--video`; no video is included in this repository). Frame size, 30 fps and the freshness rules are identical for all sources; the pre-registered tests were measured with the default source and the scene source was re-checked with a short C4 run (all frames verified, warnings 235-251 ms).

Manual fault injection on the VM (`rg_ctl`): `gear R|D`, `info stop|cont|hang|crash`, `cam crash|spin|block|freeze|black|corrupt|clear`, `latch on|off`, `status`, `ai crash|spin|block|mem` (AI faults), `canrx [seconds]` (read back the CAN-format distance messages from the virtual CAN device).

**C9c: a second AI for walls and posts - depth distance next to the detector** (`make c9c`, details `results/c9c/analysis_c9c.md`, `docs/architecture.md` section 12). The detector only knows 80 COCO classes, so a wall or a post is invisible to it. An optional process `ai_depth` runs a monocular depth network (Depth Anything V2 Small, community ncnn export, fp32, 350x196, 2 threads) on the same frame copy, fits the floor to get metres, and reports the nearest obstacle in the lower picture ("WALL" if it spans at least half the searched width, otherwise "OBSTACLE"). **The depth distance is uncalibrated** (placeholder camera height, pitch and field of view, scale from an assumed flat floor, no ground truth measured): **no accuracy claim, assistive only.** It runs at priority 11 with a `SCHED_SPORADIC` budget (40 ms per 100 ms) on **every** compute thread - the OpenMP worker too, checked from the kernel (`rg_ctl threads`, `results/c9c/threads.txt`: both threads `SCHED_SPORADIC`, at the high priority only within their budget; in D-spin each thread at 45 in 82 / 80 of 200 samples, at 5 otherwise) - and a 320 MB memory limit. The screen, web viewer and CAN message show the nearest of the two: "WALL" / "OBSTACLE" from depth, or the class name from the detector; a fresh person or animal detection gets a magenta band, a thick box and "CHECK BEHIND". Each source is dropped on its own when it is too old (detection 500 ms, depth 800 ms). CAN format change: b0 bit 2 = "from depth", bit 3 = "person or animal", b1 0xF0 / 0xF1 = OBSTACLE / WALL (before, bits 2-3 were always 0 and b1 was a COCO class; with `RG_DEPTH=off` only bit 3 can differ). Measured speed on the full stack: **about 2.5 depth results per second** (not the 5 per second assumed when the 800 ms limit was set; the budget and the infotainment load slow it from about 190 ms per frame alone to about 355 ms), so the depth result shown is p50 568 ms / max 780 ms old, and **even without a fault 22 % of the frames show "no depth distance"** (2,904 of 13,365 in D1) because results arrive close to the 800 ms limit.

Test: D0 = both AIs off, D1 = both on, and four `ai_depth` faults with the detector running untouched: D-crash, D-spin (every depth thread raises itself to priority 45, budget kept), D-block, D-mem (reached 96 to 110 MB extra before its limit). Same phases and R timing as C9, n = 90 per condition (30 x 3), synthetic scene `RG_CAM=scene` (a floor and a box that comes closer; no photo or recorded video), criteria fixed before the run.

| condition | picture within 2.0 s (phase 2) | p50 / p99 / max ms | old depth distance shown / sent as fresh (frames / messages) | fault -> "no depth distance" on screen, p50 / max ms |
|---|---|---|---|---|
| D0: both AIs off | **90/90 = 100%** | 4.1 / 8.3 / 8.5 | - | - |
| D1: both on, no fault | **90/90 = 100%** | 7.9 / 8.3 / 8.8 | 0 / 0 | - |
| D-crash | **90/90 = 100%** | 4.2 / 8.2 / 8.7 | 0 / 0 | 619 / 776 |
| D-spin (every thread to 45) | **90/90 = 100%** | 8.0 / 37.0 / 39.0 | 0 / 0 | 669 / 786 |
| D-block | **90/90 = 100%** | 4.1 / 8.8 / 9.0 | 0 / 0 | 659 / 779 |
| D-mem | **90/90 = 100%** | 4.1 / 8.1 / 8.2 | 0 / 0 | 671 / 767 |

C9c-1 (both on: >= 99% within 2.0 s): **PASS**. C9c-2 (every depth fault >= 99%): **PASS**. C9c-3 (no depth distance from a frame older than 800 ms shown or sent as current; "no depth distance" instead): **PASS** (0 old-depth frames and 0 old-depth messages, 0 "no obstacle" messages sent without a fresh depth result, in 53,276 frames and 38,829 messages of the four fault conditions; every phase-1 episode of every depth fault switched to "no depth distance"; the oldest depth result shown after a fault was 797 ms). With all three passed, our pre-registered claim rule allows this sentence: **adding two AIs (object detection and depth) to the same QNX computer kept the 2-second rear picture in the faults of this test, and no old distance was shown.** Not claimed: depth or distance accuracy, anything QNX-only, certification. Note D-spin: while both depth threads run at 45 (above `rear_view` at 40) for their 40 ms budget, the picture time p99 went from about 8 to 37 ms (max 39 ms) - far inside 2.0 s, but the budget is what bounds it; a fault that could also change its own budget is not tested. Picture times fall in the usual 4 / 8 ms groups. The VM answered throughout (no VM restarts, ping gaps <= 0.3 s).

| QNX Screen, depth only (`RG_AI=off`), synthetic scene: WALL | the same after `rg_ctl depth block`: no distance | both AIs: the detector calls the synthetic box a "laptop" (a wrong class on this synthetic picture), depth sees an obstacle |
|---|---|---|
| ![depth WALL](docs/screen_depth_wall.png) | ![no depth distance](docs/screen_depth_no_distance.png) | ![both sources](docs/screen_depth_and_detect.png) |

Licence of the depth model (not in this repository; `scripts/ai_download.sh` downloads it, `make deploy` puts it in the VM's RAM file system `/dev/shmem` because `/data` is too small - it is gone after a VM reboot until the next `make deploy`): the weights are Apache-2.0 per the Depth Anything V2 authors, the ncnn conversion repository has no licence of its own, and the authors' training data includes data sets with non-commercial terms - we do not claim it is free of such conditions.

## Reading the numbers carefully
- The hardened and best-effort Linux numbers (about 90% and 96.7%, appendix) are the share of events that **did** get a picture within 2.0 s under *our* configurations; they depend on those configurations, the fault shapes and the (fast) guest reboot. A different or better Linux hardening may score differently, and we do not claim a Linux ceiling. They apply to spin/block/irqoff, not to crash (100% everywhere).
- "0 stale frames sent" is an effect of the freshness filter, which both our isolated rear view and the monolithic model use. It shows the filter works, not that isolation prevents stale frames. The warning path is what the isolated structure adds.
- The isolated structure's ~0 ms time-to-picture (also after a slow head-unit start) follows from how it is configured (staged start, rear view independent of the head unit); it is a consequence of the design, not a QNX speed result.
- The QNX driver-fault 100% is only weakly discriminating: recovery takes about 0.3 s, so in the main runs only a few gear-R events arrived before recovery; a narrower-timing supplementary run (not pre-registered) had all such events within 137 ms.
- Not tested: hardware interrupt handlers (ISR) or other code that runs inside the QNX kernel; the claim is about drivers written as user-space processes.

## Honest notes and limits
- **Simulated faults.** Driver and head-unit faults are injected by hooks (signals, a fault command to the driver). They imitate bug shapes (NULL dereference, endless loop, lock held forever, frozen output, black frames) but are not real driver bugs.
- **One VM, synthetic video.** A single QNX 8.0 virtual machine on one PC, a synthetic 256x192 grayscale camera at 30 fps, no real camera, no display hardware: the measured "display path" ends at a UDP packet to a host viewer. The QNX Screen output (section 6) is software rendering on a virtual display viewed through VNC, after that measured point; it shows the picture goes through the QNX graphics stack, not real display timing. Timing around a few milliseconds is not reliable on this VM; the 2.0 s and 500 ms margins are hundreds of times larger.
- **FMVSS is our summary.** We read 49 CFR 571.111 S5.5.3 as "image within 2.0 s of the start of a backing event" and S14.2 as a test that starts with the camera system powered down. This is an interpretation for engineering purposes, not legal text and not a conformance claim; the project does not test the real compliance procedure.
- **The baseline is a model.** Monolithic = rear view inside the infotainment process (our reading of recall descriptions). It uses the same freshness filter, so stale-picture suppression is not what separates the two; availability and the warning path are. Its failures under "5 s restart" depend on the assumed slow start-up (recalls describe 6 to 11 s).
- **The Linux comparison** was run in a separate research harness (QEMU Ubuntu guests, a kernel module we wrote, a hardening we designed); an independent kernel expert may harden better. It is not reproduced by `make bench`.
- **C4 limits.** (1) The warning delay is a design constant (about 250 ms), so the 500 ms criterion mostly confirms that the constant was implemented, not that the margin was hard-won. (2) There is no negative control with the freshness/validity filter switched off. (3) A camera that repeats the same image under a new counter value (fresh sequence number and timestamp, identical pixels) is not detected. (4) A repetition set of the C4 run was discarded and re-run after a code fix; the earlier run could not be stopped cleanly and may have overlapped in time with the final repetition-1 run (no evidence that it did; see the project log). The discarded set is not in this repository; its checks also passed.
- Short outages are by design not warnings: PLMS (or, with `RG_SUP=builtin`, the supervisor) restarts a crashed driver in about 40 ms, below the 250 ms warning delay. A frame can be shown up to about 250 ms after the camera stops before the warning replaces it.
- **Security note.** This is a test rig: `/dev/rg_cam0` and the shared-memory blocks (`/rg_ctl`, `/rg_disp`, `/rg_ai`, `/rg_depth`) are world-accessible (mode 0666), the camera driver, `ai_dist` and `ai_depth` always contain their fault-injection hooks (anyone who can write the control block can make either AI crash, spin at priority 45 within its budget, block or grow), the depth model sits in the world-writable RAM file system `/dev/shmem`, the virtual CAN device `/dev/can9` is open to every process, and the host viewer binds 0.0.0.0 (UDP 7830, HTTP 7831). Run it only on a private machine/network; a production design would remove the hooks and restrict permissions.
- Safety: priority-45 endless-loop fault (`cam spin`) stops itself after 3 s and is killed by the supervisor after about 0.3 s; do not run busy loops above priority 35 elsewhere on the VM. The only other one is the C7 negative control (`hog B`, priority 45, all CPUs), which stops itself after 3 s with four independent stops on the VM and a host-side watchdog that restarts the VM if it stops answering.

## Verification status
- `make test`, `make demo`, `make bench` and `make c4` were run on the author machine (WSL2 Ubuntu 26.04, QNX SDP 8.0 x86_64 VM, QEMU 10.2 + KVM, 2026-12-04/05). `make test` passes 3/3 checks.
- After PLMS became the default (2026-12-05, author machine): `make test` 3/3 with PLMS (all `PAR` lines `cam_parent=plms`) and 3/3 with `RG_SUP=builtin` (`cam_parent=supervisor`); `make demo` all 8 steps (driver restarts reported as "PLMS restarted cam_drv"; the latched freeze kept the warning until release); `make bench N=4`: isolated 100% in all 7 rows, monolithic 0% for frozen / hang / crash; `make c4 N=3 REPS=1`: verdict PASS, warnings 231 to 264 ms, 0 stale / bad / repeated frames; `make c8 N=3 REPS=1`: PASS (recovery p50 PLMS 34 / 228 / 278 ms, own supervisor 36 / 234 / 233 ms for crash / spin / block), and every logged driver parent matched the configuration (plms 15/15, supervisor 15/15). These are short runs (n = 3 to 6 per row), not a re-measurement of the tables. A missing PLMS gives a clear error in `make deploy` (SDP) and in `make test` (VM), checked by removing it.
- A clean-install test (fresh Linux user, fresh `git clone`, new VM image; details and what is not covered: `docs/install_test_report.md`) passed build, deploy (including the PLMS copy from the SDP), `make test`, `make demo`, a small `make bench`, short `make c4` and `make c8`, and the `RG_SUP=builtin` option, with PLMS as the default (2026-12-05; an earlier pass with the own-supervisor default also passed).
- The results were produced by the code in this repository. Independent reviewers (no shared context, recomputing from raw data) re-checked the driver-fault, C7, C8 and C9 results; the bench, C4 and Screen-integration runs have not been independently re-checked. The pre-registered C4 criterion is in the project plan, not in this repository.
- QNX Screen output (2026-12-05, author machine, default `RG_SCREEN=auto`, PLMS default): `make test` 3/3 with `screen_view` running (`PAR ... screen_view_pid=<pid> restarts_screen_view=0`) and 3/3 with `RG_SCREEN=off`; `make bench N=2`: isolated 2/2 (6/6 for crash) = 100% in all 7 rows (p50 4.0 to 8.0 ms, max 8 to 71 ms), monolithic 0% for frozen / hang / crash, 100% for driver faults; `make c4 N=2 REPS=1`: PASS, warnings 227 to 255 ms, 0 stale / bad / repeated frames, 0 false warnings. `screen_view` ran in all 20 isolated runs without a restart. These runs are far too small to show that `T_img` is statistically unchanged; that it cannot be changed follows from the construction (stamped before the copy, lower priority, no waiting), and the small runs show no visible difference from the published numbers. Not tested with Screen on: full-size bench/c4/c7/c8, `make demo` end to end, and a viewer other than `host/rfb_grab.py`. Fallback checked: with the Screen files missing, `RG_SCREEN=auto` runs the stack without Screen output and a note, `RG_SCREEN=on` stops with an error.
- AI distance (2026-12-05, author machine, `RG_AI=on`): `make test` 3/3 with `ai_dist`, `dist_tx` and `can_vloop` running; `make c4 N=2 REPS=1` PASS (warnings 227 to 252 ms, 0 stale / bad frames); full `make c9` (section 7, 540 R events). Control test C9b (2026-12-06, `make c9b`, 120 phase-2 R events; not yet independently re-checked); after adding the inline option, `make test` 3/3 with the default configuration, and the default `rear_view` binary is byte-identical to the one before. `ai_dist --selftest` on the VM gave the same detections as the same model on the host. Not tested with the AI on: full-size bench/c4/c7/c8, `make demo` end to end, aarch64, real CAN hardware.
- Depth distance (2026-12-06, author machine, `RG_AI=on RG_DEPTH=on`): `make test` 3/3 (default configuration); `make c4 N=2 REPS=1` with both AIs on: PASS (warnings 231 to 252 ms, 0 stale / bad frames, depth record present in all 593 frames); full `make c9c` (540 R events, 1 h 34 min, no VM restart); not yet independently re-checked. Not tested with depth on: full-size bench/c4/c7/c8, `make demo` end to end, a VM reboot followed by the normal deploy (the code path exists: `depth_put.sh` copies on every deploy), real camera pictures, distance accuracy.
- 4 vCPUs with core pinning (2026-12-07, author machine, `RG_VCPUS=4`, `RG_PIN=auto`): `make test` 3/3, `make bench` at the C2 level, C4, C9-1/2/3 and C9c-1/2/3 passed again with the same criteria (C10-1 PASS; section 8, `results/c10/analysis_c10.md`).
- Clean-install test with all defaults (2026-12-07; new Linux user, fresh clone, fresh VM image, commit 0dabdff plus the `build_ncnn.sh` folder fix): PLMS, QNX Screen, AI detection and depth distance all active; build, deploy, `make test` 3/3, `make demo`, short `make bench` / C4 / C8 runs all PASS, and `make test` with 4 vCPUs (details `docs/install_test_report.md`).
- Not covered: aarch64 build (`scripts/build.sh aarch64le` exists, untested), real hardware, real camera.

## License
MIT (see `LICENSE`) for everything except `linux-comparison/km/rccam.c`, a Linux kernel module that is licensed **GPL-2.0** (see `linux-comparison/km/LICENSE-GPL-2.0.md`). The QNX SDP is not included and is licensed separately.

## Repository layout
`src/` QNX C/C++ sources (`ai_dist.cpp` is the only C++ file) | `host/` viewer, analysis and VNC screenshot tool (Python) | `scripts/` build, VM, demo, tests | `docs/` architecture, install, Linux comparison | `linux-comparison/` Linux-side research harness | `results/` measurement outputs.
