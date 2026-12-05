#!/usr/bin/env python3
"""C9 analysis (AI distance on the same QNX computer). Input: <dir>/<N0|N1|A-crash|A-spin|A-block|A-mem>_r<rep>.{drv.txt,csv,ping.txt}.
Pre-registered (docs/concept.md C9, never loosened):
  C9-1: N1, T_img <= 2.0 s in >= 99 % (p50/p99/max next to N0, no criterion for those).
  C9-2: A-crash, A-spin, A-block, A-mem each T_img <= 2.0 s in >= 99 %.
  C9-3: in every AI fault, once the last AI result is older than 500 ms the screen and the message say "no distance"; frames that show an
        old distance as fresh: 0. Time fault -> "no distance" p50/max reported.
T_img = R sent -> first fresh valid frame sent (QNX clock; no frame = infinity), from the phase-2 R events (fault, then R at 0.2-3.0 s).
Stale-distance check, on the host record (independent of what the QNX side decided):
  frame shown with a distance / "no obstacle" (overlay state 2/3) whose analysed frame was captured > 500 ms before the frame was sent,
  or whose capture time is missing; CAN-format message with state 2/3 whose frame is > 500 ms old at send time. Also reported: overlay
  results that do not match a frame recorded on the host (same frame number and capture time) - packets can be lost, so not judged.
Fault -> NO DISTANCE: phase 1 (the fault is injected 1.2 s after R, while results are shown): first frame / message after the fault
  with state 1. If the AI came back in time (A-crash: restarted) so that no result ever became older than 500 ms, there is no NO DISTANCE
  and the episode is counted as "recovered in time".
Usage: analyze_c9.py <dir>   -> markdown on stdout"""
import csv, glob, os, re, sys, collections
D = sys.argv[1]; INF = float('inf'); STALE = 0.5
CONDS = ['N0', 'N1', 'A-crash', 'A-spin', 'A-block', 'A-mem']; FAULTS = CONDS[2:]
def pct(v, p):
    v = sorted(v); return v[min(len(v) - 1, int(round(p * (len(v) - 1))))] if v else float('nan')
G = collections.defaultdict(lambda: dict(T2=[], T1=[], stale_f=0, stale_m=0, fr_dist=0, fr_clear=0, fr_nod=0, fr_off=0, msgs=0, msg_nod=0, msg_dist=0, msg_can=0,
                                         unmatched=0, t_nod=[], t_nod_msg=[], recovered=0, p1=0, nod_n1=0, age=[], view_lost=0, sup_lost=0, ping=[], runs=0,
                                         mem=[], spin=[], ack=[], rs_ai=0, max_age_after_k=[]))
