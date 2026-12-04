#!/usr/bin/env python3
"""Exit 0 only if the smoke run shows the expected behaviour (used by `make test`)."""
import csv, subprocess, sys, os
D = sys.argv[1]; ok = True
def first_ts(tag):
    Rs = [int(l.split()[1]) for l in open(f'{D}/{tag}.drv.txt') if l.startswith('R ')]
    f = {}
    for r in csv.DictReader(open(f'{D}/{tag}.csv')):
        if r['kind'] == '1' and int(r['flags']) & 1: f[int(r['rid'])] = (int(r['t_send']) - int(r['t_rsent'])) / 1e9
    return [f.get(r, 1e9) for r in Rs]
iso = first_ts('iso_stop'); mono = first_ts('mono_stop')
c1 = len(iso) >= 5 and all(t <= 2.0 for t in iso); c2 = len(mono) >= 5 and all(t > 2.0 for t in mono)
print('isolated + infotainment frozen: all pictures within 2.0 s:', 'PASS' if c1 else 'FAIL')
print('monolithic + infotainment frozen: no picture within 2.0 s (the problem reproduces):', 'PASS' if c2 else 'FAIL')
lat = []
Rs = {}; K = {}
for l in open(f'{D}/dead_B_r1.drv.txt'):
    p = l.split()
    if p[:1] == ['R']: Rs[int(p[1])] = int(p[5].split('=')[1])
    if p[:1] == ['K']: K[int(p[1])] = int(p[4])
w = {}
stale = 0
for r in csv.DictReader(open(f'{D}/dead_B_r1.csv')):
    rid = int(r['rid'])
    if r['kind'] == '2' and rid in Rs and int(r['t_send']) >= K[Rs[rid]]: w.setdefault(rid, int(r['t_send']))
    if r['kind'] == '1' and (int(r['t_send']) - int(r['t_cap'])) / 1e9 > 0.21: stale += 1
c3 = len(Rs) >= 3 and all(r in w and (w[r] - K[Rs[r]]) / 1e9 <= 0.5 for r in Rs) and stale == 0
print('camera dead: warning <= 500 ms and no stale picture:', 'PASS' if c3 else 'FAIL')
sys.exit(0 if (c1 and c2 and c3) else 1)
