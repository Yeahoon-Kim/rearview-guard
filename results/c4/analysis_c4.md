| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| black | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| black | B | 90 | 90/90 | 232 | 263 | 263 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| block | A | 90 | 90/90 | 252 | 253 | 253 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| block | B | 90 | 90/90 | 240 | 251 | 252 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| corrupt | A | 90 | 90/90 | 252 | 253 | 254 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| corrupt | B | 90 | 90/90 | 235 | 264 | 265 | 0 | 0 | 0 | 0 | 0 | bad content 90 |
| crash_auto | B | 90 | (self-heal: warning shown in 0/90) | nan | nan | nan | 90 | 0 | 0 | 0 | 0 |  |
| dead | A | 90 | 90/90 | 252 | 254 | 256 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| dead | B | 90 | 90/90 | 241 | 251 | 251 | 0 | 0 | 0 | 0 | 0 | no camera data 90 |
| freeze | A | 90 | 90/90 | 252 | 260 | 260 | 0 | 0 | 0 | 0 | 0 | no camera data 73, stale 17 |
| freeze | B | 90 | 90/90 | 239 | 252 | 259 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| freeze_auto | B | 90 | (self-heal: warning shown in 90/90) | 234 | 263 | 265 | 0 | 0 | 0 | 0 | 0 | stale 90 |
| none (healthy control) | A | 90 | - | - | - | - | - | 0 | 0 | 0 | 0 | - |

Video outage after the fault (last good frame -> first good frame again), self-healing rows only informative:
- crash_auto/B: p50 36 ms, max 72 ms, warning shown in 0/90 episodes
- freeze_auto/B: p50 384 ms, max 404 ms, warning shown in 90/90 episodes

C4 verdict (latched faults, every episode, all four checks): PASS
