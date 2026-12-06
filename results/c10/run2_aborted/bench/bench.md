Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 8.0 ms, max 10 ms) | **20/20 = 100%** (p50 14.1 ms, max 134 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 5.0 ms, max 44 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 7.9 ms, max 13 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 5.0 ms, max 8 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 21 ms) | **20/20 = 100%** (p50 17.1 ms, max 59 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 20.9 ms, max 236 ms) | **20/20 = 100%** (p50 68.2 ms, max 228 ms) |
| camera driver blocked | **20/20 = 100%** (p50 28.0 ms, max 230 ms) | **20/20 = 100%** (p50 43.1 ms, max 154 ms) |
