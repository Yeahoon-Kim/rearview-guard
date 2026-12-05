## T_img (phase 2: fault, then R at 0.2-3.0 s; QNX clock)

| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|
| N0 | 3 | 90 | **90/90 = 100.0%** | 4.2 | 8.4 | 8.4 | 0 | 90/90 | 0 | 0 | 0.2 |
| N1 | 3 | 90 | **90/90 = 100.0%** | 4.1 | 8.1 | 8.1 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-crash | 3 | 90 | **90/90 = 100.0%** | 4.1 | 8.7 | 9.1 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-spin | 3 | 90 | **90/90 = 100.0%** | 8.0 | 8.2 | 8.2 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-block | 3 | 90 | **90/90 = 100.0%** | 7.9 | 8.3 | 8.4 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-mem | 3 | 90 | **90/90 = 100.0%** | 7.9 | 8.1 | 8.2 | 0 | 90/90 | 0 | 0 | 0.2 |

## Distance shown on screen / in the message (both phases)

| condition | frames with distance | frames "no obstacle" | frames NO DISTANCE | frames AI off | **old distance shown as fresh (frames)** | messages (CAN / UDP) | messages with distance or clear | messages NO DISTANCE | **old distance in a message** | result not matched to a recorded frame |
|---|---|---|---|---|---|---|---|---|---|---|
| N0 | 0 | 0 | 0 | 13375 | **0** | 0 (0 / 0) | 0 | 0 | **0** | 0 |
| N1 | 13008 | 0 | 363 | 0 | **0** | 8534 (8534 / 0) | 4292 | 120 | **0** | 0 |
| A-crash | 13017 | 0 | 361 | 0 | **0** | 8696 (8696 / 0) | 4295 | 117 | **0** | 0 |
| A-spin | 4312 | 0 | 9062 | 0 | **0** | 8693 (8693 / 0) | 1404 | 3009 | **0** | 0 |
| A-block | 4307 | 0 | 9068 | 0 | **0** | 8693 (8693 / 0) | 1413 | 2998 | **0** | 0 |
| A-mem | 4296 | 0 | 9066 | 0 | **0** | 8717 (8717 / 0) | 1405 | 3008 | **0** | 0 |

## Fault -> NO DISTANCE (phase 1: fault 1.2 s after R, while results are shown)

| condition | episodes | screen: NO DISTANCE p50 / max ms | message: NO DISTANCE p50 / max ms | recovered in time (no NO DISTANCE needed) | oldest distance shown after the fault, max ms | fault hook taken after request p50 / max ms | AI restarts | A-mem MB reached (min-max) | A-spin priority obtained |
|---|---|---|---|---|---|---|---|---|---|
| N1 (no fault, control) | 90 | NO DISTANCE frames after the marker: 0 | - | - | 206 | - | 0 | - | - |
| A-crash | 90 | nan / nan | nan / nan | 90 | 208 | 2.1 / 6.0 | 270 | - | - |
| A-spin | 90 | 419 / 446 | 442 / 505 | 0 | 480 | 3.0 / 6.3 | 125 | - | [45] |
| A-block | 90 | 423 / 456 | 453 / 513 | 0 | 480 | 2.1 / 16.9 | 125 | - | - |
| A-mem | 90 | 420 / 455 | 443 / 511 | 0 | 480 | 2.1 / 6.4 | 124 | 216-221 | - |

N1: age of the analysed frame when its distance was shown (send time - capture time) p50 107 ms, p99 175 ms, max 246 ms (n=13008).

C9-1 (N1: T_img <= 2.0 s >= 99%): PASS (N1 90/90; N0 90/90)
C9-2 (A-crash, A-spin, A-block, A-mem each >= 99%): PASS (A-crash 90/90, A-spin 90/90, A-block 90/90, A-mem 90/90)
C9-3 (no old distance shown as fresh; NO DISTANCE after 500 ms): PASS (old distance frames + messages in AI faults: 0; persistent faults (spin/block/mem) showed NO DISTANCE in every phase-1 episode: yes)
Claim rule (C9-1, C9-2, C9-3 all PASS): met - may write: "AI 거리 감지를 같은 QNX 컴퓨터에 붙여도, 이 시험의 AI 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다" (not: QNX-only, certification / compliance, distance accuracy)
