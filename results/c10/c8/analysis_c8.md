| restart by | fault | R events | T_img <= 2.0 s | p50 ms | max ms | no image | recovery (fault -> cam ready) p50 / max ms | not recovered | detection p50 / max ms | stale frames | bad frames | rear_view lost | supervisor lost | not healthy at start | VM ping gap max s |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| PLMS (QNX service) | crash | 90 | **90/90 = 100.0%** | 16.0 | 20.1 | 0 | 40 / 201 | 0 | 39 / 62 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| PLMS (QNX service) | spin | 90 | **90/90 = 100.0%** | 16.0 | 126.9 | 0 | 267 / 324 | 0 | 260 / 319 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| PLMS (QNX service) | block | 90 | **90/90 = 100.0%** | 16.0 | 84.0 | 0 | 266 / 325 | 0 | 260 / 319 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| our supervisor (RG_SUP=builtin) | crash | 90 | **90/90 = 100.0%** | 16.0 | 21.0 | 0 | 39 / 58 | 0 | 35 / 54 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| our supervisor (RG_SUP=builtin) | spin | 90 | **90/90 = 100.0%** | 16.1 | 118.1 | 0 | 263 / 323 | 0 | 259 / 319 | 0 | 0 | 0 | 0 | 0 | 0.2 |
| our supervisor (RG_SUP=builtin) | block | 90 | **90/90 = 100.0%** | 16.1 | 84.0 | 0 | 268 / 317 | 0 | 260 / 311 | 0 | 0 | 0 | 0 | 0 | 0.2 |

PLMS deployment / dry run: plms_dry_run_rc=0 PLMS copied to 192.168.122.168:/data/home/root/rg (configuration dry run OK)

C8-1 (PLMS configuration, crash/spin/block all >= 99%): PASS
Claim rule: met - restart can be stated as done by the QNX PLMS service
