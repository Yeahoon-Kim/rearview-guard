#!/usr/bin/env python3
"""C9b analysis (control test: the AI inside rear_view, RG_AI=inline). Input: <dir>/I-<N1|crash|spin|block>_r<rep>.{drv.txt,csv,ping.txt},
and the C9 directory (results/c9) for the N1 comparison.
Pre-registered (docs/concept.md C9b, never loosened):
  C9b-1: in the inline configuration, at least one of A-block, A-spin, A-crash has T_img <= 2.0 s in < 99 % of the R events.
  Normal inline T_img (p50 / p99 / max) is reported next to C9 N1 (no criterion).
T_img: exactly as in analyze_c9.py: phase-2 R events (fault, then R at 0.2-3.0 s); T_img = t_send of the first frame of that R (flag
F_FIRST; if rear_view was restarted during the R the earliest one) - t_rsent (QNX clock); no frame = infinity.
Recorder coverage (reported, does not change the verdict): an R event is "not covered" if the host recorder has no packet of ANY kind
(also none of dist_tx's 10 Hz CAN-format copies, which do not depend on rear_view) between R and R + 2.0 s; such an R counts as
"no picture" (infinity) as pre-registered, and the share among covered R events is printed next to it.
Usage: analyze_c9b.py <c9b dir> [<c9 dir>]   -> markdown on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]; D9 = sys.argv[2] if len(sys.argv) > 2 else None; INF = float('inf')
CONDS = ['I-N1', 'I-crash', 'I-spin', 'I-block']; FAULTS = {'I-crash': 'A-crash', 'I-spin': 'A-spin', 'I-block': 'A-block'}
def pct(v, p):
    v = sorted(v); return v[min(len(v) - 1, int(round(p * (len(v) - 1))))] if v else float('nan')

def load(dp):
    """-> dict with T2 / T1 lists, warnings per rid, EP dicts"""
    R = {}; EP = []
    for line in open(dp):
        p = line.split()
        if p[:1] == ['R']: R[int(p[1])] = (p[4], int(p[5].split('=')[1]), int(p[2]))
        elif p[:1] == ['EP']: EP.append(dict(kv.split('=', 1) for kv in p[3:] if '=' in kv))
    first = {}; warn = collections.defaultdict(list); tall = []
    cp = dp[:-8] + '.csv'
    for r in (csv.DictReader(open(cp)) if os.path.exists(cp) else []):
        tall.append(int(r['t_send']))
        if r['kind'] == '1' and int(r['flags']) & 1:
            rid = int(r['rid']); t = (int(r['t_send']) - int(r['t_rsent'])) / 1e9
            first[rid] = min(first.get(rid, INF), t)
        elif r['kind'] == '2':
            warn[int(r['rid'])].append((int(r['t_send']) - int(r['t_rsent'])) / 1e9)
    out = dict(T2=[], T1=[], W2=[], C2=[], EP=EP)
    for rid, (ph, ep, tr) in R.items():
        t = first.get(rid, INF)
        (out['T2'] if ph == 'P2' else out['T1']).append(t)
        if ph == 'P2': out['W2'].append(min(warn.get(rid, [INF]))); out['C2'].append(any(tr <= x <= tr + 2e9 for x in tall))
    pp = dp[:-8] + '.ping.txt'
    out['ping'] = float('nan')
    if os.path.exists(pp):
        ts = [float(x) for x in re.findall(r'^\[(\d+\.\d+)\] \d+ bytes from', open(pp).read(), re.M)]
        out['ping'] = max((b - a for a, b in zip(ts, ts[1:])), default=float('nan'))
    return out

G = collections.defaultdict(lambda: dict(T2=[], T1=[], W2=[], C2=[], EP=[], ping=[], runs=0))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(I-N1|I-crash|I-spin|I-block)_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    g = G[m.group(1)]; o = load(dp); g['runs'] += 1
    for k in ('T2', 'T1', 'W2', 'C2', 'EP'): g[k] += o[k]
    g['ping'].append(o['ping'])

def stats(T):
    n = len(T); ok = sum(t <= 2.0 for t in T); fin = [t * 1000 for t in T if t != INF]
    return n, ok, fin
def f1(x): return f"{x:.1f}" if x == x else '-'
print('## C9b: AI inside rear_view (RG_AI=inline) - T_img (phase 2: fault, then R at 0.2-3.0 s; QNX clock)\n')
print('| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no picture while R was held (2.5 s) | of the R events without a picture in 2.0 s: camera-fault warning sent in 2.0 s | phase-1 R (informative) <= 2.0 s | rear_view restarts (harness resets included) | fault hook taken p50 / max ms | spin priority obtained | VM ping gap max s | R events not covered by the recorder | T_img <= 2.0 s among covered R events (informative) |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
okc = {}
for c in CONDS:
    if c not in G: continue
    g = G[c]; n, ok, fin = stats(g['T2']); n1, ok1, _ = stats(g['T1'])
    okc[c] = (ok, n)
    miss = [w for t, w in zip(g['T2'], g['W2']) if t > 2.0]; warned = sum(w <= 2.0 for w in miss)
    ack = [(int(e['ack' + s]) - int(e['K' + s])) / 1e6 for e in g['EP'] for s in ('1', '2') if int(e.get('ack' + s, -1)) > 0]
    spin = sorted({int(e[k]) for e in g['EP'] for k in ('spin_prio1', 'spin_prio2') if int(e.get(k, 0))})
    rsv = sum(int(e.get('rs_view', 0)) for e in g['EP'])
    cov = [t for t, c_ in zip(g['T2'], g['C2']) if c_]; nc, okc_, _ = stats(cov)
    print(f"| {c} | {g['runs']} | {n} | **{ok}/{n} = {100 * ok / max(n, 1):.1f}%** | {f1(pct(fin, .5))} | {f1(pct(fin, .99))} | {f1(max(fin) if fin else float('nan'))} | {n - len(fin)} | {warned}/{len(miss)} | {ok1}/{n1} | {rsv} | {f1(pct(ack, .5))} / {f1(max(ack, default=float('nan')))} | {spin or '-'} | {f1(max(g['ping'], default=float('nan')))} | {n - nc} | {okc_}/{nc} |")

if D9:
    T9 = []
    for dp in sorted(glob.glob(os.path.join(D9, 'N1_r*.drv.txt'))): T9 += load(dp)['T2']
    print('\n## Normal (no fault) T_img: inline vs. C9 N1 (separate process; no criterion)\n')
    print('| configuration | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms |')
    print('|---|---|---|---|---|---|')
    for name, T in (('C9 N1: AI in a separate process (results/c9, 3 reps)', T9), ('C9b I-N1: AI inside rear_view', G['I-N1']['T2'] if 'I-N1' in G else [])):
        n, ok, fin = stats(T)
        if n: print(f"| {name} | {n} | {ok}/{n} = {100 * ok / n:.1f}% | {f1(pct(fin, .5))} | {f1(pct(fin, .99))} | {f1(max(fin) if fin else float('nan'))} |")

fails = [c for c in FAULTS if c in okc and okc[c][1] and okc[c][0] / okc[c][1] < 0.99]
complete = all(c in okc and okc[c][1] for c in FAULTS)
holds = bool(fails)
print('\nC9b-1 (변별력): I 구성에서 A-block·A-spin·A-crash 중 하나 이상이 T_img ≤2.0 s <99%.')
print(f"  -> {'HOLDS' if holds else ('DOES NOT HOLD' if complete else 'CANNOT JUDGE (missing conditions)')}: "
      + ', '.join(f"{FAULTS[c]} {okc[c][0]}/{okc[c][1]} = {100 * okc[c][0] / okc[c][1]:.1f}%" for c in FAULTS if c in okc))
if holds:
    print('Claim rule: met - may write: "같은 고장에서 AI를 후방 영상 프로그램 안에 넣으면 후방 영상이 끊기고, 별도 프로세스로 떼면 유지된다(이 시험 범위)". '
          'Not: anything about a separate thread inside the same process (not tested).')
else:
    print('Claim rule: NOT met - write: "이 시험에서는 분리의 필요성을 보이지 못했다".')
