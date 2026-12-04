#!/usr/bin/env python3
"""Result table for the Linux side. Usage: analyze6.py [results_dir] > summary.md
Percentiles use nearest-rank (ceil(p*n)-th). p50/p99/max cover finite T_img only (infinite ones counted separately)."""
import csv, glob, math, os, sys, collections
d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results_v6linux')
rows = []
for f in sorted(glob.glob(os.path.join(d, '*.ep.csv'))):
    base = os.path.basename(f)[:-7]
    with open(f, newline='') as fh:
        for r in csv.DictReader(fh):
            r['_file'] = base; rows.append(r)
def pct(v, p):
    if not v: return None
    v = sorted(v); return v[max(0, math.ceil(p * len(v)) - 1)]
def fnum(x):
    try: return float(x)
    except Exception: return None
def fmt(x, unit='ms'):
    if x is None: return '-'
    if x >= 1000: return f'{x/1000:.2f} s'
    return f'{x:.1f} ms' if x >= 10 else f'{x:.2f} ms'
order_cfg = ['Luser', 'Lk_def', 'Lk_hard', 'Lk_hard2']; order_f = ['crash', 'spin', 'block', 'irqoff']
names = {'Luser': 'L-user', 'Lk_def': 'L-kernel default', 'Lk_hard': 'L-kernel hardened', 'Lk_hard2': 'L-kernel hardened + supervisor reboot (extra)'}
g = collections.defaultdict(list)
for r in rows:
    key = (r['cfg'] + ('_bd' + r['_file'].split('_bd')[1].split('_')[0] if '_bd' in r['_file'] else ''), r['fault']); g[key].append(r)
def cfgkey(k): 
    c = k[0].split('_bd')[0]; return (order_cfg.index(c) if c in order_cfg else 9, k[0], order_f.index(k[1]) if k[1] in order_f else 9)
print('# Linux side summary (output of analyze6.py)\n')
print('T_img = just before R is sent -> just before the first fresh frame's sendto (guest CLOCK_MONOTONIC). If a reboot removed the guest's R, host receive time is used (planned R time = K receive time + d) and the count is in the `host-based` column. inf = no fresh first frame within the observation window.\n')
print('| config | fault | n(R) | <=2.0 s | per-repetition <=2.0 s | p50 | p99 | max(finite) | inf | host-based | reboot | stall on reboot (hb gap) p50 | hb gap max | hb gap>0.3 s | never answered | view end state S/R·D·other | stale frames sent |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
detail = []
for k in sorted(g, key=cfgkey):
    rs = g[k]; n = len(rs); ok = sum(int(r['le2'] or 0) for r in rs)
    t = [fnum(r['t_img_ms']) for r in rs if r['t_img_ms'] not in ('inf', '', None)]
    ninf = sum(1 for r in rs if r['t_img_ms'] in ('inf',))
    byrep = collections.defaultdict(lambda: [0, 0])
    for r in rs: byrep[r['rep']][1] += 1; byrep[r['rep']][0] += int(r['le2'] or 0)
    reps = ' / '.join(f'{v[0]}/{v[1]}' for _, v in sorted(byrep.items()))
    nh = sum(1 for r in rs if r['t_img_src'] == 'host')
    reb = [r for r in rs if r['rebooted'] == '1']
    gaps = [fnum(r['hb_max_gap_ms']) for r in rs if fnum(r['hb_max_gap_ms']) is not None]
    gapr = [fnum(r['hb_max_gap_ms']) for r in reb if fnum(r['hb_max_gap_ms']) is not None]
    big = sum(1 for x in gaps if x > 300); cens = sum(1 for r in rs if r['hb_censored'] == '1')
    vs = collections.Counter(); 
    for r in rs:
        v = r['view_end']; vs['SR' if v in ('S', 'R') else 'D' if v == 'D' else 'other'] += 1
    stale = sum(int(r['stale_sent'] or 0) for r in rs)
    cname = k[0].split('_bd')[0]; label = names.get(cname, cname) + (f' (boot +{k[0].split("_bd")[1]} s)' if '_bd' in k[0] else '')
    print(f"| {label} | {k[1]} | {n} | **{ok/n*100:.1f}%** ({ok}/{n}) | {reps} | {fmt(pct(t,.5))} | {fmt(pct(t,.99))} | {fmt(max(t) if t else None)} | {ninf} | {nh} | {len(reb)} | {fmt(pct(gapr,.5)) if gapr else '-'} | {fmt(max(gaps) if gaps else None)} | {big} | {cens} | {vs['SR']}·{vs['D']}·{vs['other']} | {stale} |")
    detail.append((k, rs))
print('\n- `reboot` = episode in which the guest booted again (heartbeat guest clock went backwards or two BOOT events). `view end state` is the value in the END event the guest sends at R+3.0 s; if a reboot or stall prevented END it counts as `other` (after a reboot, whether the new boot's view sent a frame shows in the `inf` column).')
print('- hb gap = largest gap between replies to the UDP heartbeat the host sends every 50 ms (after K-0.1 s). Normal is about 50-60 ms.')
print('\n## Cause markers (console), number of episodes\n')
print('| config | fault | oops | panic | softlockup | hung_task | recovery succeeded (module reload) | recovery failed | supervisor stall detected |')
print('|---|---|---|---|---|---|---|---|---|')
for k, rs in detail:
    s = lambda c: sum(int(r[c] or 0) for r in rs if r[c] not in ('', None))
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | {s('oops')} | {s('panic')} | {s('softlockup')} | {s('hung')} | {sum(1 for r in rs if (r['reload_ok'] or '0') not in ('0',''))} | {sum(1 for r in rs if (r['reload_fail'] or '0') not in ('0',''))} | {sum(1 for r in rs if (r['first_detect_ms'] or '-1') not in ('-1',''))} |")
print('\n## Timing of reboot episodes\n')
print('| config | fault | reboots | first boot (QEMU start -> first heartbeat) p50 | stall until first heartbeat after reboot p50 / max | reboot -> first frame p50 |')
print('|---|---|---|---|---|---|')
for k, rs in detail:
    reb = [r for r in rs if r['rebooted'] == '1']
    if not reb: continue
    fb = [fnum(r['boot_ms_first']) for r in rs if fnum(r['boot_ms_first']) is not None]
    ou = [fnum(r['reboot_outage_ms']) for r in reb if fnum(r['reboot_outage_ms']) is not None]
    rf = [fnum(r['reboot_to_frame_ms']) for r in reb if fnum(r['reboot_to_frame_ms']) is not None]
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | {len(reb)} | {fmt(pct(fb,.5))} | {fmt(pct(ou,.5))} / {fmt(max(ou) if ou else None)} | {fmt(pct(rf,.5))} |")
print('\n## <=2.0 s by d (R delay) range (all configurations use the same d sequence)\n')
print('| config | fault | d 0.2-1.0 s | d 1.0-2.0 s | d 2.0-3.0 s |')
print('|---|---|---|---|---|')
for k, rs in detail:
    cells = []
    for lo, hi in ((200, 1000), (1000, 2000), (2000, 3001)):
        sub = [r for r in rs if lo <= int(r['d_ms']) < hi]; cells.append(f"{sum(int(r['le2'] or 0) for r in sub)}/{len(sub)}")
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | " + ' | '.join(cells) + ' |')
