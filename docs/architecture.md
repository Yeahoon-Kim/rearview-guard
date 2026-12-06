# Architecture

Rearview Guard is a reference design plus a measurement kit for one requirement: **show the rear-camera picture within 2.0 s of shifting into reverse, and never show an old picture as if it were live, even when the infotainment software or the camera driver misbehaves.**

## 1. Components (all are separate QNX processes)

| Process | Priority (SCHED_RR) | Role |
|---|---|---|
| `supervisor` | 50 | Starts everything at once (staged start: nothing waits for the head unit), restarts `gear_svc`, `rear_view` and `infotainment` when they exit (`waitpid`), starts QNX PLMS for `cam_drv`, probes `cam_drv` every 100 ms, kills it after 300 ms without progress |
| `plms` (QNX PLMS, from the SDP) | 50 | Process Launcher and Monitor Service, our own instance `/dev/rg_plms`: starts `cam_drv` and restarts it whenever it exits (default; with `RG_SUP=builtin` it is not used and the supervisor restarts `cam_drv` itself) |
| `gear_svc` | 48 | Receives the gear lever input (UDP 127.0.0.1:7835), keeps the gear state in shared memory, sends an event to `rear_view` (UDP 127.0.0.1:7836) |
| `cam_drv` | 45 | The camera driver, written as a **QNX resource manager** (`/dev/rg_cam0`, a user-space process). Makes a synthetic 30 fps frame (sequence number, capture time, checksum). Has a fault-injection hook that simulates driver bugs |
| `rear_view` | 40 | The rear-view application. Sends a frame to the display path only if it is fresh and valid; otherwise sends a "camera fault" warning |
| `screen_view` (optional, default on if available) | 12 | Draws what `rear_view` has already sent into a **QNX Screen** window (picture, red CAMERA FAULT screen, "not in reverse"); best effort, see section 10. Starts the Screen server (`screen`, software blitter `screen-sw`, virtual display) and `vncserv` at priority 11 if they are not running |
| `dist_tx`, `ai_dist`, `can_vloop` (optional, default on if available) | 12, 11 (SCHED_SPORADIC budget, RLIMIT_AS), 12 | AI obstacle distance (camera only, assistive) and its 8-byte CAN-format message; see section 11 |
| `ai_depth` (optional, default on if available) | 11 (SCHED_SPORADIC budget on every compute thread, RLIMIT_AS) | Depth distance (walls, posts; camera only, uncalibrated, assistive); see section 12 |
| `infotainment` | 10 | Head-unit simulator (UI-like CPU bursts). Can be frozen, hung, crashed, or made slow to start |
| host `viewer.py` | (host) | Receives UDP 7830 from the VM, shows the picture / warning on a web page (7831) and can record a CSV |
| `rg_ctl`, `rg_test` | (60 for rg_test) | CLI for gear and fault injection; the test harness behind `make test|bench|c4` |

Priorities follow one rule: the safety path (supervisor > gear > camera > rear view) is above everything the head unit does, so a CPU-hungry infotainment cannot delay it.

```
 host (WSL/Ubuntu)                          QNX 8.0 VM
 +-------------------+   UDP 7830   +--------------------------------------------------+
 | viewer.py         | <----------- | rear_view (40) --reads--> /dev/rg_cam0 <- cam_drv (45)
 |  picture, banner, |   frames,    |      ^ gear state (shm) + event                   |
 |  2.0 s timer,     |   warnings,  | gear_svc (48) <-- UDP 7835 -- rg_ctl / rg_test     |
 |  event log, CSV   |   events     | supervisor (50): start, restart, probe cam_drv     |
 +-------------------+              | plms (50): starts / restarts cam_drv               |
                                    | infotainment (10): the thing that fails            |
                                    +--------------------------------------------------+
```

## 2. The picture rule (what "fresh" means)
`rear_view` has a reader thread that reads `/dev/rg_cam0` (a blocking call may hang if the driver hangs; that is why it is a separate thread). The main loop sends a frame to the display path **only if all hold**:
1. it was read after the gear went to R (nothing cached from before);
2. its sequence number is new (a frozen driver that keeps returning the last frame produces no output);
3. capture time is at most **200 ms** old (`FRESH_NS`);
4. its checksum matches and it is not uniform (a black / green / blank frame is rejected even though it is "fresh").

## 3. The warning rule (requirement C4)
While the gear is R and **no good frame has been sent for 250 ms** (`WARN_AFTER_NS`), `rear_view` sends a warning every 100 ms instead of a picture, with a reason: no camera data (driver dead or blocked), stale (frozen), bad content. It never falls back to an older frame. The viewer replaces the picture with a red "CAMERA FAULT" banner. The pre-registered limit is 500 ms from the moment fresh pictures stop (or from R if the camera is already faulty); the design value 250 ms leaves a margin for scheduling noise. A short outage (the supervisor restarts a crashed driver in about 40 ms) does not trigger the warning; a longer one does, and the picture returns by itself when the driver is back.

