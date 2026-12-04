#!/usr/bin/env python3
"""C4 analysis (stale picture / warning). Input: <dir>/<fault>_<A|B>_r<rep>.{csv,drv.txt} written by scripts/run_test.sh.
Per episode:
  warning latency = first warning packet (QNX send time) - reference, reference = R send time (timing A: fault first, then R)
                    or fault injection time K (timing B: R first, fault while streaming). Pass when <= 500 ms.
  stale frames sent  = video frames whose (send time - capture time) > 210 ms          (must be 0)
  bad frames sent    = video frames that fail the HOST-side exact-pixel check (black / damaged / wrong)   (must be 0)
  repeated frames    = the same frame (sequence number + capture time) sent twice in one episode (a frozen picture re-sent)           (must be 0)
Usage: analyze_c4.py <dir>   -> markdown tables on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]; LIM = 0.500; STALE = 0.210
def pct(v, p): v = sorted(v); return v[min(len(v) - 1, int(p * (len(v) - 1)))] if v else float('nan')
groups = collections.defaultdict(lambda: dict(n=0, lat=[], stale=0, bad=0, rep=0, nowarn=0, falsewarn=0, frames=0, reasons=collections.Counter(), outage=[], warn_present=0, healthy_bad=0))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(.+)_([AB])_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    fault, timing, rep = m.group(1), m.group(2), int(m.group(3))
    K, R = {}, {}
    for line in open(dp):
        p = line.split()
        if p[:1] == ['K']: K[int(p[1])] = int(p[4])
        if p[:1] == ['R']: R[int(p[1])] = (int(p[2]), int(p[5].split('=')[1]))
    rows = list(csv.DictReader(open(dp[:-8] + '.csv')))
    byrid = collections.defaultdict(list)
    for r in rows:
        if r['kind'] in ('1', '2'): byrid[int(r['rid'])].append(r)
    G = groups[(fault, timing)]
    for rid, (tR, ep) in R.items():
        k = K.get(ep, 0); ref = tR if timing == 'A' else k
        G['n'] += 1; seqs = set(); warns = []; goods = []
        for r in byrid.get(rid, []):
            ts = int(r['t_send'])
            if r['kind'] == '1':
                G['frames'] += 1
                if (ts - int(r['t_cap'])) / 1e9 > STALE: G['stale'] += 1
                if r['pix_ok'] != '1': G['bad'] += 1
                key = (r['seq'], r['t_cap'])
                if key in seqs: G['rep'] += 1
                seqs.add(key); goods.append((ts, int(r['t_cap'])))
            else:
                warns.append((ts, int(r['reason'])))
        w_after = sorted(w for w in warns if w[0] >= (tR if timing == 'A' else k))
        if fault == 'none':
            G['falsewarn'] += len(warns); continue
        if timing == 'B': G['falsewarn'] += sum(1 for w in warns if w[0] < k)
        if w_after:
            G['lat'].append((w_after[0][0] - ref) / 1e9); G['reasons'][w_after[0][1]] += 1; G['warn_present'] += 1
        else: G['lat'].append(float('inf')); G['nowarn'] += 1
        if timing == 'B' and goods:   # video outage after K: last good frame sent before K+0.05 .. first good frame sent after
            before = [g[0] for g in goods if g[0] <= k + 50_000_000]; after = [g[0] for g in goods if g[0] > k + 50_000_000]
            if after and before: G['outage'].append((min(after) - max(before)) / 1e9)
RN = {1: 'no camera data', 2: 'stale', 3: 'bad content'}
print('| fault | timing | n | warning <= 500 ms | p50 ms | p99 ms | max ms | no warning | stale frames sent | bad frames sent | repeated frame | false warnings | first-warning reasons |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|')
allpass = True
for (fault, timing), G in sorted(groups.items()):
    if fault == 'none':
        ok = G['falsewarn'] == 0 and G['stale'] == 0 and G['bad'] == 0
        print(f"| {fault} (healthy control) | {timing} | {G['n']} | - | - | - | - | - | {G['stale']} | {G['bad']} | {G['rep']} | {G['falsewarn']} | - |"); continue
    fin = [x * 1000 for x in G['lat'] if x != float('inf')]
    okn = sum(1 for x in G['lat'] if x <= LIM)
    rs = ', '.join(f'{RN[k]} {v}' for k, v in sorted(G['reasons'].items()))
    if not fault.endswith('_auto'): allpass &= (okn == G['n'] and G['stale'] == 0 and G['bad'] == 0 and G['rep'] == 0)
    shown = f"{okn}/{G['n']}" if not fault.endswith("_auto") else f"(self-heal: warning shown in {G['warn_present']}/{G['n']})"
    print(f"| {fault} | {timing} | {G['n']} | {shown} | {pct(fin, .5):.0f} | {pct(fin, .99):.0f} | {max(fin) if fin else float('nan'):.0f} | {G['nowarn']} | {G['stale']} | {G['bad']} | {G['rep']} | {G['falsewarn']} | {rs} |")
extra = [(k, g) for k, g in sorted(groups.items()) if g['outage']]
if extra:
    print('\nVideo outage after the fault (last good frame -> first good frame again), self-healing rows only informative:')
    for (fault, timing), G in extra:
        if fault.endswith('_auto'): print(f"- {fault}/{timing}: p50 {pct(G['outage'], .5)*1000:.0f} ms, max {max(G['outage'])*1000:.0f} ms, warning shown in {G['warn_present']}/{G['n']} episodes")
print(f"\nC4 verdict (latched faults, every episode, all four checks): {'PASS' if allpass else 'FAIL'}")
