#!/usr/bin/env python3
"""Bench analysis: T_img = (gear lever sends R) -> (first fresh valid frame is sent to the display path), QNX CLOCK_MONOTONIC.
No frame at all = infinity (fail). Input: <dir>/<mode>_<cond>.{csv,drv.txt}. Output: markdown table (share of R's with T_img <= 2.0 s)."""
import csv, glob, os, re, sys, collections
D = sys.argv[1]
def pct(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * (len(v) - 1)))] if v else float('nan')
res = {}
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(iso|mono)_(.+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    mode, cond = m.groups()
    Rs = [int(l.split()[1]) for l in open(dp) if l.startswith('R ')]
    first = {}; stale = bad = 0
    for r in csv.DictReader(open(dp[:-8] + '.csv')):
        if r['kind'] != '1': continue
        if int(r['flags']) & 1: first[int(r['rid'])] = (int(r['t_send']) - int(r['t_rsent'])) / 1e9
        if (int(r['t_send']) - int(r['t_cap'])) / 1e9 > 0.210: stale += 1
        if r['pix_ok'] != '1': bad += 1
    T = [first.get(r, float('inf')) for r in Rs]; fin = [t * 1000 for t in T if t != float('inf')]
    res[(mode, cond)] = (len(T), sum(t <= 2.0 for t in T), fin, stale, bad)
conds = [c for c in ['normal', 'stop', 'hang', 'crash', 'camcrash', 'camspin', 'camblock'] if any(k[1] == c for k in res)]
desc = {'normal': 'no fault', 'stop': 'infotainment frozen (SIGSTOP)', 'hang': 'infotainment endless loop / CPU hog', 'crash': 'infotainment crash, 5 s restart',
        'camcrash': 'camera driver crash', 'camspin': 'camera driver endless loop', 'camblock': 'camera driver blocked'}
print('Share of gear-R events with a fresh valid image within 2.0 s (n = number of R events; p50/max over events that got an image)\n')
print('| fault | isolated (QNX, separate processes) | monolithic baseline (rear view inside infotainment) |')
print('|---|---|---|')
def cell(k):
    if k not in res: return 'n/a'
    n, ok, fin, st, bd = res[k]
    return f"**{ok}/{n} = {100*ok/n:.0f}%** (p50 {pct(fin,.5):.1f} ms, max {max(fin):.0f} ms)" + (f", stale {st}, bad {bd}" if st or bd else '') if fin else f"**{ok}/{n} = {100*ok/n:.0f}%** (no image at all)"
for c in conds: print(f"| {desc[c]} | {cell(('iso', c))} | {cell(('mono', c))} |")
