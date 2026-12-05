## C9b: AI inside rear_view (RG_AI=inline) - T_img (phase 2: fault, then R at 0.2-3.0 s; QNX clock)

| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no picture while R was held (2.5 s) | of the R events without a picture in 2.0 s: camera-fault warning sent in 2.0 s | phase-1 R (informative) <= 2.0 s | rear_view restarts (harness resets included) | fault hook taken p50 / max ms | spin priority obtained | VM ping gap max s | R events not covered by the recorder | T_img <= 2.0 s among covered R events (informative) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| I-N1 | 1 | 30 | **30/30 = 100.0%** | 7.9 | 41.1 | 41.1 | 0 | 0/0 | 30/30 | 0 | - / - | - | 0.5 | 0 | 30/30 |
| I-crash | 1 | 30 | **29/30 = 96.7%** | 8.0 | 12.8 | 12.8 | 1 | 0/1 | 28/30 | 90 | 10.0 / 57.3 | - | 0.8 | 1 | 29/29 |
| I-spin | 1 | 30 | **21/30 = 70.0%** | 1285.0 | 2338.0 | 2338.0 | 5 | 0/9 | 30/30 | 60 | 8.1 / 58.9 | [45] | 0.3 | 0 | 21/30 |
| I-block | 1 | 30 | **0/30 = 0.0%** | - | - | - | 30 | 0/30 | 30/30 | 30 | 9.1 / 39.0 | - | 0.7 | 0 | 0/30 |

## Normal (no fault) T_img: inline vs. C9 N1 (separate process; no criterion)

| configuration | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms |
|---|---|---|---|---|---|
| C9 N1: AI in a separate process (results/c9, 3 reps) | 90 | 90/90 = 100.0% | 4.1 | 8.1 | 8.1 |
| C9b I-N1: AI inside rear_view | 30 | 30/30 = 100.0% | 7.9 | 41.1 | 41.1 |

C9b-1 (변별력): I 구성에서 A-block·A-spin·A-crash 중 하나 이상이 T_img ≤2.0 s <99%.
  -> HOLDS: A-crash 29/30 = 96.7%, A-spin 21/30 = 70.0%, A-block 0/30 = 0.0%
Claim rule: met - may write: "같은 고장에서 AI를 후방 영상 프로그램 안에 넣으면 후방 영상이 끊기고, 별도 프로세스로 떼면 유지된다(이 시험 범위)". Not: anything about a separate thread inside the same process (not tested).
