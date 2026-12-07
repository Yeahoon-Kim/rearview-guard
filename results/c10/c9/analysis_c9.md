## T_img (phase 2: fault, then R at 0.2-3.0 s; QNX clock)

| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|
| N0 | 3 | 90 | **90/90 = 100.0%** | 5.0 | 10.0 | 11.0 | 0 | 90/90 | 0 | 0 | 0.2 |
| N1 | 3 | 90 | **90/90 = 100.0%** | 7.7 | 24.5 | 26.0 | 0 | 90/90 | 0 | 0 | 0.5 |
| A-crash | 3 | 90 | **90/90 = 100.0%** | 6.2 | 14.9 | 26.6 | 0 | 90/90 | 0 | 0 | 0.3 |
| A-spin | 3 | 90 | **90/90 = 100.0%** | 5.1 | 9.7 | 10.0 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-block | 3 | 90 | **90/90 = 100.0%** | 7.7 | 9.2 | 9.8 | 0 | 90/90 | 0 | 0 | 0.2 |
| A-mem | 3 | 90 | **90/90 = 100.0%** | 8.0 | 9.7 | 10.0 | 0 | 90/90 | 0 | 0 | 0.2 |

## Distance shown on screen / in the message (both phases)

| condition | frames with distance | frames "no obstacle" | frames NO DISTANCE | frames AI off | **old distance shown as fresh (frames)** | messages (CAN / UDP) | messages with distance or clear | messages NO DISTANCE | **old distance in a message** | result not matched to a recorded frame |
|---|---|---|---|---|---|---|---|---|---|---|
| N0 | 0 | 0 | 0 | 13369 | **0** | 0 (0 / 0) | 0 | 0 | **0** | 0 |
| N1 | 12914 | 0 | 449 | 0 | **0** | 8537 (8537 / 0) | 4263 | 151 | **0** | 0 |
| A-crash | 12719 | 0 | 632 | 0 | **0** | 9004 (9004 / 0) | 4198 | 213 | **0** | 0 |
| A-spin | 4266 | 0 | 9092 | 0 | **0** | 8834 (8834 / 0) | 1414 | 2997 | **0** | 0 |
| A-block | 4258 | 0 | 9106 | 0 | **0** | 8822 (8822 / 0) | 1418 | 2996 | **0** | 0 |
| A-mem | 4225 | 0 | 9140 | 0 | **0** | 8938 (8938 / 0) | 1409 | 3004 | **0** | 0 |

## Fault -> NO DISTANCE (phase 1: fault 1.2 s after R, while results are shown)

| condition | episodes | screen: NO DISTANCE p50 / max ms | message: NO DISTANCE p50 / max ms | recovered in time (no NO DISTANCE needed) | oldest distance shown after the fault, max ms | fault hook taken after request p50 / max ms | AI restarts | A-mem MB reached (min-max) | A-spin priority obtained |
|---|---|---|---|---|---|---|---|---|---|
| N1 (no fault, control) | 90 | NO DISTANCE frames after the marker: 1 | - | - | 479 | - | 0 | - | - |
| A-crash | 90 | 427 / 497 | 450 / 538 | 73 | 498 | 4.0 / 175.1 | 270 | - | - |
| A-spin | 90 | 424 / 448 | 469 / 537 | 0 | 482 | 3.0 / 38.5 | 124 | - | [45] |
| A-block | 90 | 426 / 471 | 480 / 541 | 0 | 480 | 3.0 / 140.6 | 125 | - | - |
| A-mem | 90 | 423 / 485 | 468 / 528 | 0 | 479 | 3.1 / 64.7 | 121 | 149-221 | - |

N1: age of the analysed frame when its distance was shown (send time - capture time) p50 113 ms, p99 281 ms, max 481 ms (n=12914).

C9-1 (N1: T_img <= 2.0 s >= 99%): PASS (N1 90/90; N0 90/90)
C9-2 (A-crash, A-spin, A-block, A-mem each >= 99%): PASS (A-crash 90/90, A-spin 90/90, A-block 90/90, A-mem 90/90)
C9-3 (no old distance shown as fresh; NO DISTANCE after 500 ms): PASS (old distance frames + messages in AI faults: 0; persistent faults (spin/block/mem) showed NO DISTANCE in every phase-1 episode: yes)
Claim rule (C9-1, C9-2, C9-3 all PASS): met - may write: "AI 거리 감지를 같은 QNX 컴퓨터에 붙여도, 이 시험의 AI 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다" (not: QNX-only, certification / compliance, distance accuracy)
