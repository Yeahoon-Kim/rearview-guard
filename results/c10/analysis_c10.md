# C10: 4 vCPUs with core pinning vs 2 vCPUs (same tests, same criteria, same repetitions)

4 cores is a test configuration of this QEMU VM, not a reproduction of any real automotive SoC. 2-core results stay as measured (the tighter condition).

## Verdicts side by side

| test (criterion) | 2 vCPUs, no pinning (results/) | 4 vCPUs, pinned (results/c10/) |
|---|---|---|
| make test (3 checks) | PASS | PASS |
| bench, C2 level (isolated >= 99 % in every fault) | PASS (no fault 20/20, infotainment frozen 20/20, infotainment endless loop / CPU hog 20/20, infotainment crash 24/24, camera driver crash 20/20, camera driver endless loop 20/20, camera driver blocked 20/20) | PASS (no fault 20/20, infotainment frozen 20/20, infotainment endless loop / CPU hog 20/20, infotainment crash 24/24, camera driver crash 20/20, camera driver endless loop 20/20, camera driver blocked 20/20) |
| C4 | PASS | PASS |
| C9-1 | PASS | PASS |
| C9-2 | PASS | PASS |
| C9-3 | PASS | PASS |
| C9c-1 | PASS | PASS |
| C9c-2 | PASS | PASS |
| C9c-3 | PASS | PASS |

## T_img details (from each analysis)

| test | 2 vCPUs | 4 vCPUs |
|---|---|---|
| C9-1 | N1 90/90; N0 90/90 | N1 90/90; N0 90/90 |
| C9-2 | A-crash 90/90, A-spin 90/90, A-block 90/90, A-mem 90/90 | A-crash 90/90, A-spin 90/90, A-block 90/90, A-mem 90/90 |
| C9c-1 | D1 90/90, p50/p99/max 8/8/9 ms; baseline D0 90/90, p50/p99/max 4/8/9 ms | D1 90/90, p50/p99/max 5/9/15 ms; baseline D0 90/90, p50/p99/max 5/9/10 ms |
| C9c-2 | D-crash 90/90, p50/p99/max 4/8/9 ms; D-spin 90/90, p50/p99/max 8/37/39 ms; D-block 90/90, p50/p99/max 4/9/9 ms; D-mem 90/90, p50/p99/max 4/8/8 ms | D-crash 90/90, p50/p99/max 8/9/9 ms; D-spin 90/90, p50/p99/max 5/14/16 ms; D-block 90/90, p50/p99/max 8/9/9 ms; D-mem 90/90, p50/p99/max 8/17/135 ms |

## Depth (D1, both AIs healthy)

| measure | 2 vCPUs | 4 vCPUs |
|---|---|---|
| frames with "no depth distance" (of frames with depth on) | 2904/13365 = 21.7 % | 3036/13370 = 22.7 % |
| new depth results per second during R | 2.48 | 2.54 |
| interval between new depth results p50 / p99 / max ms | 355/594/823 | 350/610/1347 |
| age of the shown depth result p50 / p99 / max ms | 568/774/780 | 541/775/783 |

## CPU pinning (kernel samples: rg_ctl cpus at priority 60 every 20 ms during every 4-core run)

runs: 119, sample files: 119, runs without a sample file: 0 ; files with a problem: none; sampling rounds: 914316
PIN lines in the run logs: ['PIN ncpu=4 pin=on safe_mask=0x3 ai_mask=0xc']

Samples where the thread was RUNNING (executing at the sampling instant; used for C10-3):

| group | cpu0 | cpu1 | cpu2 | cpu3 |
|---|---|---|---|---|
| safety | 299467 | 324646 | 43 | 8 |
| ai | 42 | 33 | 214403 | 214933 |

All samples whatever the thread state (last_cpu; informative: for a blocked thread the kernel can name a CPU it did not execute on, see results/c10/lastcpu_check/):

| group | cpu0 | cpu1 | cpu2 | cpu3 |
|---|---|---|---|---|
| safety | 13947450 | 16695807 | 14046 | 18371 |
| ai | 859 | 740 | 1026334 | 1036054 |

| program | threads seen (all runs) | running cpu0 | running cpu1 | running cpu2 | running cpu3 | all-state cpu0..3 |
|---|---|---|---|---|---|---|
| ai_depth | 2877 | 33 | 28 | 151811 | 151021 | 453/404/620520/627520 |
| ai_dist | 1461 | 9 | 5 | 62592 | 63912 | 406/336/405814/408534 |
| cam_drv | 4291 | 4765 | 4771 | 2 | 0 | 882846/872104/47/61 |
| can_vloop | 105 | 135 | 132 | 0 | 0 | 411622/408906/0/0 |
| dist_tx | 105 | 192 | 202 | 0 | 0 | 412230/408195/79/40 |
| gear_svc | 119 | 17 | 19 | 1 | 1 | 496796/408739/668/526 |
| hog | 1350 | 27290 | 27568 | 0 | 0 | 87014/83643/127/6 |
| infotainment | 127 | 244496 | 269253 | 0 | 0 | 436197/470472/36/37 |
| plms | 770 | 197 | 231 | 0 | 0 | 3122488/2659564/79/66 |
| rear_view | 222 | 6333 | 6543 | 13 | 2 | 909842/882025/282/228 |
| screen | 1528 | 4108 | 3633 | 2 | 0 | 4406029/7858064/3766/7813 |
| screen_view | 111 | 4481 | 4503 | 1 | 0 | 448383/447676/82/58 |
| supervisor | 373 | 867 | 1013 | 2 | 2 | 1407722/1294708/8499/9297 |
| vncserv | 238 | 6586 | 6778 | 22 | 3 | 926281/901711/381/239 |

ai_depth threads per process instance: min 1, max 2 over 1439 instances (main = OpenMP thread 0, OpenMP worker(s), any other); running samples of any ai_depth thread: cores 0-1 61, cores 2-3 302832
All-state (last_cpu) samples outside the group's cores, informative: AI on 0-1 1599, safety on 2-3 32443

C10-1 (4 cores: make test, bench C2 level, C4, C9-1/2/3, C9c-1/2/3 pass again with the same criteria; every run had ncpu=4 pin=on): PASS
C10-2 (D1 frames with "no depth distance" <= 5 %): FAIL (3036/13370 = 22.7 %; 2 cores 2904/13365 = 21.7 %; depth interval p50/p99 350/610 ms)
C10-3 (0 samples of an AI thread on cores 0-1 and of a safety-path thread on cores 2-3): FAIL (running samples: AI on 0-1: 75, safety on 2-3: 51, AI running samples 429411, safety running samples 624164, runs without samples 0)
Claim rule (C10-1 and C10-3): NOT met - do not write the C10 claim
