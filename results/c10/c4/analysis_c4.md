| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| black | A | 90 | 90/90 | 252 | 262 | 264 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| black | B | 90 | 90/90 | 236 | 260 | 264 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| block | A | 90 | 90/90 | 252 | 257 | 260 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| block | B | 90 | 90/90 | 240 | 254 | 254 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| corrupt | A | 90 | 90/90 | 252 | 256 | 269 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| corrupt | B | 90 | 90/90 | 237 | 260 | 262 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| crash_auto | B | 90 | (self-heal: warning shown in 0/90) | nan | nan | nan | 90 | 0 | 0 | 0 | 0 |  |
| dead | A | 90 | 90/90 | 252 | 262 | 264 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| dead | B | 90 | 90/90 | 234 | 261 | 278 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| freeze | A | 90 | 90/90 | 253 | 270 | 271 | 0 | 0 | 0 | 0 | 0 | no camera data 72, stale 18 |
| freeze | B | 90 | 90/90 | 235 | 267 | 271 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| freeze_auto | B | 90 | (self-heal: warning shown in 90/90) | 237 | 261 | 265 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| none (healthy control) | A | 90 | - | - | - | - | - | 0 | 0 | 0 | 0 | - |

Video outage after the fault (last good frame -> first good frame again), self-healing rows only informative:
- crash_auto/B: p50 73 ms, max 158 ms, warning shown in 0/90 episodes
- freeze_auto/B: p50 396 ms, max 612 ms, warning shown in 90/90 episodes

C4 verdict (latched faults, every episode, all four checks): PASS
