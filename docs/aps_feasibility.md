# Adaptive Partitioning (APS) feasibility check

Date: 2026-12-05. Static check only (SDP files and binaries); no VM run, no code change.

## Verdict
**APS is not usable with our QNX SDP 8.0 / mkqnximage VM.** The kernel we ship says so itself.

## Evidence (QNX SDP 8.0 in WSL, `~/qnx800`; VM image built by mkqnximage in `~/qnxvm/output`)
- `strings procnto-smp-instr` (the only procnto in `target/qnx/x86_64/boot/sys/`, the kernel the VM image is built from) contains the literal message **"APS is no longer supported"**.
- No `aps` utility anywhere in the SDP (`sbin`, `usr/sbin`, `usr/bin`, host tools). No `sys/sched_aps.h` file in `usr/include/sys/`.
- No documentation page about adaptive partitioning in the installed help (the only "partition" pages are about file systems and PCI).
- Leftovers remain as dead interface: `SCHED_EXT_APS`, `SCRIPT_TYPE_EXTSCHED_APS` (`sched.h`), `PROCMGR_AID_APS_ROOT`, `PROCMGR_EVENT_APS_BANKRUPTCY` strings in procnto. These show the feature existed in earlier releases but are not a working scheduler in 8.0. They must not be presented as APS support.
- Not run in the VM (`aps show`, `procnto -?`, `on -X`): `aps` does not exist to run, and the kernel string already answers the question. If wanted, a 2-minute confirmation is possible (`pidin`/`ls /proc/boot`), but it cannot change the verdict.
- Licensing/build: nothing to check because the feature is absent; the SDP license we have does not include a separate APS add-on that we could find.

## Alternatives present in this SDP
| Candidate | Present? | What it gives | Fit |
|---|---|---|---|
| **SCHED_SPORADIC** (`sched_ss_*` in `sched.h`; docs `kernel_Sporadic_scheduling.html`) | Yes, in kernel and headers | Per-thread CPU **cap**: a thread runs at normal priority N for budget C per period T, then drops to low priority L | Best fit. Run `infotainment` at a high normal priority with a sporadic cap (e.g. C=30 ms / T=100 ms, L below the safety path). Even when it busy-loops at high priority, its CPU use is bounded to its budget (30% per CPU), which the current "no busy loop at 35 or above" rule prevented us from testing |
| PLMS (already used, Q3; since test C8 the default restart service for `cam_drv`) | Yes | Process restart policy | Already in use; not a CPU budget |
| tracelogger / kernel trace (instrumented procnto) | Yes | Shows who ran when | Good for the video: evidence of the cap in a kernel event trace |
| QNX 8 containers (`sys/container.h`) | Headers only | Namespace/ID isolation | Unverified; no CPU limit found in headers. Not recommended without a short probe |

## Minimal experiment design (initial draft, superseded)
> **Superseded draft.** This section is the first sketch, written before the test was registered. The registered design and criteria are test C7 in the project plan (`docs/concept.md` of the project, not part of this repository): n = 90 per variant (30 x 3), C >= 99%, B < 99%, A >= 99%, no frame-gap criterion, low priority 10. The test has since been run: results in README section 4 and `results/c7/`. The draft text below is kept unchanged for the record.
Goal (draft): show that a CPU-hungry infotainment **cannot** delay the rear view, and what changes versus priority only.
- Setup: same VM, same processes. Infotainment simulator replaced by `hog`, a pure busy loop on every core, in three variants: (A) priority 10 (current safe setting); (B) priority 45 `SCHED_RR`, uncapped (expected to starve things, kept as the negative control, 3 s auto-kill, supervisor above it); (C) priority 45 `SCHED_SPORADIC`, C=30 ms, T=100 ms (30%), low priority 5.
- Run: gear to R at t=0, observe 2.0 s window; metrics = `T_img` (first fresh frame), frame gap max, warning count, over n=20 per variant (VM noise is large; report medians and max).
- Draft pass rule (superseded, not the registered criterion): C meets `T_img` < 2.0 s and frame gap < 200 ms in 100%; B shows a clear failure (otherwise the test has no power).
- New compared with the priority-only rule: priority only needs the safety path to be strictly above everything, so the head unit may never run high even when it legitimately needs responsiveness. With a sporadic cap the head unit can run at high priority yet is bounded. Also demonstrates a defence against a **priority-inversion-style mistake** (someone sets a low-value task too high).
- Time estimate: build `hog` variant + runner about 1.5 h, VM runs about 20 min (UDP 7840 range, VM stopped after), write-up 1 h. Total about 3 h.

## Honest limits
- SCHED_SPORADIC is a **per-thread cap, not a guaranteed share** for a group of processes. APS provides partition budgets with unused time re-lent to others; sporadic does not do that. We cannot claim APS-style partition guarantees.
- Linux can do the same job (cgroup `cpu.max`, `SCHED_DEADLINE`, RT throttling). The result shows QNX offers the capability in the base kernel, not that Linux cannot. The earlier Linux runs also showed structure matters more than OS.
- The VM's timing noise (up to tens of ms) limits fine-grained claims; a 30% cap is visible, a 1 ms precision is not.
- A cap only controls CPU time; it does not cover memory, locks or I/O contention.
