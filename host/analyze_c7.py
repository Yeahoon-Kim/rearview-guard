#!/usr/bin/env python3
"""C7 analysis (CPU budget cap with SCHED_SPORADIC). Input: <dir>/<A|B|C>_r<rep>.{drv.txt,csv,ping.txt} from scripts/c7.sh.
Per gear-R event: T_img = R sent -> first fresh valid frame sent (QNX CLOCK_MONOTONIC); no frame = infinity (fail).
Frame gap max = largest interval between consecutive video frames sent for that R (QNX clock).
VM unresponsive = host ping (every 0.2 s) reply gaps: largest gap per run, and the sum of (gap - 0.2 s) over gaps > 0.5 s.
Pre-registered (docs/concept.md C7): C7-1 C >= 99 %, C7-2 B < 99 % (discrimination), C7-3 A >= 99 %.
Usage: analyze_c7.py <dir>   -> markdown on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]
INF = float('inf')
def pct(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * (len(v) - 1)))] if v else float('nan')
DESC = {'A': 'A: priority 10 (control)', 'B': 'B: priority 45, uncapped (negative control)', 'C': 'C: priority 45 + SCHED_SPORADIC 30 ms / 100 ms, low 10'}
G = collections.defaultdict(lambda: dict(T=[], gaps=[], stale=0, bad=0, eps=0, hk=0, hogbad=0, rs_cam=0, view_lost=0, sup_lost=0, ping_max=[], ping_sum=0.0, runs=0, hog=set(), Tlate=[]))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'([ABC])_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    v = m.group(1); g = G[v]; g['runs'] += 1
    Rs = {}; EP = {}
    for line in open(dp):
        p = line.split()
        if not p: continue
        if p[0] == 'R': Rs[int(p[1])] = int(p[5].split('=')[1])
        elif p[0] == 'EP': EP[int(p[1])] = dict(kv.split('=', 1) for kv in p[3:])
        elif p[0] == 'HOG': g['hog'].add(' '.join(p[1:]))
    frames = collections.defaultdict(list); first = {}
    cp = dp[:-8] + '.csv'
    if os.path.exists(cp):
        for r in csv.DictReader(open(cp)):
            if r['kind'] != '1': continue
            rid = int(r['rid']); ts = int(r['t_send'])
            frames[rid].append(ts)
            if int(r['flags']) & 1: first[rid] = (ts - int(r['t_rsent'])) / 1e9
            if (ts - int(r['t_cap'])) / 1e9 > 0.210: g['stale'] += 1
            if r['pix_ok'] != '1': g['bad'] += 1
    for rid, ep in Rs.items():
        t = first.get(rid, INF); g['T'].append(t)
        e = EP.get(ep, {})
        if e: g['Tlate'].append((t, int(e['d']) / 1e9))
        f = sorted(frames.get(rid, []))
        g['gaps'].append(max((b - a for a, b in zip(f, f[1:])), default=0) / 1e6)
    for e in EP.values():
        g['eps'] += 1; g['hk'] += int(e['harness_kill']); g['hogbad'] += int(e['hog_status']) != 0
        g['rs_cam'] += int(e['rs_cam']); g['view_lost'] += e['view_same'] != '1' or e['view_alive'] != '1'; g['sup_lost'] += e['sup_alive'] != '1'
    pp = dp[:-8] + '.ping.txt'
    if os.path.exists(pp):
        ts = [float(x) for x in re.findall(r'^\[(\d+\.\d+)\] \d+ bytes from', open(pp).read(), re.M)]
        gaps = [b - a for a, b in zip(ts, ts[1:])]
        g['ping_max'].append(max(gaps, default=float('nan'))); g['ping_sum'] += sum(x - 0.2 for x in gaps if x > 0.5)
print('| variant | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | frame gap max: p50 / max ms | stale frames | bad frames | cam_drv restarts | rear_view lost | supervisor lost | hog exit != 0 / killed by harness | VM ping gap: max s (per run) | VM unresponsive total s (gaps > 0.5 s) |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
rate = {}
for v in 'ABC':
    if v not in G: continue
    g = G[v]; T = g['T']; n = len(T); ok = sum(t <= 2.0 for t in T); fin = [t * 1000 for t in T if t != INF]; rate[v] = ok / n if n else float('nan')
    pm = ', '.join(f'{x:.1f}' for x in g['ping_max'])
    print(f"| {DESC[v]} | {n} | **{ok}/{n} = {100*ok/n:.1f}%** | {pct(fin,.5):.1f} | {pct(fin,.99):.1f} | {max(fin) if fin else float('nan'):.1f} | {n-len(fin)} | {pct(g['gaps'],.5):.0f} / {max(g['gaps'], default=0):.0f} | {g['stale']} | {g['bad']} | {g['rs_cam']} | {g['view_lost']} | {g['sup_lost']} | {g['hogbad']} / {g['hk']} | {pm} | {g['ping_sum']:.1f} |")
print()
for v in 'ABC':
    if v in G: print(f"- hog {v}: " + '; '.join(sorted(G[v]['hog'])))
if 'B' in G:
    fails = sorted(d for t, d in G['B']['Tlate'] if t > 2.0)
    if fails: print(f"- B failures by R delay after load start d: {len(fails)} events, d from {fails[0]:.2f} to {fails[-1]:.2f} s (the load stops itself at 3.0 s, so R with d >= about 1.0 s can still get a picture within 2.0 s)")
ev = os.path.join(D, 'vm_events.txt')
print(f"- host watchdog events (vm_events.txt): {open(ev).read().strip() if os.path.exists(ev) else 'file missing'}")
c1 = rate.get('C', 0) >= 0.99; c2 = rate.get('B', 1) < 0.99; c3 = rate.get('A', 0) >= 0.99
print(f"\nC7-1 (C >= 99%): {'PASS' if c1 else 'FAIL'} | C7-2 (B < 99%, test can discriminate): {'PASS' if c2 else 'FAIL'} | C7-3 (A >= 99%): {'PASS' if c3 else 'FAIL'}")
print(f"Claim rule (C7-1 and C7-2): {'met' if c1 and c2 else 'NOT met - no claim that the budget cap protects the rear view'}")
