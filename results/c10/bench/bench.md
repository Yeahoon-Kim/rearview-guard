Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)

| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |
|---|---|---|
| no fault | **20/20 = 100%** (p50 4.0 ms, max 8 ms) | **20/20 = 100%** (p50 6.3 ms, max 137 ms) |
| infotainment frozen (SIGSTOP) | **20/20 = 100%** (p50 4.2 ms, max 18 ms) | **0/20 = 0%** (no image at all) |
| infotainment endless loop / CPU hog | **20/20 = 100%** (p50 6.5 ms, max 17 ms) | **0/20 = 0%** (no image at all) |
| infotainment crash, 5 s restart | **24/24 = 100%** (p50 4.1 ms, max 12 ms) | **0/24 = 0%** (no image at all) |
| camera driver crash | **20/20 = 100%** (p50 16.0 ms, max 132 ms) | **20/20 = 100%** (p50 12.1 ms, max 139 ms) |
| camera driver endless loop | **20/20 = 100%** (p50 67.8 ms, max 208 ms) | **20/20 = 100%** (p50 27.2 ms, max 233 ms) |
| camera driver blocked | **20/20 = 100%** (p50 36.0 ms, max 168 ms) | **20/20 = 100%** (p50 59.1 ms, max 215 ms) |
