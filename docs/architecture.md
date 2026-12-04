# Architecture

Rearview Guard is a reference design plus a measurement kit for one requirement: **show the rear-camera picture within 2.0 s of shifting into reverse, and never show an old picture as if it were live, even when the infotainment software or the camera driver misbehaves.**

## 1. Components (all are separate QNX processes)

| Process | Priority (SCHED_RR) | Role |
|---|---|---|
| `supervisor` | 50 | Starts everything at once (staged start: nothing waits for the head unit), restarts anything that exits (`waitpid`), probes `cam_drv` every 100 ms, kills it after 300 ms without progress |
| `gear_svc` | 48 | Receives the gear lever input (UDP 127.0.0.1:7835), keeps the gear state in shared memory, sends an event to `rear_view` (UDP 127.0.0.1:7836) |
| `cam_drv` | 45 | The camera driver, written as a **QNX resource manager** (`/dev/rg_cam0`, a user-space process). Makes a synthetic 30 fps frame (sequence number, capture time, checksum). Has a fault-injection hook that simulates driver bugs |
| `rear_view` | 40 | The rear-view application. Sends a frame to the display path only if it is fresh and valid; otherwise sends a "camera fault" warning |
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
 +-------------------+              | infotainment (10): the thing that fails            |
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
| Driver crash (NULL pointer, SIGSEGV) | `cam_drv` | `waitpid` sees it at once, restart in about 40 ms. Only this process dies |
| Driver endless loop / blocked on a lock | `cam_drv` | The driver is alive but silent: the 100 ms probe does not make progress for 300 ms -> `SIGKILL` -> restart (about 0.3 s). Rear view warns if the gap exceeds 250 ms |
| Driver frozen (alive, same frame forever) | `cam_drv` | Not accepted by `rear_view` (no new sequence) -> warning; supervisor kills and restarts it |
| Driver sends black or damaged frames | `cam_drv` | Rejected by `rear_view` -> warning (the supervisor does not look at pixels; a restart would not necessarily help) |
| "Fault code latch" (driver may not restart until next ignition) | test hook `latch` | The warning stays until the latch is released |

The kernel never runs the driver's code: a crash or hang is an ordinary process failure. That is the property the comparison in the README is about.

## 5. The monolithic baseline (`mono`)
For comparison, `infotainment mono` contains the rear-view function inside its own main loop (gear event, camera read, display), the way recall descriptions read ("the head unit shows the camera image"). Same camera code, same freshness filter, same QNX; only the structure differs. This is **our model**, not any manufacturer's real software, and uses the same freshness filter, so "no stale frames" is not a difference between the two structures; the differences are availability (picture within 2.0 s when the head unit is frozen) and the warning path.

## 6. Time base and measurements
All timestamps are the VM's `CLOCK_MONOTONIC`. `T_img` = gear lever sends R -> `rear_view` is about to `sendto` the first fresh valid frame. The display path ends at the UDP send (the VM has no graphics device); real display composition latency is not included. The host viewer re-checks every frame against the exact synthetic image for its sequence number (independent of the QNX-side checks).

## 7. Packet format (VM -> host, UDP 7830)
64-byte header (`struct '<4I4q4I'`: magic, kind, rid, seq, t_cap, t_rsent, t_rrecv, t_send, flags, reason, aux, pad) + 256x192 pixels for kind 1 (frame). Kinds: 1 frame, 2 warning, 3 state (gear R engaged or idle), 4 text event. See `src/rg.h`.

## 8. Ports used
UDP 7830 (VM -> host display path), TCP 7831 (host web viewer), UDP 7835/7836 (loopback inside the VM).

## 9. Test-only options (C7 CPU budget cap, C8 PLMS restart)
- `hog` (`src/hog.c`, test C7, `make c7`): an infotainment CPU load with one busy thread per CPU for 3 s, in three variants: A = `SCHED_RR` priority 10; B = `SCHED_RR` priority 45, uncapped (negative control: everything below 45 starves, including `rear_view` and the network stack `io-sock`, priority 21, that carries the gear event and the display packets); C = `SCHED_SPORADIC` priority 45 with a budget of 30 ms per 100 ms period, then priority 10 until replenished. Safety for B: the busy threads exit at 3 s, the hog main thread (priority 55) exits at 3 s, `alarm()` backs it up, `rg_test` (priority 60) kills it at 3.3 s, and `scripts/c7.sh` restarts the VM if it stops answering after a run. SCHED_SPORADIC is a per-thread cap, not a partition budget shared by a group of processes (adaptive partitioning, APS, is not supported by QNX SDP 8.0, see `docs/aps_feasibility.md`).
- `RG_SUP=plms` (test C8, `make c8`): the supervisor does not start `cam_drv`; it starts QNX PLMS (Process Launcher and Monitor Service, copied from the SDP by `scripts/plms_put.sh`, instance `/dev/rg_plms`, threads at priority 50, configuration `scripts/rg_plms.cfg`, `repair=RESTART`, no restart wait). PLMS starts `cam_drv` and restarts it whenever it exits. The supervisor keeps the probe and the 300 ms stall decision and kills a stalled driver; PLMS then restarts it. Default (`builtin`): the supervisor restarts `cam_drv` itself, as in section 4.
