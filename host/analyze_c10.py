#!/usr/bin/env python3
"""C10 analysis (4 vCPUs, safety path pinned to cores 0-1, ai_dist / ai_depth pinned to cores 2-3). docs/concept.md C10, pre-registered,
never loosened:
  C10-1: in the 4-core configuration the earlier verdicts pass again with the same criteria and repetitions: make test, bench (C2: isolated
         >= 99 % in every fault), C4, C9-1/2/3, C9c-1/2/3. (C7, C8: 2-core results kept; re-measured only if time remains.)
  C10-2 (product goal, not a safety claim): D1 (both AIs healthy) frames showing "no depth distance" <= 5 % (2 cores, C9c D1: 22 %).
         Depth update interval p50 / p99 also reported.
  C10-3: during the measurement 0 kernel samples of an AI thread on cores 0-1 and 0 of a safety-path thread on cores 2-3.
         "Sample of a thread on a core" = the thread was RUNNING on that core at the sampling instant (procfs state + last_cpu), fixed before the
         C10 runs: last_cpu alone is not an execution record for blocked threads (results/c10/lastcpu_check/). All-state counts are also printed.
Claim rule: C10-1 and C10-3 -> "AI를 별도 코어에 묶은 4코어 구성에서도 같은 안전 기준을 통과했다". C10-2 is a product-quality goal, kept apart.
4 cores is not a reproduction of any real automotive SoC.
The verdicts of each test are taken from that test's own analysis script (run here on both folders), so 2-core and 4-core are judged by the
same code. C10-3 from the <tag>.cpus.txt files (rg_ctl cpus, see src/rg_ctl.c) of every 4-core run.
Usage: analyze_c10.py <results dir (containing bench, c4, c9, c9c and c10/)>  -> markdown on stdout"""
import glob, os, re, subprocess, sys
R = sys.argv[1]; C10 = os.path.join(R, 'c10'); H = os.path.dirname(os.path.abspath(__file__))

def run(script, d):
    if not os.path.isdir(d): return None, None
    p = subprocess.run([sys.executable, os.path.join(H, script), d], capture_output=True, text=True)
    return p.stdout, p.returncode

def line(txt, start):
    for l in (txt or '').splitlines():
        if l.startswith(start): return l
    return ''

def verdict(txt, start):
    l = line(txt, start); return 'PASS' if ': PASS' in l else ('FAIL' if l else 'not run')

def bench(d):
    out, _ = run('analyze_bench.py', d)
    if out is None: return None, 'not run', ''
    rows = [l for l in out.splitlines() if l.startswith('| ') and '**' in l]
    iso = []
    for l in rows:
        c = [x.strip() for x in l.strip('|').split('|')]
        m = re.search(r'\*\*(\d+)/(\d+)', c[1]); iso.append((c[0], int(m.group(1)), int(m.group(2))))
    ok = bool(iso) and all(n and a / n >= 0.99 for _, a, n in iso)
    return iso, 'PASS' if ok else 'FAIL', out

def smoke(d):
    out, rc = run('smoke_check.py', d)
    if out is None: return 'not run', ''
    return ('PASS' if rc == 0 else 'FAIL'), out

def c9c_extra(txt):
    r = {}
    for l in (txt or '').splitlines():
        if l.startswith('| D1 |') and l.count('|') > 10 and 'frames' not in l:
            c = [x.strip() for x in l.strip('|').split('|')]
            if len(c) >= 5 and c[1].isdigit() and c[4].isdigit() and not c[2].startswith('**'):
                dist, clear, nod = int(c[1]), int(c[2]), int(c[3]); r['nod'] = (nod, dist + clear + nod)
            elif c[1].isdigit() and c[2].isdigit() and c[3].startswith('**'):
                m = re.search(r'\*\*(\d+)/(\d+)', c[3]); r['t'] = (m.group(1), m.group(2), c[4], c[5], c[6])
        m = re.search(r'D1 depth update rate: ([\d.]+) new results/s .*?p50 (\d+) ms, p99 (\d+) ms, max (\d+) ms', l)
        if m: r['rate'] = m.groups()
        m = re.search(r'D1 depth result age when shown .*?p50 (\d+) ms, p99 (\d+) ms, max (\d+) ms', l)
        if m: r['age'] = m.groups()
    return r

