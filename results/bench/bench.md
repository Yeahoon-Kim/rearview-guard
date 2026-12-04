Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 4.0 ms, max 8 ms) | **20/20 = 100%** (p50 11.8 ms, max 129 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 4.0 ms, max 9 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 7.9 ms, max 10 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 6.7 ms, max 10 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 20 ms) | **20/20 = 100%** (p50 15.1 ms, max 76 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 40.1 ms, max 197 ms) | **20/20 = 100%** (p50 55.0 ms, max 205 ms) |
| camera driver blocked | **20/20 = 100%** (p50 40.1 ms, max 188 ms) | **20/20 = 100%** (p50 56.0 ms, max 183 ms) |
