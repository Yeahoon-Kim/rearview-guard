| restart by | fault | R events | T_img <= 2.0 s | p50 ms | max ms | no image | recovery (fault -> cam ready) p50 / max ms | not recovered | detection p50 / max ms | stale frames | bad frames | rear_view lost | supervisor lost | not healthy at start | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| PLMS (QNX service) | crash | 90 | **90/90 = 100.0%** | 16.1 | 22.0 | 0 | 35 / 94 | 0 | 34 / 94 | 0 | 0 | 0 | 0 | 0 | 0.5 |
| PLMS (QNX service) | spin | 90 | **90/90 = 100.0%** | 16.0 | 106.0 | 0 | 258 / 321 | 0 | 254 / 318 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| PLMS (QNX service) | block | 90 | **90/90 = 100.0%** | 16.1 | 124.1 | 0 | 266 / 318 | 0 | 264 / 316 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| our supervisor (default) | crash | 90 | **90/90 = 100.0%** | 16.0 | 20.2 | 0 | 34 / 78 | 0 | 31 / 73 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| our supervisor (default) | spin | 90 | **90/90 = 100.0%** | 16.0 | 77.1 | 0 | 263 / 318 | 0 | 259 / 315 | 0 | 0 | 0 | 0 | 0 | 0.8 |
| our supervisor (default) | block | 90 | **90/90 = 100.0%** | 16.0 | 107.9 | 0 | 267 / 322 | 0 | 264 / 319 | 0 | 0 | 0 | 0 | 0 | 0.6 |

PLMS deployment / dry run: plms_dry_run_rc=0

C8-1 (PLMS configuration, crash/spin/block all >= 99%): PASS
Claim rule: met - restart can be stated as done by the QNX PLMS service