Display-side details: the picture seen by a person can still be up to about 250 ms old at the moment the camera stops (the last accepted frame), which is inside the 200 ms freshness design value plus the warning delay; the viewer additionally hides the picture after 300 ms without frames (host-side watchdog).

## 4. Fault handling
| Fault (simulated) | Where | What happens |
|---|---|---|
| Infotainment frozen / endless loop / crash / slow start | `infotainment` | Nothing in the camera path depends on it. The supervisor restarts a crashed head unit |
| Driver crash (NULL pointer, SIGSEGV) | `cam_drv` | PLMS sees the exit and restarts it in about 35 ms (with `RG_SUP=builtin`: the supervisor's `waitpid`, about 40 ms). Only this process dies |
| Driver endless loop / blocked on a lock | `cam_drv` | The driver is alive but silent: the supervisor's 100 ms probe does not make progress for 300 ms -> `SIGKILL` -> PLMS restarts it (about 0.3 s in total). Rear view warns if the gap exceeds 250 ms |
| Driver frozen (alive, same frame forever) | `cam_drv` | Not accepted by `rear_view` (no new sequence) -> warning; supervisor kills and restarts it |
| Driver sends black or damaged frames | `cam_drv` | Rejected by `rear_view` -> warning (the supervisor does not look at pixels; a restart would not necessarily help) |
| "Fault code latch" (driver may not restart until next ignition) | test hook `latch` | The warning stays until the latch is released. PLMS restarts the driver regardless, so with PLMS the restarted `cam_drv` itself waits, without registering `/dev/rg_cam0`, until the latch is released (to the rear view this is the same as a dead driver); with `RG_SUP=builtin` the supervisor does not restart it |

The kernel never runs the driver's code: a crash or hang is an ordinary process failure. That is the property the comparison in the README is about.

## 5. The monolithic baseline (`mono`)
For comparison, `infotainment mono` contains the rear-view function inside its own main loop (gear event, camera read, display), the way recall descriptions read ("the head unit shows the camera image"). Same camera code, same freshness filter, same QNX; only the structure differs. This is **our model**, not any manufacturer's real software, and uses the same freshness filter, so "no stale frames" is not a difference between the two structures; the differences are availability (picture within 2.0 s when the head unit is frozen) and the warning path.

## 6. Time base and measurements
All timestamps are the VM's `CLOCK_MONOTONIC`. `T_img` = gear lever sends R -> `rear_view` is about to `sendto` the first fresh valid frame. The measured display path ends at the UDP send (the VM has no graphics device); real display composition latency is not included. The optional QNX Screen output (section 10) comes after that point and is not part of `T_img`; its own lag (send -> `screen_post_window`) is logged separately. The host viewer re-checks every frame against the exact synthetic image for its sequence number (independent of the QNX-side checks).

## 7. Packet format (VM -> host, UDP 7830)
64-byte header (`struct '<4I4q4I'`: magic, kind, rid, seq, t_cap, t_rsent, t_rrecv, t_send, flags, reason, aux, pad) + 256x192 pixels for kind 1 (frame), followed by a 56-byte AI overlay record (`ai_ovl_t`, section 11; state 0 when no AI runs). Kinds: 1 frame, 2 warning, 3 state (gear R engaged or idle), 4 text event, 5 copy of the 8-byte CAN-format distance message (header + 8 bytes; flags 1 = sent on the virtual CAN device, 2 = UDP). See `src/rg.h`.

## 8. Ports used
UDP 7830 (VM -> host display path), TCP 7831 (host web viewer), UDP 7835/7836 (loopback inside the VM), UDP 7837 (loopback inside the VM, distance message when no CAN device), TCP 5900 in the VM (`vncserv`, only with the Screen output).

## 9. Restart option and test-only load (C8 PLMS restart, C7 CPU budget cap)
- `hog` (`src/hog.c`, test C7, `make c7`): an infotainment CPU load with one busy thread per CPU for 3 s, in three variants: A = `SCHED_RR` priority 10; B = `SCHED_RR` priority 45, uncapped (negative control: everything below 45 can starve. What the test showed directly is that the gear event itself, sent over loopback UDP through the network stack `io-sock`, priority 21, was not delivered until the load stopped; `rear_view`, priority 40, would also be starved, but the test does not separate the two, and the size of B's failure is specific to this rig's gear path); C = `SCHED_SPORADIC` priority 45 with a budget of 30 ms per 100 ms period, then priority 10 until replenished. Safety for B: the busy threads exit at 3 s, the hog main thread (priority 55) exits at 3 s, `alarm()` backs it up, `rg_test` (priority 60) kills it at 3.3 s, and `scripts/c7.sh` restarts the VM if it stops answering after a run. SCHED_SPORADIC is a per-thread cap, not a partition budget shared by a group of processes (adaptive partitioning, APS, is not supported by QNX SDP 8.0, see `docs/aps_feasibility.md`).
- `RG_SUP=plms` (**default** since 2026-12-05, after test C8, `make c8`): the supervisor does not start `cam_drv`; it starts QNX PLMS (Process Launcher and Monitor Service, copied from the SDP by `scripts/plms_put.sh`, which `make deploy` runs; instance `/dev/rg_plms`, threads at priority 50, configuration `scripts/rg_plms.cfg`, `repair=RESTART`, no restart wait). PLMS starts `cam_drv` and restarts it whenever it exits. The supervisor keeps the probe and the 300 ms stall decision and kills a stalled driver; PLMS then restarts it. If PLMS is missing on the VM the supervisor stops at once with an error (nothing is started); if it is missing in the SDP, `make deploy` stops with an error naming the SDP packages. The PLMS configuration syntax was inferred from `plms -d` and the binary (the SDP has no PLMS documentation or example); it passes the `plms -d` dry run. `rg_test` logs the parent process of the running `cam_drv` (`PAR ... cam_parent=plms`) as direct evidence of who started it.
- `RG_SUP=builtin`: the supervisor restarts `cam_drv` itself with `waitpid` (the configuration of the bench, C4 and C7 measurements). PLMS is not needed.

## 10. Optional output through QNX Screen (`RG_SCREEN`, default `auto`)
What it is: `rear_view`'s output is also drawn into a window of **QNX Screen**, the QNX graphics/composition service, so the picture and the warning go through the QNX graphics stack and not only through a UDP packet to the host. What it is **not**: a real display or GPU path. The QNX SDP 8.0 installed here has no graphics board-support package (no GPU, VESA or virtio display driver), so Screen runs with the **software blitter (`screen-sw`) on a virtual display** (1024x600, `scripts/rg_screen.conf`) and the picture is seen through **QNX `vncserv`** (TCP 5900 in the VM). There is no hardware scan-out, and no claim about display latency, certification or a production HMI.

```
 rear_view (40) --UDP 7830--> host viewer           (measured path, T_img ends at this sendto)
     | after the send: memcpy into shared memory /rg_disp (seqlock, never waits)
     v
 screen_view (12) --libscreen--> screen server (11..16, screen-sw, virtual display) --> vncserv (11) --TCP 5900--> any VNC viewer
```

How the Screen output is kept from affecting the rear view (the safety logic and `T_img`):
1. **Separate process, lower priority.** `screen_view` runs at priority 12 and the Screen server / `vncserv` are started at 11 (the Screen server's own threads then run at 11 to 16, observed with `pidin`), all below `rear_view` (40), `cam_drv` (45), `gear_svc` (48) and the supervisor (50). With fixed-priority scheduling they only get CPU time that the safety path does not use.
2. **One-way, non-blocking hand-off.** `rear_view` does not link libscreen and never sends a message to Screen. After a frame / warning / state change has been sent (and `t_send` stamped), it copies the same data into a shared-memory mailbox (`DISP_SHM`, 49 KB, seqlock: a generation counter is odd while writing). It never waits for and never reads anything from `screen_view`; the reader retries on a torn read. Cost: one 49 KB `memcpy` per frame after the send. If the mailbox cannot be created, `rear_view` runs without it.
3. **Failure of the Screen side is contained.** A crash or hang of `screen_view`, the Screen server or `vncserv` affects only the Screen output; the supervisor restarts `screen_view` (with a 1 s pause on errors, at most 30 times). `screen_view` is started after the safety-path processes and only in the isolated configuration (not in the monolithic baseline).
4. **Same picture rule.** `screen_view` shows only what `rear_view` sent, and only if it was sent at most 300 ms ago (same watchdog as the host viewer); otherwise "NO SIGNAL". A warning is drawn as a red CAMERA FAULT screen with the reason and no picture.
5. **Selectable.** `RG_SCREEN=auto` (default): used if `make deploy` found Screen in the SDP and copied it (`scripts/screen_put.sh`, to `/data/home/root/rg/screen/`); otherwise a note is printed and everything else runs unchanged. `RG_SCREEN=on`: missing Screen is an error. `RG_SCREEN=off`: never started.

Checked on this rig: `make test` passed with the Screen output running, and short `make bench`/`make c4` runs passed (README, Verification status). `screen_view` logs its own lag from `rear_view`'s send to `screen_post_window` to `/tmp/rg_screen_view.log` on the VM (in the short runs of 2026-12-05: about 6 ms mean, 16 ms max per 10 s window; mostly the 8 ms polling period). Not measured: the time from `screen_post_window` to pixels in a VNC client, and any real display.

Screenshots (taken with `host/rfb_grab.py`, a 60-line standard-library VNC client, from `vncserv`): `docs/screen_demo.png` (gear R, synthetic reversing scene `RG_CAM=scene`), `docs/screen_demo_warning.png` (latched camera freeze -> CAMERA FAULT, no old picture).

## 11. Optional AI obstacle distance (`RG_AI`, default `auto`; test C9)
What it is: a camera-only, **assistive** estimate of the distance to the nearest object in the rear picture, computed on the same QNX computer as the rear view. An object detector (NanoDet-Plus-m 416, COCO 80 classes, on the ncnn inference library, one thread) finds objects; the distance comes from camera geometry, not from the network. What it is **not**: a replacement for ultrasonic parking sensors, a measured or validated distance (accuracy was not tested; the camera parameters are placeholders), a detector for anything outside the 80 COCO classes (a post, a wall, a curb or a low obstacle is not found), or anything certified.

```
 rear_view (40) --UDP 7830--> host viewer                         (measured path, T_img ends at this sendto)
     | after the send: frame + overlay into /rg_disp (seqlock, never waits)
     v                                       ^ reads /rg_ai (read-only, <= 2 tries, never waits)
 ai_dist (11, SCHED_SPORADIC 40 ms / 100 ms, RLIMIT_AS 256 MB) --writes--> /rg_ai (nearest obstacle, seqlock)
 dist_tx (12) --reads /rg_disp--> 8-byte message 0x3A0 every 100 ms --> /dev/can9/tx0 (can_vloop, libcan) or UDP 127.0.0.1:7837
                                                                    \--> copy to the host recorder (UDP 7830, kind 5)
 screen_view (12) --reads /rg_disp--> box + colour band in the QNX Screen window
```

Processes and limits:
| Process | Priority / limits | Role |
|---|---|---|
| `ai_dist` | `SCHED_SPORADIC` priority 11, budget 40 ms per 100 ms, then priority 5 until replenished (`RG_AI_BUDGET_MS`, `RG_AI_PERIOD_MS`); `RLIMIT_AS` 256 MB (`RG_AI_MEM_MB`); `RLIMIT_CORE` 0 | Reads the frame copy `rear_view` already puts into the display mailbox (the same one-way copy `screen_view` uses), at most 10 frames per second; runs the detector; publishes the nearest obstacle in `/rg_ai`. Maps the control block and the mailbox **read-only** |
| `dist_tx` | `SCHED_RR` 12 | Sends the 8-byte CAN-format distance message every 100 ms, from what `rear_view` decided (it does not talk to `ai_dist`) |
| `can_vloop` | started at 12 (observed running at 10 after libcan's initialisation) | Virtual loopback CAN device built on the SDP's `libcan.a`: `/dev/can9/tx0` -> `/dev/can9/rx0` |

How the AI is kept from affecting the rear view:
1. **Lower priority and a CPU budget.** `ai_dist` runs at 11 with a SCHED_SPORADIC budget; everything in the safety path is at 40 to 50. The supervisor sets the policy and the limits before `exec`, `ai_dist` re-applies the policy itself.
2. **One-way data flow.** `ai_dist` gets frames from the display mailbox, which `rear_view` writes after it has sent the frame. `rear_view` reads the AI result from `/rg_ai` without waiting: a seqlock snapshot with at most two tries; a torn or missing read counts as "no result". `rear_view` does not link ncnn and does not send anything to `ai_dist`.
3. **Memory cap.** `RLIMIT_AS` (256 MB of the VM's 1 GB) is set by the supervisor before `exec`, so a leaking AI gets allocation failures instead of taking the system's memory. No core file is written on a crash (`RLIMIT_CORE` 0), because the VM's `/data` partition is small.
4. **Restart and watchdog.** The supervisor restarts `ai_dist` when it exits (except exit status 3, "model cannot be loaded") and kills it when its heartbeat stops for 5 s (long on purpose, so that the C9 faults usually stay active through the gear-R window of a test episode; in 35 of 90 episodes (independent review count) the watchdog killed the faulty AI after R).

The distance rule (pre-registered requirement C9-3): a distance is shown only if the frame it was computed from was captured **at most 500 ms ago**; otherwise the screen and the message say **"NO DISTANCE" / "거리 정보 없음"**. `rear_view` does not trust a time reported by the AI: it accepts a result only if its frame number and capture time match a frame it sent itself (its own record of the last 64 frames) and computes the age from that record. The host viewer, `screen_view` and `dist_tx` re-check the age when they show or send it. Overlay states: AI not running (nothing drawn), NO DISTANCE, "no obstacle detected" (fresh result, nothing found), obstacle (class, distance, box). Colour band: red below 1.0 m, amber below 2.0 m, green otherwise.

Distance model (`src/ai_dist.cpp`): the bottom-centre of a box is taken as the point where the object touches a **flat ground plane**, seen by a **pinhole camera** (no lens distortion) at height `RG_AI_CAM_H_M` (default 1.0 m), pitched down by `RG_AI_PITCH_DEG` (15 deg), focal length `RG_AI_FOCAL_PX` (200 px on the 256x192 image), principal point at the image centre: angle below the horizon `b = pitch + atan((v - cy) / f)`, distance `d = h / tan(b)`; boxes whose bottom is at or above the horizon (`b` < 1 deg) get no distance. The defaults are placeholders, not a calibration of any camera; a wide-angle rear camera needs a lens model. Objects that do not touch the ground at their box bottom (overhangs, a tailgate) get a wrong distance. The detector sees a 256x192 grayscale picture (three equal channels); it was trained on colour photos.

CAN-format message (id 0x3A0, 8 bytes, every 100 ms): b0 = state (bits 0-1: 0 not in reverse, 1 NO DISTANCE, 2 no obstacle, 3 obstacle) + bit 2 "distance comes from the depth model" + bit 3 "a person or animal is detected (fresh)" (bits 2-3 added with the depth model, section 12; before they were always 0) + 4-bit rolling counter in the high nibble; b1 = COCO class, or 0xF0 OBSTACLE / 0xF1 WALL from the depth model (0xFF none); b2-3 = distance in cm, little endian (0xFFFF none); b4-5 = camera frame number, low 16 bits; b6 = age of that frame in 4 ms units (255 = 1020 ms or more); b7 = 0xFF XOR (sum of b0..b6). `rg_ctl canrx [seconds]` reads the frames back from `/dev/can9/rx0` and decodes them.

Virtual CAN (`src/can_vloop.c`, about 50 lines on the SDP's `libcan.a`): the SDP 8.0 installed here has `libcan.a` and `hw/libcan.h` but **no CAN driver binary and no libcan documentation**. The behaviour used (libcan calls the driver's `transmit()` after queuing a frame written with `CAN_DEVCTL_TX_FRAME_RAW`; `CAN_DEVCTL_RX_FRAME_RAW_NOBLOCK` reads the RX queue; `can_resmgr_create_device()` returns the resource-manager id) was read from the library's object code. Limits: no bus, no timing, no arbitration, no error frames; a **blocking** RX read is never woken (libcan wakes blocked readers from an interrupt pulse, which a virtual device does not have), so readers poll; when nobody reads `rx0` the oldest of its 64 frames is dropped. If `/dev/can9/tx0` does not exist (or `RG_CAN=udp`), `dist_tx` sends the same 8 bytes over UDP to 127.0.0.1:7837 and says so in the event log. Either way a copy goes to the host recorder, marked with the transport used.

Files and options: the model weights are **not** in this repository; `scripts/ai_download.sh` downloads the ncnn source and the NanoDet-Plus-m 416 ncnn model into `~/dl` (sizes and sha256 checked), `scripts/build_ncnn.sh` builds a slim static ncnn for QNX (no OpenMP, no int8/bf16, no AVX-512 kernels; `ai_dist` stripped is 6.4 MB), `make build` builds `ai_dist` if that library exists, and `make deploy` (`scripts/ai_put.sh`) copies the model to `/data/home/root/rg/ai/` on the VM, plus a 256x192 grayscale test picture `photo.raw` made from the example photo inside the ncnn source archive (`RG_CAM=raw:/data/home/root/rg/ai/photo.raw`; the photo already has thin boxes and labels drawn on it). `RG_AI=auto` (default) uses the AI if the files are on the VM, otherwise runs without it and says so; `RG_AI=on` makes missing files an error; `RG_AI=off` never starts it. The monolithic baseline never uses it.

C9 test hooks (test only): `rg_ctl ai crash|spin|block|mem` or the control-block field `ai_fault_seq`: A-crash = NULL write (SIGSEGV); A-spin = the AI thread raises itself to priority 45 and loops (it keeps SCHED_SPORADIC with the same budget; a real deployment would also have to stop a process from changing its own scheduling parameters, which this rig does not do; the loop stops itself after 10 s); A-block = waits forever on a pipe nobody writes to; A-mem = allocates and touches 1 MB blocks until the RLIMIT stops it, then holds the memory (stops itself after 20 s).

Control configuration `RG_AI=inline` (test C9b only, never the default). The supervisor starts `rear_view_inline` instead of `rear_view` and no `ai_dist`; `dist_tx`, `can_vloop` and `screen_view` as usual. `rear_view_inline` is `src/rear_view.c` built with `-DRG_INLINE` and linked with `src/ai_inline.cpp`, which compiles `src/ai_dist.cpp` unchanged (same detector, distance code and warm-up) and adds two entry points. The model is loaded at start, before the main loop. After each sent frame, at most once per 100 ms, the main (sending) thread runs the detector on that frame and writes the result into `/rg_ai`; the overlay then goes through the same `ai_overlay()` checks. No separate process, no SCHED_SPORADIC budget, no `RLIMIT_AS`; `RLIMIT_CORE` 0. The fault hooks are the same control-block fields, polled once per main-loop iteration (3 to 20 ms): crash = NULL write (the supervisor restarts `rear_view_inline` on exit, as it restarts `rear_view`), spin = the main thread goes to SCHED_RR 45 and loops (stops itself after 3 s), block = waits forever on a pipe; A-mem is not supported inline. Between test phases the harness kills the faulty `rear_view_inline` (as it kills `ai_dist` in C9). The default `rear_view` binary contains none of this code (checked: byte-identical to the build before the option was added).

Result (`results/c9b/`, pre-registered C9b-1: at least one of A-block / A-spin / A-crash below 99% within 2.0 s): A-block 0/30, A-spin 21/30, A-crash 29/30 (the one miss falls in a gap of the host recorder), no fault 30/30 (p99 41 ms against 8 ms in C9 N1). C9b-1 holds. What this supports, within this test only: in these faults, the separate process of section 11 kept the picture where the AI inside `rear_view`'s sending thread did not. It says nothing about other in-process designs (for example the AI in its own thread of `rear_view`), which were not tested. Which of the measures 1 to 4 above is responsible is also not separated by C9/C9b (C7 shows the effect of a budget on its own).

## 12. Optional depth distance (`RG_DEPTH`, default `auto`; test C9c)
What it is: a second, camera-only and **uncalibrated** distance source for things the object detector has no class for (walls, posts, boxes). A monocular depth network (Depth Anything V2 Small, community ncnn export, fp32, input 350x196, 2 threads) gives relative depth for every pixel; `ai_depth` turns it into metres with a floor fit and reports the nearest obstacle in the lower part of the picture. **No accuracy claim**: the camera values are placeholders, no ground truth was measured, and the scale comes from an assumed flat floor in view. It is **assistive only** and does not replace parking sensors.

```
 rear_view (40) --after the send: frame copy--> /rg_disp (seqlock) --read--> ai_dist (11) --> /rg_ai
                                                                   \--read--> ai_depth (11, 2 threads) --> /rg_depth (nearest obstacle, seqlock)
 rear_view reads /rg_ai and /rg_depth without waiting (<= 2 tries each), checks each result against its own sent-frame record
 (frame number AND capture time) and its own age limit (detection 500 ms, depth 800 ms), and attaches both records to the next frame.
 Every consumer (host viewer, screen_view, dist_tx) combines the two with rg_nearest() at its own moment (src/rg.h).
```

Processes and limits:
| Item | Value | Why |
|---|---|---|
| priority | `SCHED_SPORADIC` 11, budget 40 ms per 100 ms **per thread**, then 5 (`RG_DEPTH_BUDGET_MS`, `RG_DEPTH_PERIOD_MS`) | below every safety-path process (40 to 50) and below `dist_tx` / `screen_view` (12) |
| threads | 2 (`RG_DEPTH_THREADS`): the main thread and one OpenMP worker | the budget must hold for each compute thread, not only the one the supervisor started |
| memory | `RLIMIT_AS` 320 MB (`RG_DEPTH_MEM_MB`), `RLIMIT_CORE` 0 | address space measured 209 to 223 MB in steady state, peak resident 242 MB in the stage-2 experiment |
| model file | `/dev/shmem/rg_depth_196x350.param/.bin` (46 MB) | see "storage" below |
| watchdog | supervisor kills `ai_depth` after 5 s without heartbeat, restarts it on exit (exit 3 = model cannot be loaded: not restarted) | as `ai_dist` |

**Every compute thread gets the budget, and this was checked from the kernel.** The supervisor sets `SCHED_SPORADIC` before `exec` (the main thread). OpenMP workers inherit the creating thread's policy (QNX default `PTHREAD_INHERIT_SCHED`), and `ai_depth` additionally runs one parallel region after warm-up in which each thread logs what it inherited and then sets `SCHED_SPORADIC` 11 with the budget itself (`/tmp/rg_ai_depth.log`: `thread 0 tid 1 inherited policy=4 prio=11`, `thread 1 tid 2 inherited policy=4 prio=11`). `pidin` cannot show this reliably (it is started per sample and its `exec` waits for lower-priority file-system servers, so it always saw priority 5); `rg_ctl threads depth [n] [ms]` instead samples every thread's policy and priority through procfs (`DCMD_PROC_TIDSTATUS`) at priority 60 with the process file opened once. Result on the running stack (gear R, both AIs, 200 samples every 10 ms, `results/c9c/threads.txt`): healthy, tid 1 and tid 2 both `SCHED_SPORADIC`, priority 11 in 12 and 10 of 200 samples and 5 (budget used up) otherwise; during D-spin (every thread raised itself to 45 and loops), tid 1 at 45 in 82 and tid 2 at 45 in 80 of 200 samples, at 5 otherwise - each thread is limited to its 40 % at the high priority.

Floor fit and obstacle (`src/ai_depth.cpp`, all values environment variables, placeholders): camera height 1.0 m (`RG_DEPTH_CAM_H_M`), pitch 15 deg (`RG_DEPTH_PITCH_DEG`), horizontal field of view 65 deg (`RG_DEPTH_HFOV_DEG`). For a flat floor, the inverse distance of image row v is `1/Z(v) = tan(pitch + atan((v + 0.5 - cy) / f)) / h`. The network output d (larger = nearer) is fitted as `d = s * (1/Z) + t` over the floor band (rows from 70 % of the height down to the bumper mask, columns 5 to 95 %; per row the median, so an obstacle in part of the row does not spoil the fit; at least 8 rows, `s > 0`, correlation >= 0.6). The bottom 5 % of rows are masked (own bumper, `RG_DEPTH_BUMPER_FRAC`). In the search region (rows from 20 % down, columns 15 to 85 %) a pixel is an obstacle if its metric distance is below 5 m and below 0.8 x the floor distance expected for its row; the reported distance is the 10th percentile of those pixels (at least 2 % of the region), the box covers the pixels within 1.25 x that distance, and the label is WALL if the box is at least half the region wide, else OBSTACLE. If the fit fails, the result is "no depth distance" (state 1), never a guess.

Combination (`rg_nearest()` in `src/rg.h`, used by `screen_view`, `dist_tx` and, in Python, the host viewer): each source's state is re-checked at the moment of use against its own age limit (detection 500 ms, depth 800 ms); a stale or missing source is dropped on its own. The nearest fresh obstacle is shown (on a tie, the detection); "no obstacle" only if every configured source is fresh and clear; otherwise "no distance". A fresh person or animal detection (COCO person, bird .. giraffe) gets its own style (magenta band, thick box, "CHECK BEHIND") and CAN bit 3, even when the depth obstacle is nearer. Label: WALL / OBSTACLE for depth, the class name for detection; a second line shows both sources (`DETECT: ... / DEPTH: ...`).

Storage (why `/dev/shmem`): the VM's `/data` (qnx6, about 63 MB) has only about 20 MB free, and it gives deleted space back only after `sync`. The 46 MB model therefore goes to `/dev/shmem`, the QNX RAM file system (readable and writable, no subdirectories, nothing can be executed from it, empty after a reboot). `ai_depth` itself stays in `/data/home/root/rg`. `make deploy` (`scripts/depth_put.sh`) copies the model there on every deploy and checks the size; after `make vm-start` a `make deploy` is needed again, otherwise `RG_DEPTH=auto` runs without depth (a note) and `RG_DEPTH=on` stops with an error. Weights are never committed: `scripts/ai_download.sh` downloads the 518x518 export from a fixed commit (URLs, sizes and sha256 in the script), `scripts/depth_make_model.py` rewrites it for the fixed 350x196 input (sha256 checked by `depth_put.sh`).

Licence of the model: Depth Anything V2 Small weights are Apache-2.0 according to its authors; the ncnn conversion we use (github.com/FeiGeChuanShu/ncnn-android-depth_anything) states no licence of its own; the authors' training data includes data sets with non-commercial terms. We do not claim the weights are free of such conditions.

Measured speed (C9c D1, full stack: both AIs, Screen, infotainment load, gear R): **2.5 new depth results per second** (1,083 in 437 s of R time; interval p50 355 ms, p99 594 ms, max 823 ms); age of the source frame when a depth result was shown p50 568 ms, p99 774 ms, max 780 ms. Standalone (no other load) one inference + fit took 182 to 199 ms. The difference is the budget: `infotainment` (priority 10) uses about 0.6 CPU, and `ai_depth` gets priority 11 only for 40 ms per 100 ms per thread. We kept the budget instead of raising it, so the depth distance updates at about 3 per second, not the 5 per second assumed when the 800 ms age limit was set; this makes "no depth distance" frequent even without a fault (see the C9c table in the README).

C9c test hooks (test only): `rg_ctl depth crash|spin|block|mem` or `depth_fault_seq` in the control block: D-crash = NULL write; D-spin = **every** compute thread (an OpenMP parallel region) raises itself to priority 45, keeping `SCHED_SPORADIC` and the budget, records its tid / policy / priority in `/rg_depth`, and loops (stops itself after 10 s; the 5 s watchdog usually kills it first); D-block = blocking read on a pipe; D-mem = 1 MB allocations until `RLIMIT_AS` (stops after 20 s). Security note: like `ai_dist`, `ai_depth` always contains these hooks and `/rg_depth` is world-readable.

## 13. Number of CPUs and core pinning (`RG_VCPUS`, `RG_PIN`; test C10)
All results up to C9c were measured with **2 vCPUs and no pinning**: every process could run on either CPU, and the safety path was kept ahead
by priority only. Test C10 adds a second configuration: **4 vCPUs, safety path on cores 0-1, AI on cores 2-3.** It is a configuration of this
QEMU VM, **not a reproduction of any real automotive SoC** (core count, speed, caches, memory and the absence of a GPU/NPU all differ).

```
 cores 0-1 (cluster rgsafe, mask 0x3)                              cores 2-3 (cluster rgai, mask 0xc)
 supervisor 50, plms 50, gear_svc 48, cam_drv 45, rear_view 40,    ai_dist 11 (SCHED_SPORADIC 40/100 ms)
 screen_view 12 (+ screen, vncserv 11), dist_tx 12, can_vloop 12,  ai_depth 11 (SCHED_SPORADIC 40/100 ms on each of its 2 threads)
 infotainment 10 (and the C7 hog)
```

How it is done (QNX processor affinity):
- QNX 8.0 accepts a thread runmask only if it equals a **CPU cluster** defined by the startup program; the mkqnximage image defines only "all
  CPUs" and one cluster per CPU (`ThreadCtl` with mask 0x3 returned `EINVAL`). `scripts/vm.sh` therefore boots, with 4 vCPUs, a copy of the
  image's boot file built with `startup-x86 -c rgsafe:0x3,rgai:0xc` (docs/install.md). Nothing else in the image changes.
- `supervisor` (with `RG_PIN=auto` and >= 4 CPUs) first sets its own runmask and inherit mask to 0x3 (`ThreadCtl(_NTO_TCTL_RUNMASK_GET_AND_SET_INHERIT)`),
  so every process it forks inherits cores 0-1 (exec keeps the masks). In the forked child of `ai_dist` / `ai_depth` it sets both masks to
  0xc just before `exec`, so the AI process and every thread it creates (the libgomp OpenMP worker of `ai_depth` included) run on cores 2-3;
  `ai_depth` logs the runmask and inherit mask each compute thread actually has (`/tmp/rg_ai_depth.log`, `runmask=0xc inherit_mask=0xc`).
- **PLMS** starts `cam_drv` with runmask 0xf (all CPUs; seen in the kernel samples, the frame thread ran on cores 2-3 at first), so `cam_drv`
  pins itself to 0x3 as its first action. Before that, while the dynamic loader runs, it can be on any core for a moment. A `runmask` key that
  the PLMS binary contains was not accepted in our configuration attempts.
- `screen_view` starts the Screen server and `vncserv` with fork + exec, so they inherit 0x3. `rg_test` pins the C7 `hog` to 0x3 (it is
  infotainment load). The test harness `rg_test` itself, `rg_ctl`, ssh and the QNX system servers (io-sock, file systems, procnto's threads)
  are not pinned.
- Budgets and priorities are the same as with 2 vCPUs (C9c): pinning changes where threads may run, not how much CPU the AI may use at
  priority 11.

Checking it (`rg_ctl cpus [s] [ms]`, recorded for every C10 run with `RG_CPUS=1` as `<tag>.cpus.txt`): every 20 ms at priority 60 it reads every
thread of every stack process from the kernel (procfs `DCMD_PROC_TIDSTATUS`: state and `last_cpu`), re-scans `/proc` every 200 ms and
follows a forked child under the program it exec'd. C10-3 counts the samples in which a thread was **RUNNING** on a core outside its group.
`last_cpu` of a thread that is not running is not an execution record: a test program pinned to cores 0-1 never found itself on core 2-3
(`SchedGetCpuNum`), yet its `last_cpu` named core 2-3 about once per thousand reads while it was blocked (`results/c10/lastcpu_check/`). The
all-state counts are printed as well. A sampler cannot prove that no thread ever ran on the wrong core between samples; it estimates how often.

Results: README section 8.