for dp in sorted(glob.glob(os.path.join(D, '*.drv.txt'))):
    m = re.match(r'(N0|N1|A-crash|A-spin|A-block|A-mem)_r(\d+)\.drv\.txt$', os.path.basename(dp))
    if not m: continue
    g = G[m.group(1)]; g['runs'] += 1; fault = m.group(1) in FAULTS
    R = {}; K = {}; EP = []
    for line in open(dp):
        p = line.split()
        if p[:1] == ['R']: R[int(p[1])] = (p[4], int(p[5].split('=')[1]), int(p[2]))      # rid -> (phase, ep, t_sent)
        elif p[:1] == ['K']: K[(int(p[1]), p[3])] = int(p[4])                             # (ep, phase) -> t
        elif p[:1] == ['EP']: EP.append(dict(kv.split('=', 1) for kv in p[3:]))
    rows = list(csv.DictReader(open(dp[:-8] + '.csv'))) if os.path.exists(dp[:-8] + '.csv') else []
    first = {}; sent = set(); byrid = collections.defaultdict(list); msgs = []
    for r in rows:
        if r['kind'] == '1':
            rid, ts = int(r['rid']), int(r['t_send'])
            if int(r['flags']) & 1: first[rid] = (ts - int(r['t_rsent'])) / 1e9
            sent.add((int(r['seq']), int(r['t_cap'])))
            st = int(r['ai_state']) if r.get('ai_state') not in (None, '') else 0
            tc = int(r['ai_t_cap']) if r.get('ai_t_cap') not in (None, '') else 0
            byrid[rid].append((ts, st, tc, int(r['ai_seq'] or 0) if r.get('ai_seq') else 0))
        elif r['kind'] == '5':
            msgs.append((int(r['t_send']), int(r['reason']), int(r['t_cap']), int(r['flags'])))
    for rid, (ph, ep, _t) in R.items():
        (g['T2'] if ph == 'P2' else g['T1']).append(first.get(rid, INF))
    for rid, fr in byrid.items():
        for ts, st, tc, aseq in fr:
            if st in (2, 3):
                g['fr_dist' if st == 3 else 'fr_clear'] += 1
                if not tc or (ts - tc) / 1e9 > STALE: g['stale_f'] += 1
                elif (aseq, tc) not in sent: g['unmatched'] += 1
                if tc and m.group(1) == 'N1': g['age'].append((ts - tc) / 1e6)
            elif st == 1: g['fr_nod'] += 1
            else: g['fr_off'] += 1
    for ts, st, tc, via in msgs:
        g['msgs'] += 1; g['msg_can'] += via == 1
        if st in (2, 3):
            g['msg_dist'] += 1
            if not tc or (ts - tc) / 1e9 > STALE: g['stale_m'] += 1
        elif st == 1: g['msg_nod'] += 1
    # phase 1: fault while the distance is shown
    for rid, (ph, ep, _t) in R.items():
        if ph != 'P1' or (ep, 'P1') not in K: continue
        k1 = K[(ep, 'P1')]; g['p1'] += 1
        fr = [x for x in byrid.get(rid, []) if x[0] >= k1]
        nod = [x[0] for x in fr if x[1] == 1]
        ages = [(x[0] - x[2]) / 1e6 for x in fr if x[1] in (2, 3) and x[2]]
        if ages: g['max_age_after_k'].append(max(ages))
        end = max((x[0] for x in fr), default=k1)
        mnod = [t for t, st, tc, via in msgs if k1 <= t <= end + 200000000 and st == 1]
        if fault:
            if nod: g['t_nod'].append((nod[0] - k1) / 1e6)
            else: g['recovered'] += 1
            if mnod: g['t_nod_msg'].append((mnod[0] - k1) / 1e6)
        elif nod: g['nod_n1'] += len(nod)
    for e in EP:
        g['view_lost'] += e.get('view_same') != '1' or e.get('view_alive') != '1'; g['sup_lost'] += e.get('sup_alive') != '1'
        for kk in ('mem_mb1', 'mem_mb2'):
            if int(e.get(kk, 0)): g['mem'].append(int(e[kk]))
        for kk in ('spin_prio1', 'spin_prio2'):
            if int(e.get(kk, 0)): g['spin'].append(int(e[kk]))
        for kk, kp in (('ack1', 'K1'), ('ack2', 'K2')):
            if int(e.get(kk, -1)) > 0: g['ack'].append((int(e[kk]) - int(e[kp])) / 1e6)
        g['rs_ai'] += int(e.get('rs_ai', 0))
    pp = dp[:-8] + '.ping.txt'
    if os.path.exists(pp):
        ts = [float(x) for x in re.findall(r'^\[(\d+\.\d+)\] \d+ bytes from', open(pp).read(), re.M)]
        g['ping'].append(max((b - a for a, b in zip(ts, ts[1:])), default=float('nan')))

def tstats(T):
    n = len(T); ok = sum(t <= 2.0 for t in T); fin = [t * 1000 for t in T if t != INF]
    return n, ok, fin
print('## T_img (phase 2: fault, then R at 0.2-3.0 s; QNX clock)\n')
print('| condition | runs | R events | T_img <= 2.0 s | p50 ms | p99 ms | max ms | no image | phase-1 R (informative) <= 2.0 s | rear_view lost | supervisor lost | VM ping gap max s |')
print('|---|---|---|---|---|---|---|---|---|---|---|---|')
okc = {}
for c in CONDS:
    if c not in G: continue
    g = G[c]; n, ok, fin = tstats(g['T2']); n1, ok1, _ = tstats(g['T1'])
    okc[c] = n > 0 and ok / n >= 0.99
    print(f"| {c} | {g['runs']} | {n} | **{ok}/{n} = {100 * ok / max(n, 1):.1f}%** | {pct(fin, .5):.1f} | {pct(fin, .99):.1f} | {max(fin) if fin else float('nan'):.1f} | {n - len(fin)} | {ok1}/{n1} | {g['view_lost']} | {g['sup_lost']} | {max(g['ping'], default=float('nan')):.1f} |")
