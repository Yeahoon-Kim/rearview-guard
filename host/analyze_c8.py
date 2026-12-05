#!/usr/bin/env python3
"""C8 analysis (cam_drv restart by QNX PLMS vs. our supervisor). Input: <dir>/<plms|builtin>_<crash|spin|block>_r<rep>.{drv.txt,csv,ping.txt}.
T_img = R sent -> first fresh valid frame sent (QNX clock), no frame = infinity. Recovery = cam_ready - K (new cam_drv registered /dev/rg_cam0).
Detection = death - K (crash) or detect - K (spin/block, supervisor stall decision).
Pre-registered (docs/concept.md C8): C8-1 = with PLMS, every fault T_img <= 2.0 s in >= 99 %. Recovery p50/max reported, no criterion.
Usage: analyze_c8.py <dir>   -> markdown on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]; INF = float('inf')
def pct(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * (len(v) - 1)))] if v else float('nan')
G = collections.defaultdict(lambda: dict(T=[], rec=[], norec=0, det=[], stale=0, bad=0, eps=0, unhealthy=0, view_lost=0, sup_lost=0, ping_max=[], runs=0))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(plms|builtin)_(crash|spin|block|none)_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    sup, f = m.group(1), m.group(2); g = G[(sup, f)]; g['runs'] += 1
    Rs = []; EP = []
    for line in open(dp):
        p = line.split()
        if p[:1] == ['R']: Rs.append(int(p[1]))
        elif p[:1] == ['EP']: EP.append(dict(kv.split('=', 1) for kv in p[3:]))
    first = {}
    cp = dp[:-8] + '.csv'
    if os.path.exists(cp):
        for r in csv.DictReader(open(cp)):
            if r['kind'] != '1': continue
            ts = int(r['t_send'])
            if int(r['flags']) & 1: first[int(r['rid'])] = (ts - int(r['t_rsent'])) / 1e9
            if (ts - int(r['t_cap'])) / 1e9 > 0.210: g['stale'] += 1
            if r['pix_ok'] != '1': g['bad'] += 1
    g['T'] += [first.get(r, INF) for r in Rs]
    for e in EP:
        g['eps'] += 1; K = int(e['K'])
        g['unhealthy'] += e['healthy'] != '1'
        cr = int(e['cam_ready'])
        if cr > 0: g['rec'].append((cr - K) / 1e6)
        else: g['norec'] += 1
        dt = int(e['death']) if f == 'crash' else int(e['detect'])
        if dt > 0: g['det'].append((dt - K) / 1e6)
        g['view_lost'] += e['view_same'] != '1' or e['view_alive'] != '1'; g['sup_lost'] += e['sup_alive'] != '1'
    pp = dp[:-8] + '.ping.txt'
    if os.path.exists(pp):
        ts = [float(x) for x in re.findall(r'^\[(\d+\.\d+)\] \d+ bytes from', open(pp).read(), re.M)]
        g['ping_max'].append(max((b - a for a, b in zip(ts, ts[1:])), default=float('nan')))
print('| restart by | fault | R events | T_img <= 2.0 s | p50 ms | max ms | no image | recovery (fault -> cam ready) p50 / max ms | not recovered | detection p50 / max ms | stale frames | bad frames | rear_view lost | supervisor lost | not healthy at start | VM ping gap max s |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
ok_plms = {}
for sup in ('plms', 'builtin'):
    for f in ('crash', 'spin', 'block'):
        if (sup, f) not in G: continue
        g = G[(sup, f)]; T = g['T']; n = len(T); ok = sum(t <= 2.0 for t in T); fin = [t * 1000 for t in T if t != INF]
        if sup == 'plms': ok_plms[f] = n > 0 and ok / n >= 0.99
        name = 'PLMS (QNX service)' if sup == 'plms' else 'our supervisor (RG_SUP=builtin)'
        print(f"| {name} | {f} | {n} | **{ok}/{n} = {100*ok/n:.1f}%** | {pct(fin,.5):.1f} | {max(fin) if fin else float('nan'):.1f} | {n-len(fin)} | {pct(g['rec'],.5):.0f} / {max(g['rec'], default=float('nan')):.0f} | {g['norec']} | {pct(g['det'],.5):.0f} / {max(g['det'], default=float('nan')):.0f} | {g['stale']} | {g['bad']} | {g['view_lost']} | {g['sup_lost']} | {g['unhealthy']} | {max(g['ping_max'], default=float('nan')):.1f} |")
pt = os.path.join(D, 'plms_put.txt')
if os.path.exists(pt): print(f"\nPLMS deployment / dry run: {' '.join(open(pt).read().split())[:300]}")
c81 = len(ok_plms) == 3 and all(ok_plms.values())
print(f"\nC8-1 (PLMS configuration, crash/spin/block all >= 99%): {'PASS' if c81 else 'FAIL'}")
print(f"Claim rule: {'met - restart can be stated as done by the QNX PLMS service' if c81 else 'NOT met - keep our supervisor as the restart mechanism'}")
