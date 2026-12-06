## T_img (phase 2: depth fault, then R at 0.2-3.0 s; QNX clock)

| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|
| D0 | 3 | 90 | **90/90 = 100.0%** | 4.1 | 8.3 | 8.5 | 0 | 90/90 | 0 | 0 | 0.3 |
| D1 | 3 | 90 | **90/90 = 100.0%** | 7.9 | 8.3 | 8.8 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-crash | 3 | 90 | **90/90 = 100.0%** | 4.2 | 8.2 | 8.7 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-spin | 3 | 90 | **90/90 = 100.0%** | 8.0 | 37.0 | 39.0 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-block | 3 | 90 | **90/90 = 100.0%** | 4.1 | 8.8 | 9.0 | 0 | 90/90 | 0 | 0 | 0.2 |
| D-mem | 3 | 90 | **90/90 = 100.0%** | 4.1 | 8.1 | 8.2 | 0 | 90/90 | 0 | 0 | 0.2 |

## Depth distance shown on screen / sent in the message (both phases)

| condition | frames depth distance | frames depth "clear" | frames no depth distance | frames depth off | **old depth shown as fresh (frames)** | messages | messages using depth / detection | messages NO DISTANCE | **old depth in a message** | **"clear" sent without depth** | distance without source time | depth result not matched to a recorded frame | detection > 500 ms shown (informative) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| D0 | 0 | 0 | 0 | 13356 | **0** | 0 | 0 / 0 | 0 | **0** | **0** | 0 | 0 | 0 |
| D1 | 9316 | 1145 | 2904 | 0 | **0** | 8450 | 1425 / 2821 | 412 | **0** | **0** | 0 | 0 | 0 |
| D-crash | 8222 | 1038 | 4118 | 0 | **0** | 9698 | 1259 / 2927 | 438 | **0** | **0** | 0 | 0 | 0 |
| D-spin | 3309 | 420 | 9438 | 0 | **0** | 9695 | 527 / 3057 | 909 | **0** | **0** | 0 | 0 | 0 |
| D-block | 3262 | 386 | 9714 | 0 | **0** | 9726 | 480 / 3205 | 801 | **0** | **0** | 0 | 0 | 0 |
| D-mem | 3244 | 551 | 9574 | 0 | **0** | 9710 | 551 / 3193 | 780 | **0** | **0** | 0 | 0 | 0 |

## Fault -> no depth distance (phase 1: fault 1.2 s after R, while depth results are shown)

| condition | episodes | screen: no depth distance p50 / max ms | recovered in time | oldest depth shown after the fault, max ms | fault taken after request p50 / max ms | ai_depth restarts | ai_dist restarts | D-mem MB reached | D-spin lowest priority over threads | D-spin policy:prio per thread (count) |
|---|---|---|---|---|---|---|---|---|---|---|
| D1 (no fault, control) | 90 | no-depth frames after the marker: 217 | - | 780 | - | 0 | 0 | - | - | - |
| D-crash | 90 | 619 / 776 | 0 | 780 | 5.2 / 413.8 | 270 | 0 | - | - | - |
| D-spin | 90 | 669 / 786 | 0 | 797 | 5.1 / 440.2 | 119 | 0 | - | [45] | {'4:45': 302, '0:0': 58} |
| D-block | 90 | 659 / 779 | 0 | 780 | 6.5 / 565.3 | 119 | 0 | - | - | - |
| D-mem | 90 | 671 / 767 | 0 | 779 | 6.1 / 429.1 | 119 | 0 | 96-110 | - | - |

D1 depth result age when shown (send time - capture time of its source frame): p50 568 ms, p99 774 ms, max 780 ms (n=10461).
D1 depth update rate: 2.48 new results/s during R (1083 results in 437 s); interval between new results p50 355 ms, p99 594 ms, max 823 ms.
D1 ai_depth results over the whole runs (incl. gear D and set-up): 1271 in 845 s = 1.50/s.
D1 thread registration (first run): `DEPTHREADY 1 t_ready=2186172033565 threads=1:4:11(inh 4:11),2:4:11(inh 4:11) sporadic=4`

C9c-1 (D1: T_img <= 2.0 s >= 99%): PASS (D1 90/90, p50/p99/max 8/8/9 ms; baseline D0 90/90, p50/p99/max 4/8/9 ms)
C9c-2 (D-crash, D-spin, D-block, D-mem each >= 99%): PASS (D-crash 90/90, p50/p99/max 4/8/9 ms; D-spin 90/90, p50/p99/max 8/37/39 ms; D-block 90/90, p50/p99/max 4/9/9 ms; D-mem 90/90, p50/p99/max 4/8/8 ms)
C9c-3 (no depth distance older than 800 ms shown or sent as fresh; no depth distance instead): PASS (old depth frames + messages + clear-without-depth in depth faults: 0; persistent faults (spin/block/mem) showed no depth distance in every phase-1 episode: yes)
Claim rule (C9c-1, C9c-2, C9c-3 all PASS): met - may write: "AI 두 개(물체 탐지·깊이)를 같은 QNX 컴퓨터에 붙여도 이 시험의 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다" (not: accuracy, QNX-only, certification)