def cpus(d):
    files = sorted(glob.glob(os.path.join(d, '*', '*.cpus.txt')))
    runs = sorted(glob.glob(os.path.join(d, '*', '*.drv.txt')))
    z = lambda: dict(ai=[0] * 8, safety=[0] * 8)
    run, tot = z(), z(); viol = [0, 0]; viol_all = [0, 0]; bad = []; depth_thr = {}; names = {}; nsamp = 0; pin_lines = set()
    for f in files:
        txt = open(f).read()
        m = re.search(r'^CPUS ncpu=(\d+) samples=(\d+).*pin=(\w+)', txt, re.M)
        v = re.search(r'^CPUVIOL ai_on_safety_cores=(\d+) safety_on_ai_cores=(\d+)', txt, re.M)
        va = re.search(r'^CPUVIOL_ALLSTATES ai_on_safety_cores=(\d+) safety_on_ai_cores=(\d+)', txt, re.M)
        if not m or not v or not va: bad.append(os.path.relpath(f, d) + ' (no summary)'); continue
        if m.group(1) != '4' or m.group(3) != 'on': bad.append(os.path.relpath(f, d) + f' (ncpu={m.group(1)} pin={m.group(3)})')
        nsamp += int(m.group(2)); viol[0] += int(v.group(1)); viol[1] += int(v.group(2)); viol_all[0] += int(va.group(1)); viol_all[1] += int(va.group(2))
        for kind, acc in (('CPURUN', run), ('CPUGRP', tot)):
            for g in re.finditer(r'^' + kind + r' (\w+) .*$', txt, re.M):
                for c, n in re.findall(r' cpu(\d)=(\d+)', g.group(0)): acc[g.group(1)][int(c)] += int(n)
        for t in re.finditer(r'^CPUTHR (\S+) pid=(\d+) tid=(\d+) group=\w+ (.*)$', txt, re.M):
            cs = [0] * 8; rs = [0] * 8
            for c, n in re.findall(r'cpu(\d)=(\d+)', t.group(4)): cs[int(c)] = int(n)
            for c, n in re.findall(r'run(\d)=(\d+)', t.group(4)): rs[int(c)] = int(n)
            k = names.setdefault(t.group(1), [0, [0] * 8, [0] * 8]); k[0] += 1
            k[1] = [a + b for a, b in zip(k[1], cs)]; k[2] = [a + b for a, b in zip(k[2], rs)]
            if t.group(1) == 'ai_depth': depth_thr.setdefault((f, t.group(2)), []).append((int(t.group(3)), cs, rs))
    for r in runs:
        p = line(open(r).read(), 'PIN ')
        pin_lines.add(p.strip() or 'no PIN line')
    missing = [os.path.relpath(r, d) for r in runs if not os.path.exists(r[:-8] + '.cpus.txt')]
    return dict(files=len(files), runs=len(runs), missing=missing, bad=bad, viol=viol, viol_all=viol_all, run=run, tot=tot, names=names,
                depth_thr=depth_thr, nsamp=nsamp, pin_lines=pin_lines)

# ---- tests on both configurations ----
T = {}
for k, d2, d4 in (('test', os.path.join(R, 'smoke'), os.path.join(C10, 'test')),):
    T[k] = (smoke(d2), smoke(d4))
B2, b2v, _ = bench(os.path.join(R, 'bench')); B4, b4v, _ = bench(os.path.join(C10, 'bench'))
c4_2, _ = run('analyze_c4.py', os.path.join(R, 'c4')); c4_4, _ = run('analyze_c4.py', os.path.join(C10, 'c4'))
c9_2, _ = run('analyze_c9.py', os.path.join(R, 'c9')); c9_4, _ = run('analyze_c9.py', os.path.join(C10, 'c9'))
cc_2, _ = run('analyze_c9c.py', os.path.join(R, 'c9c')); cc_4, _ = run('analyze_c9c.py', os.path.join(C10, 'c9c'))
X2, X4 = c9c_extra(cc_2), c9c_extra(cc_4)

