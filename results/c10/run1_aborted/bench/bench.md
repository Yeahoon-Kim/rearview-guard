Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 7.9 ms, max 9 ms) | **20/20 = 100%** (p50 10.1 ms, max 99 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 7.9 ms, max 8 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 4.7 ms, max 9 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 4.0 ms, max 9 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 21 ms) | **20/20 = 100%** (p50 13.1 ms, max 61 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 37.0 ms, max 162 ms) | **20/20 = 100%** (p50 47.3 ms, max 264 ms) |
| camera driver blocked | **16/20 = 80%** (p50 35.0 ms, max 245 ms) | **19/20 = 95%** (p50 48.1 ms, max 206 ms) |
