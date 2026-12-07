| variant | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | frame gap max: p50 / max ms | stale frames | bad frames | cam_drv restarts | rear_view lost | supervisor lost | hog exit != 0 / killed by harness | VM ping gap: max s (per run) | VM unresponsive total s (gaps > 0.5 s) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| A: priority 10 (control) | 90 | **90/90 = 100.0%** | 5.0 | 9.1 | 9.7 | 0 | 40 / 53 | 0 | 0 | 0 | 0 | 0 | 0 / 0 | 0.2, 0.2, 0.2 | 0.0 |
| B: priority 45, uncapped (negative control) | 90 | **70/90 = 77.8%** | 1224.3 | 2469.2 | 2495.0 | 4 | 38 / 45 | 0 | 0 | 0 | 0 | 0 | 0 / 0 | 0.2, 0.2, 0.2 | 0.0 |
| C: priority 45 + SCHED_SPORADIC 30 ms / 100 ms, low 10 | 90 | **89/90 = 98.9%** | 17.1 | 1235.0 | 2335.3 | 0 | 63 / 1044 | 0 | 0 | 3 | 0 | 0 | 3 / 4 | 0.2, 0.2, 1.4 | 7.4 |

- hog A: variant=A policy="SCHED_RR prio 10" cpus=4 threads=4 err=0 ms=3000
- hog B: variant=B policy="SCHED_RR prio 45 uncapped" cpus=4 threads=4 err=0 ms=3000
- hog C: variant=C policy="SCHED_SPORADIC prio 45 budget 30ms/100ms low 10" cpus=4 threads=4 err=0 ms=3000
- B failures by R delay after load start d: 20 events, d from 0.20 to 0.89 s (the load stops itself at 3.0 s, so R with d >= about 1.0 s can still get a picture within 2.0 s)
- host watchdog events (vm_events.txt): none

C7-1 (C >= 99%): FAIL | C7-2 (B < 99%, test can discriminate): PASS | C7-3 (A >= 99%): PASS
Claim rule (C7-1 and C7-2): NOT met - no claim that the budget cap protects the rear view