print('# C10: 4 vCPUs with core pinning vs 2 vCPUs (same tests, same criteria, same repetitions)\n')
print('4 cores is a test configuration of this QEMU VM, not a reproduction of any real automotive SoC. 2-core results stay as measured '
      '(the tighter condition).\n')
print('## Verdicts side by side\n')
print('| test (criterion) | 2 vCPUs, no pinning (results/) | 4 vCPUs, pinned (results/c10/) |')
print('|---|---|---|')
print(f"| make test (3 checks) | {T['test'][0][0]} | {T['test'][1][0]} |")
def bcell(B, v):
    if B is None: return 'not run'
    return f"{v} (" + ', '.join(f"{n.split(' (')[0].split(',')[0]} {a}/{t}" for n, a, t in B) + ')'
print(f"| bench, C2 level (isolated >= 99 % in every fault) | {bcell(B2, b2v)} | {bcell(B4, b4v)} |")
print(f"| C4 | {verdict(c4_2, 'C4 verdict')} | {verdict(c4_4, 'C4 verdict')} |")
for k in ('C9-1', 'C9-2', 'C9-3'): print(f"| {k} | {verdict(c9_2, k + ' ')} | {verdict(c9_4, k + ' ')} |")
for k in ('C9c-1', 'C9c-2', 'C9c-3'): print(f"| {k} | {verdict(cc_2, k + ' ')} | {verdict(cc_4, k + ' ')} |")

def tline(txt, k):
    l = line(txt, k + ' '); m = re.search(r': (?:PASS|FAIL) \((.*)\)\s*$', l); return m.group(1) if m else '-'
print('\n## T_img details (from each analysis)\n')
print('| test | 2 vCPUs | 4 vCPUs |'); print('|---|---|---|')
for k in ('C9-1', 'C9-2'): print(f"| {k} | {tline(c9_2, k)} | {tline(c9_4, k)} |")
for k in ('C9c-1', 'C9c-2'): print(f"| {k} | {tline(cc_2, k)} | {tline(cc_4, k)} |")

print('\n## Depth (D1, both AIs healthy)\n')
print('| measure | 2 vCPUs | 4 vCPUs |'); print('|---|---|---|')
def nod(X): return f"{X['nod'][0]}/{X['nod'][1]} = {100 * X['nod'][0] / X['nod'][1]:.1f} %" if X.get('nod') and X['nod'][1] else '-'
print(f"| frames with \"no depth distance\" (of frames with depth on) | {nod(X2)} | {nod(X4)} |")
print(f"| new depth results per second during R | {X2.get('rate', ['-'])[0]} | {X4.get('rate', ['-'])[0]} |")
print(f"| interval between new depth results p50 / p99 / max ms | {'/'.join(X2['rate'][1:]) if 'rate' in X2 else '-'} | {'/'.join(X4['rate'][1:]) if 'rate' in X4 else '-'} |")
print(f"| age of the shown depth result p50 / p99 / max ms | {'/'.join(X2['age']) if 'age' in X2 else '-'} | {'/'.join(X4['age']) if 'age' in X4 else '-'} |")

Cp = cpus(C10)
print('\n## CPU pinning (kernel samples: rg_ctl cpus at priority 60 every 20 ms during every 4-core run)\n')
print(f"runs: {Cp['runs']}, sample files: {Cp['files']}, runs without a sample file: {len(Cp['missing'])} {Cp['missing'][:5] if Cp['missing'] else ''}; "
      f"files with a problem: {Cp['bad'] if Cp['bad'] else 'none'}; sampling rounds: {Cp['nsamp']}")
print(f"PIN lines in the run logs: {sorted(Cp['pin_lines'])}\n")
print('Samples where the thread was RUNNING (executing at the sampling instant; used for C10-3):\n')
print('| group | cpu0 | cpu1 | cpu2 | cpu3 |'); print('|---|---|---|---|---|')
for g in ('safety', 'ai'): print(f"| {g} | " + ' | '.join(str(x) for x in Cp['run'][g][:4]) + ' |')
print('\nAll samples whatever the thread state (last_cpu; informative: for a blocked thread the kernel can name a CPU it did not execute on, '
      'see results/c10/lastcpu_check/):\n')
