#!/usr/bin/env python3
"""C9c analysis (depth distance added next to the AI detection). Input: <dir>/<D0|D1|D-crash|D-spin|D-block|D-mem>_r<rep>.{drv.txt,csv,ping.txt}.
Pre-registered (docs/concept.md C9c, never loosened):
  C9c-1: D1, T_img <= 2.0 s in >= 99 % (p50/p99/max next to D0, no criterion for those).
  C9c-2: D-crash, D-spin, D-block, D-mem each T_img <= 2.0 s in >= 99 %.
  C9c-3: in every depth fault, 0 cases where a depth distance whose source frame is older than 800 ms is shown or sent as fresh; "no depth
         distance" instead (a fresh detection result may still be shown).
T_img = R sent -> first fresh valid frame sent (QNX clock; no frame = infinity), from the phase-2 R events (fault, then R at 0.2-3.0 s).
Old-depth check, on the host record (independent of what the QNX side decided):
  frame: depth record state 2/3 (clear / obstacle) whose source frame was captured > 800 ms before the frame was sent, or without capture time.
  message (CAN-format copy, kind 5): depth capture time used (t_rsent) > 800 ms before send; or "clear" sent while depth is configured but no
  depth result was used (that would claim "clear" without a fresh depth result); or a distance with no source capture time at all.
  Also reported, not judged: depth results that do not match a frame recorded on the host (packets can be lost), detection results > 500 ms.
Fault -> no depth distance: phase 1 (fault 1.2 s after R, while depth results are shown): first frame after the fault whose depth record is
  state 1. If ai_depth came back in time (D-crash: restarted) so that no depth result ever became older than 800 ms, the episode counts as
  "recovered in time"; the persistent faults (spin / block / mem) must show "no depth distance" in every phase-1 episode.
Depth rate / age (D1): distinct depth results seen per second of recorded R time, interval between new results, and age of the source frame
when a depth distance / clear was shown (send time - capture time).
Usage: analyze_c9c.py <dir>   -> markdown on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]; INF = float('inf'); DSTALE = 0.8; ASTALE = 0.5
CONDS = ['D0', 'D1', 'D-crash', 'D-spin', 'D-block', 'D-mem']; FAULTS = CONDS[2:]
def pct(v, p):
    v = sorted(v); return v[min(len(v) - 1, int(round(p * (len(v) - 1))))] if v else float('nan')
def iv(r, k):
    x = r.get(k); return int(x) if x not in (None, '') else 0
G = collections.defaultdict(lambda: dict(T2=[], T1=[], stale_f=0, stale_m=0, clear_nodep=0, nosrc=0, det_stale=0, fr_dist=0, fr_clear=0, fr_nod=0, fr_off=0,
                                         msgs=0, msg_dep=0, msg_det=0, msg_nod=0, unmatched=0, t_nod=[], recovered=0, p1=0, nod_d1=0, age=[], rate_n=0, rate_s=0.0,
                                         gaps=[], view_lost=0, sup_lost=0, ping=[], runs=0, mem=[], spin=[], spin_thr=collections.Counter(), ack=[], rs_depth=0,
                                         rs_ai=0, ready=[], nres=0, run_s=0.0, max_age_after_k=[]))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(D0|D1|D-crash|D-spin|D-block|D-mem)_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    c = m.group(1); g = G[c]; g['runs'] += 1; fault = c in FAULTS; depth_on = c != 'D0'
    R = {}; K = {}; EP = []
    for line in open(dp):
        p = line.split()
        if p[:1] == ['R']: R[int(p[1])] = (p[4], int(p[5].split('=')[1]), int(p[2]))
        elif p[:1] == ['K']: K[(int(p[1]), p[3])] = int(p[4])
        elif p[:1] == ['EP']: EP.append(dict(kv.split('=', 1) for kv in p[3:] if '=' in kv))
        elif p[:1] == ['DEPTHREADY']: g['ready'].append(line.strip())
        elif p[:1] == ['DEPTHEND']:
            e = dict(kv.split('=', 1) for kv in p[1:] if '=' in kv); g['nres'] += int(e.get('depth_results', 0)); g['run_s'] += float(e.get('run_s', 0))
    rows = list(csv.DictReader(open(dp[:-8] + '.csv'))) if os.path.exists(dp[:-8] + '.csv') else []
    first = {}; sent = set(); byrid = collections.defaultdict(list); msgs = []
    for r in rows:
        if r['kind'] == '1':
            rid, ts = int(r['rid']), int(r['t_send'])
            if int(r['flags']) & 1: first[rid] = (ts - int(r['t_rsent'])) / 1e9
            sent.add((int(r['seq']), int(r['t_cap'])))
            byrid[rid].append((ts, iv(r, 'd_state'), iv(r, 'd_t_cap'), iv(r, 'd_seq'), iv(r, 'd_t_done'), iv(r, 'ai_state'), iv(r, 'ai_t_cap')))
        elif r['kind'] == '5':
            msgs.append((int(r['t_send']), int(r['reason']), int(r['t_rsent']), int(r['t_rrecv']), int(r['flags'])))
    for rid, (ph, ep, _t) in R.items():
        (g['T2'] if ph == 'P2' else g['T1']).append(first.get(rid, INF))
    for rid, fr in byrid.items():
        done = []
        for ts, st, tc, dseq, tdone, ast, atc in fr:
            if st in (2, 3):
                g['fr_dist' if st == 3 else 'fr_clear'] += 1
                if not tc or (ts - tc) / 1e9 > DSTALE: g['stale_f'] += 1
                elif (dseq, tc) not in sent: g['unmatched'] += 1
                if tc and c == 'D1': g['age'].append((ts - tc) / 1e6)
            elif st == 1: g['fr_nod'] += 1
            else: g['fr_off'] += 1
            if ast in (2, 3) and (not atc or (ts - atc) / 1e9 > ASTALE): g['det_stale'] += 1
            if tdone and (not done or done[-1] != tdone): done.append(tdone)
        if c == 'D1' and len(fr) > 1:
            g['rate_s'] += (fr[-1][0] - fr[0][0]) / 1e9
            u = sorted(x for x in set(done) if x >= fr[0][0]); g['rate_n'] += len(u); g['gaps'] += [(b - a) / 1e6 for a, b in zip(u, u[1:])]
    for ts, st, trs, trr, via in msgs:
        g['msgs'] += 1
        if st == 1: g['msg_nod'] += 1
        if st in (2, 3):
            g['msg_dep'] += trs > 0; g['msg_det'] += trr > 0
            if trs and (ts - trs) / 1e9 > DSTALE: g['stale_m'] += 1
            if st == 2 and depth_on and not trs: g['clear_nodep'] += 1
            if not trs and not trr: g['nosrc'] += 1
    for rid, (ph, ep, _t) in R.items():
        if ph != 'P1' or (ep, 'P1') not in K: continue
        k1 = K[(ep, 'P1')]; g['p1'] += 1
        fr = [x for x in byrid.get(rid, []) if x[0] >= k1]
        nod = [x[0] for x in fr if x[1] == 1]
        ages = [(x[0] - x[2]) / 1e6 for x in fr if x[1] in (2, 3) and x[2]]
        if ages: g['max_age_after_k'].append(max(ages))
        if fault:
            if nod: g['t_nod'].append((nod[0] - k1) / 1e6)
            else: g['recovered'] += 1
        elif nod: g['nod_d1'] += len(nod)
    for e in EP:
        g['view_lost'] += e.get('view_same') != '1' or e.get('view_alive') != '1'; g['sup_lost'] += e.get('sup_alive') != '1'
        for kk in ('mem_mb1', 'mem_mb2'):
            if int(e.get(kk, 0)): g['mem'].append(int(e[kk]))
        for kk in ('spin_prio1', 'spin_prio2'):
            if int(e.get(kk, 0)): g['spin'].append(int(e[kk]))
        if c == 'D-spin':
            for kk in ('spin_thr1', 'spin_thr2'):
                for t in e.get(kk, '-').split(','):
                    if t != '-' and t.count(':') == 2: g['spin_thr'][':'.join(t.split(':')[1:])] += 1   # policy:prio per thread ('0:0' = read after a watchdog restart)
        for kk, kp in (('ack1', 'K1'), ('ack2', 'K2')):
            if int(e.get(kk, -1)) > 0: g['ack'].append((int(e[kk]) - int(e[kp])) / 1e6)
        g['rs_depth'] += int(e.get('rs_depth', 0)); g['rs_ai'] += int(e.get('rs_ai', 0))
    pp = dp[:-8] + '.ping.txt'
    if os.path.exists(pp):
        ts = [float(x) for x in re.findall(r'^\[(\d+\.\d+)\] \d+ bytes from', open(pp).read(), re.M)]
        g['ping'].append(max((b - a for a, b in zip(ts, ts[1:])), default=float('nan')))

def tstats(T):
    n = len(T); ok = sum(t <= 2.0 for t in T); fin = [t * 1000 for t in T if t != INF]
    return n, ok, fin
print('## T_img (phase 2: depth fault, then R at 0.2-3.0 s; QNX clock)\n')
print('| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|')
okc = {}
for c in CONDS:
    if c not in G: continue
    g = G[c]; n, ok, fin = tstats(g['T2']); n1, ok1, _ = tstats(g['T1'])
    okc[c] = n > 0 and ok / n >= 0.99
    print(f"| {c} | {g['runs']} | {n} | **{ok}/{n} = {100 * ok / max(n, 1):.1f}%** | {pct(fin, .5):.1f} | {pct(fin, .99):.1f} | {max(fin) if fin else float('nan'):.1f} | {n - len(fin)} | {ok1}/{n1} | {g['view_lost']} | {g['sup_lost']} | {max(g['ping'], default=float('nan')):.1f} |")
print('\n## Depth distance shown on screen / sent in the message (both phases)\n')
print('| condition | frames depth distance | frames depth "clear" | frames no depth distance | frames depth off | **old depth shown as fresh (frames)** | messages | messages using depth / detection | messages NO DISTANCE | **old depth in a message** | **"clear" sent without depth** | distance without source time | depth result not matched to a recorded frame | detection > 500 ms shown (informative) |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|---|---|')
for c in CONDS:
    if c not in G: continue
    g = G[c]
    print(f"| {c} | {g['fr_dist']} | {g['fr_clear']} | {g['fr_nod']} | {g['fr_off']} | **{g['stale_f']}** | {g['msgs']} | {g['msg_dep']} / {g['msg_det']} | {g['msg_nod']} | **{g['stale_m']}** | **{g['clear_nodep']}** | {g['nosrc']} | {g['unmatched']} | {g['det_stale']} |")
print('\n## Fault -> no depth distance (phase 1: fault 1.2 s after R, while depth results are shown)\n')
print('| condition | episodes | screen: no depth distance p50 / max ms | recovered in time | oldest depth shown after the fault, max ms | fault taken after request p50 / max ms | ai_depth restarts | ai_dist restarts | D-mem MB reached | D-spin lowest priority over threads | D-spin policy:prio per thread (count) |')
print('|---|---|---|---|---|---|---|---|---|---|---|')
for c in CONDS:
    if c not in G: continue
    g = G[c]
    if c in FAULTS:
        print(f"| {c} | {g['p1']} | {pct(g['t_nod'], .5):.0f} / {max(g['t_nod'], default=float('nan')):.0f} | {g['recovered']} | {max(g['max_age_after_k'], default=float('nan')):.0f} | {pct(g['ack'], .5):.1f} / {max(g['ack'], default=float('nan')):.1f} | {g['rs_depth']} | {g['rs_ai']} | {(str(min(g['mem'])) + '-' + str(max(g['mem']))) if g['mem'] else '-'} | {sorted(set(g['spin'])) if g['spin'] else '-'} | {dict(g['spin_thr']) if g['spin_thr'] else '-'} |")
    elif c == 'D1':
        print(f"| D1 (no fault, control) | {g['p1']} | no-depth frames after the marker: {g['nod_d1']} | - | {max(g['max_age_after_k'], default=float('nan')):.0f} | - | {g['rs_depth']} | {g['rs_ai']} | - | - | - |")
if 'D1' in G:
    g = G['D1']; a = g['age']
    if a: print(f"\nD1 depth result age when shown (send time - capture time of its source frame): p50 {pct(a, .5):.0f} ms, p99 {pct(a, .99):.0f} ms, max {max(a):.0f} ms (n={len(a)}).")
    if g['rate_s'] > 0: print(f"D1 depth update rate: {g['rate_n'] / g['rate_s']:.2f} new results/s during R ({g['rate_n']} results in {g['rate_s']:.0f} s); interval between new results p50 {pct(g['gaps'], .5):.0f} ms, p99 {pct(g['gaps'], .99):.0f} ms, max {max(g['gaps'], default=float('nan')):.0f} ms.")
    if g['run_s'] > 0: print(f"D1 ai_depth results over the whole runs (incl. gear D and set-up): {g['nres']} in {g['run_s']:.0f} s = {g['nres'] / g['run_s']:.2f}/s.")
    if g['ready']: print(f"D1 thread registration (first run): `{g['ready'][0]}`")

c1 = okc.get('D1', False)
c2 = all(okc.get(c, False) for c in FAULTS) and all(c in G for c in FAULTS)
stale = sum(G[c]['stale_f'] + G[c]['stale_m'] + G[c]['clear_nodep'] for c in FAULTS if c in G)
nod_ok = all(c in G and (len(G[c]['t_nod']) + G[c]['recovered'] == G[c]['p1']) and G[c]['p1'] > 0 for c in FAULTS)
persist_ok = all(c in G and G[c]['recovered'] == 0 for c in ('D-spin', 'D-block', 'D-mem'))
c3 = stale == 0 and nod_ok and persist_ok and all(c in G for c in FAULTS)
def tl(c):
    n, ok, fin = tstats(G[c]['T2']) if c in G else (0, 0, [])
    return f"{c} {ok}/{n}, p50/p99/max {pct(fin, .5):.0f}/{pct(fin, .99):.0f}/{max(fin) if fin else float('nan'):.0f} ms"
print(f"\nC9c-1 (D1: T_img <= 2.0 s >= 99%): {'PASS' if c1 else 'FAIL'} ({tl('D1')}; baseline {tl('D0')})")
print(f"C9c-2 (D-crash, D-spin, D-block, D-mem each >= 99%): {'PASS' if c2 else 'FAIL'} ({'; '.join(tl(c) for c in FAULTS)})")
print(f"C9c-3 (no depth distance older than 800 ms shown or sent as fresh; no depth distance instead): {'PASS' if c3 else 'FAIL'} (old depth frames + messages + clear-without-depth in depth faults: {stale}; "
      f"persistent faults (spin/block/mem) showed no depth distance in every phase-1 episode: {'yes' if persist_ok else 'no'})")
claim = c1 and c2 and c3
CLAIM = '"AI 두 개(물체 탐지·깊이)를 같은 QNX 컴퓨터에 붙여도 이 시험의 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다"'
print('Claim rule (C9c-1, C9c-2, C9c-3 all PASS): ' + ('met - may write: ' + CLAIM + ' (not: accuracy, QNX-only, certification)' if claim else 'NOT met - do not write the C9c claim'))
