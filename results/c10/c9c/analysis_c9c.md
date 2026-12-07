## T_img (phase 2: depth fault, then R at 0.2-3.0 s; QNX clock)

| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|
| D0 | 3 | 90 | **90/90 = 100.0%** | 5.1 | 9.2 | 9.9 | 0 | 90/90 | 0 | 0 | 0.2 |
| D1 | 3 | 90 | **90/90 = 100.0%** | 5.1 | 9.0 | 14.7 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-crash | 3 | 90 | **90/90 = 100.0%** | 7.9 | 9.1 | 9.2 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-spin | 3 | 90 | **90/90 = 100.0%** | 4.9 | 13.8 | 16.2 | 0 | 90/90 | 0 | 0 | 0.3 |
| D-block | 3 | 90 | **90/90 = 100.0%** | 7.8 | 8.9 | 9.0 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-mem | 3 | 90 | **90/90 = 100.0%** | 7.9 | 17.1 | 135.1 | 0 | 90/90 | 0 | 0 | 1.6 |

## Depth distance shown on screen / sent in the message (both phases)

| condition | frames depth distance | frames depth "clear" | frames no depth distance | frames depth off | **old depth shown as fresh (frames)** | messages | messages using depth / detection | messages NO DISTANCE | **old depth in a message** | **"clear" sent without depth** | distance without source time | depth result not matched to a recorded frame | detection > 500 ms shown (informative) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| D0 | 0 | 0 | 0 | 13366 | **0** | 0 | 0 / 0 | 0 | **0** | **0** | 0 | 0 | 0 |
| D1 | 9011 | 1323 | 3036 | 0 | **0** | 8450 | 1451 / 2868 | 383 | **0** | **0** | 0 | 0 | 0 |
| D-crash | 7674 | 1224 | 4463 | 0 | **0** | 10440 | 1318 / 2871 | 470 | **0** | **0** | 0 | 0 | 0 |
| D-spin | 2828 | 451 | 10086 | 0 | **0** | 10780 | 431 / 3040 | 1025 | **0** | **0** | 0 | 0 | 0 |
| D-block | 3154 | 402 | 9812 | 0 | **0** | 10459 | 473 / 3026 | 985 | **0** | **0** | 0 | 0 | 0 |
| D-mem | 2671 | 403 | 10211 | 0 | **0** | 11297 | 446 / 3082 | 971 | **0** | **0** | 0 | 0 | 0 |

## Fault -> no depth distance (phase 1: fault 1.2 s after R, while depth results are shown)

| condition | episodes | screen: no depth distance p50 / max ms | recovered in time | oldest depth shown after the fault, max ms | fault taken after request p50 / max ms | ai_depth restarts | ai_dist restarts | D-mem MB reached | D-spin lowest priority over threads | D-spin policy:prio per thread (count) |
|---|---|---|---|---|---|---|---|---|---|---|
| D1 (no fault, control) | 90 | no-depth frames after the marker: 296 | - | 783 | - | 0 | 0 | - | - | - |
| D-crash | 90 | 551 / 803 | 0 | 780 | 6.1 / 544.8 | 270 | 0 | - | - | - |
| D-spin | 90 | 499 / 780 | 0 | 798 | 6.0 / 927.6 | 118 | 0 | - | [45] | {'4:45': 304, '0:0': 56} |
| D-block | 90 | 536 / 779 | 0 | 782 | 32.6 / 517.0 | 118 | 0 | - | - | - |
| D-mem | 90 | 518 / 760 | 0 | 780 | 6.0 / 828.0 | 119 | 0 | 62-110 | - | - |

D1 depth result age when shown (send time - capture time of its source frame): p50 541 ms, p99 775 ms, max 783 ms (n=10334).
D1 depth update rate: 2.54 new results/s during R (1109 results in 437 s); interval between new results p50 350 ms, p99 610 ms, max 1347 ms.
D1 ai_depth results over the whole runs (incl. gear D and set-up): 1293 in 845 s = 1.53/s.
D1 thread registration (first run): `DEPTHREADY 1 t_ready=13249804405612 threads=1:4:11(inh 4:11),2:4:11(inh 4:11) sporadic=4`

C9c-1 (D1: T_img <= 2.0 s >= 99%): PASS (D1 90/90, p50/p99/max 5/9/15 ms; baseline D0 90/90, p50/p99/max 5/9/10 ms)
C9c-2 (D-crash, D-spin, D-block, D-mem each >= 99%): PASS (D-crash 90/90, p50/p99/max 8/9/9 ms; D-spin 90/90, p50/p99/max 5/14/16 ms; D-block 90/90, p50/p99/max 8/9/9 ms; D-mem 90/90, p50/p99/max 8/17/135 ms)
C9c-3 (no depth distance older than 800 ms shown or sent as fresh; no depth distance instead): PASS (old depth frames + messages + clear-without-depth in depth faults: 0; persistent faults (spin/block/mem) showed no depth distance in every phase-1 episode: yes)
Claim rule (C9c-1, C9c-2, C9c-3 all PASS): met - may write: "AI 두 개(물체 탐지·깊이)를 같은 QNX 컴퓨터에 붙여도 이 시험의 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다" (not: accuracy, QNX-only, certification)