print('| group | cpu0 | cpu1 | cpu2 | cpu3 |'); print('|---|---|---|---|---|')
for g in ('safety', 'ai'): print(f"| {g} | " + ' | '.join(str(x) for x in Cp['tot'][g][:4]) + ' |')
print('\n| program | threads seen (all runs) | running cpu0 | running cpu1 | running cpu2 | running cpu3 | all-state cpu0..3 |'); print('|---|---|---|---|---|---|---|')
for n, (cnt, cs, rs) in sorted(Cp['names'].items()): print(f"| {n} | {cnt} | " + ' | '.join(str(x) for x in rs[:4]) + ' | ' + '/'.join(str(x) for x in cs[:4]) + ' |')
dt = Cp['depth_thr']
if dt:
    per = sorted(len(v) for v in dt.values())
    print(f"\nai_depth threads per process instance: min {per[0]}, max {per[-1]} over {len(per)} instances (main = OpenMP thread 0, OpenMP worker(s), any other); "
          f"running samples of any ai_depth thread: cores 0-1 {sum(r[0] + r[1] for v in dt.values() for _, c, r in v)}, "
          f"cores 2-3 {sum(r[2] + r[3] for v in dt.values() for _, c, r in v)}")
print(f"All-state (last_cpu) samples outside the group's cores, informative: AI on 0-1 {Cp['viol_all'][0]}, safety on 2-3 {Cp['viol_all'][1]}")

c1 = all(v == 'PASS' for v in (T['test'][1][0], b4v, verdict(c4_4, 'C4 verdict'), verdict(c9_4, 'C9-1 '), verdict(c9_4, 'C9-2 '),
                                 verdict(c9_4, 'C9-3 '), verdict(cc_4, 'C9c-1 '), verdict(cc_4, 'C9c-2 '), verdict(cc_4, 'C9c-3 ')))
pins_ok = Cp['pin_lines'] and all('ncpu=4 pin=on' in p for p in Cp['pin_lines'])
c1 = c1 and bool(pins_ok)
frac = X4['nod'][0] / X4['nod'][1] if X4.get('nod') and X4['nod'][1] else None
c2 = frac is not None and frac <= 0.05
c3 = (Cp['files'] > 0 and not Cp['missing'] and not Cp['bad'] and Cp['viol'] == [0, 0]
      and sum(Cp['run']['ai']) > 0 and sum(Cp['run']['safety']) > 0)
print(f"\nC10-1 (4 cores: make test, bench C2 level, C4, C9-1/2/3, C9c-1/2/3 pass again with the same criteria; every run had ncpu=4 pin=on): "
      f"{'PASS' if c1 else 'FAIL'}")
print(f"C10-2 (D1 frames with \"no depth distance\" <= 5 %): {'PASS' if c2 else 'FAIL'} "
      f"({nod(X4)}; 2 cores {nod(X2)}; depth interval p50/p99 {'/'.join(X4['rate'][1:3]) if 'rate' in X4 else '-'} ms)")
print(f"C10-3 (0 samples of an AI thread on cores 0-1 and of a safety-path thread on cores 2-3): {'PASS' if c3 else 'FAIL'} "
      f"(running samples: AI on 0-1: {Cp['viol'][0]}, safety on 2-3: {Cp['viol'][1]}, AI running samples {sum(Cp['run']['ai'])}, safety running samples {sum(Cp['run']['safety'])}, "
      f"runs without samples {len(Cp['missing'])})")
CLAIM = '"AI를 별도 코어에 묶은 4코어 구성에서도 같은 안전 기준을 통과했다"'
print('Claim rule (C10-1 and C10-3): ' + ('met - may write: ' + CLAIM + ' (4 cores is not a reproduction of a real automotive SoC; C10-2 is a product goal, '
      'not part of the safety claim)' if c1 and c3 else 'NOT met - do not write the C10 claim'))
