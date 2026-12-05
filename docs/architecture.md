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
64-byte header (`struct '<4I4q4I'`: magic, kind, rid, seq, t_cap, t_rsent, t_rrecv, t_send, flags, reason, aux, pad) + 256x192 pixels for kind 1 (frame). Kinds: 1 frame, 2 warning, 3 state (gear R engaged or idle), 4 text event. See `src/rg.h`.

## 8. Ports used
UDP 7830 (VM -> host display path), TCP 7831 (host web viewer), UDP 7835/7836 (loopback inside the VM), TCP 5900 in the VM (`vncserv`, only with the Screen output).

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