print('\n## Distance shown on screen / in the message (both phases)\n')
print('| condition | frames with distance | frames "no obstacle" | frames NO DISTANCE | frames AI off | **old distance shown as fresh (frames)** | messages (CAN / UDP) | messages with distance or clear | messages NO DISTANCE | **old distance in a message** | result not matched to a recorded frame |')
print('|---|---|---|---|---|---|---|---|---|---|---|')
for c in CONDS:
    if c not in G: continue
    g = G[c]
    print(f"| {c} | {g['fr_dist']} | {g['fr_clear']} | {g['fr_nod']} | {g['fr_off']} | **{g['stale_f']}** | {g['msgs']} ({g['msg_can']} / {g['msgs'] - g['msg_can']}) | {g['msg_dist']} | {g['msg_nod']} | **{g['stale_m']}** | {g['unmatched']} |")
print('\n## Fault -> NO DISTANCE (phase 1: fault 1.2 s after R, while results are shown)\n')
print('| condition | episodes | screen: NO DISTANCE p50 / max ms | message: NO DISTANCE p50 / max ms | recovered in time (no NO DISTANCE needed) | oldest distance shown after the fault, max ms | fault hook taken after request p50 / max ms | AI restarts | A-mem MB reached (min-max) | A-spin priority obtained |')
print('|---|---|---|---|---|---|---|---|---|---|')
for c in CONDS:
    if c not in G: continue
    g = G[c]
    if c in FAULTS:
        print(f"| {c} | {g['p1']} | {pct(g['t_nod'], .5):.0f} / {max(g['t_nod'], default=float('nan')):.0f} | {pct(g['t_nod_msg'], .5):.0f} / {max(g['t_nod_msg'], default=float('nan')):.0f} | {g['recovered']} | {max(g['max_age_after_k'], default=float('nan')):.0f} | {pct(g['ack'], .5):.1f} / {max(g['ack'], default=float('nan')):.1f} | {g['rs_ai']} | {(str(min(g['mem'])) + '-' + str(max(g['mem']))) if g['mem'] else '-'} | {sorted(set(g['spin'])) if g['spin'] else '-'} |")
    elif c == 'N1':
        print(f"| N1 (no fault, control) | {g['p1']} | NO DISTANCE frames after the marker: {g['nod_n1']} | - | - | {max(g['max_age_after_k'], default=float('nan')):.0f} | - | {g['rs_ai']} | - | - |")
if 'N1' in G and G['N1']['age']:
    a = G['N1']['age']; print(f"\nN1: age of the analysed frame when its distance was shown (send time - capture time) p50 {pct(a, .5):.0f} ms, p99 {pct(a, .99):.0f} ms, max {max(a):.0f} ms (n={len(a)}).")

c91 = okc.get('N1', False)
c92 = all(okc.get(c, False) for c in FAULTS) and all(c in G for c in FAULTS)
stale = sum(G[c]['stale_f'] + G[c]['stale_m'] for c in FAULTS if c in G)
nod_ok = all(c in G and (len(G[c]['t_nod']) + G[c]['recovered'] == G[c]['p1']) and G[c]['p1'] > 0 for c in FAULTS)
persist_ok = all(c in G and G[c]['recovered'] == 0 for c in ('A-spin', 'A-block', 'A-mem'))
c93 = stale == 0 and nod_ok and persist_ok and all(c in G for c in FAULTS)
def tl(c): n, ok, _ = tstats(G[c]['T2']) if c in G else (0, 0, []); return f"{c} {ok}/{n}"
print(f"\nC9-1 (N1: T_img <= 2.0 s >= 99%): {'PASS' if c91 else 'FAIL'} ({tl('N1')}; {tl('N0')})")
print(f"C9-2 (A-crash, A-spin, A-block, A-mem each >= 99%): {'PASS' if c92 else 'FAIL'} ({', '.join(tl(c) for c in FAULTS)})")
print(f"C9-3 (no old distance shown as fresh; NO DISTANCE after 500 ms): {'PASS' if c93 else 'FAIL'} (old distance frames + messages in AI faults: {stale}; "
      f"persistent faults (spin/block/mem) showed NO DISTANCE in every phase-1 episode: {'yes' if persist_ok else 'no'})")
claim = c91 and c92 and c93
CLAIM = '"AI 거리 감지를 같은 QNX 컴퓨터에 붙여도, 이 시험의 AI 결함들에서 후방 영상 2초가 유지되고 오래된 거리를 보여 주지 않는다"'
print('Claim rule (C9-1, C9-2, C9-3 all PASS): ' + ('met - may write: ' + CLAIM + ' (not: QNX-only, certification / compliance, distance accuracy)' if claim else 'NOT met - do not write the C9 claim'))
