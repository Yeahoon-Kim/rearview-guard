#!/usr/bin/env python3
"""C6 Linux 쪽 결과 표. 사용: analyze6.py [results_dir] > summary.md
백분위는 가장 가까운 순위(nearest-rank, ceil(p*n)번째) 방식. p50·p99·max는 유한한 T_img만(∞는 개수 따로)."""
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
names = {'Luser': 'L-user', 'Lk_def': 'L-kernel 기본', 'Lk_hard': 'L-kernel 강화', 'Lk_hard2': 'L-kernel 강화+감시기재부팅(추가)'}
g = collections.defaultdict(list)
for r in rows:
    key = (r['cfg'] + ('_bd' + r['_file'].split('_bd')[1].split('_')[0] if '_bd' in r['_file'] else ''), r['fault']); g[key].append(r)
def cfgkey(k): 
    c = k[0].split('_bd')[0]; return (order_cfg.index(c) if c in order_cfg else 9, k[0], order_f.index(k[1]) if k[1] in order_f else 9)
print('# C6 Linux 쪽 요약 (analyze6.py 출력)\n')
print('T_img = R 송신 직전 -> 신선한 첫 프레임 sendto 직전(게스트 CLOCK_MONOTONIC). 재부팅이 있어 게스트 R이 없는 경우는 호스트 수신 시각 기준(계획 R 시각 = K 수신 시각 + d)이며 `호스트기준` 열에 개수를 적는다. ∞ = 관찰 구간 안에 신선한 첫 프레임이 없음.\n')
print('| 구성 | 결함 | n(R) | ≤2.0 s | 반복별 ≤2.0 s | p50 | p99 | max(유한) | ∞ | 호스트기준 | 재부팅 | 재부팅 시 먹통(hb 간격) p50 | hb 간격 max | hb 간격>0.3 s | 끝까지 무응답 | view 끝상태 S/R·D·그외 | 오래된 프레임 송출 |')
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
    cname = k[0].split('_bd')[0]; label = names.get(cname, cname) + (f' (부팅 +{k[0].split("_bd")[1]} s)' if '_bd' in k[0] else '')
    print(f"| {label} | {k[1]} | {n} | **{ok/n*100:.1f}%** ({ok}/{n}) | {reps} | {fmt(pct(t,.5))} | {fmt(pct(t,.99))} | {fmt(max(t) if t else None)} | {ninf} | {nh} | {len(reb)} | {fmt(pct(gapr,.5)) if gapr else '-'} | {fmt(max(gaps) if gaps else None)} | {big} | {cens} | {vs['SR']}·{vs['D']}·{vs['other']} | {stale} |")
    detail.append((k, rs))
print('\n- `재부팅` = 게스트가 다시 부팅된 에피소드(하트비트 게스트 시계가 줄어듦 또는 BOOT 이벤트 2회). `view 끝상태`는 R+3.0 s에 게스트가 보낸 END 이벤트의 값이라 재부팅·먹통으로 END가 없으면 `그외`로 센다(재부팅 뒤에는 새 부팅의 view가 프레임을 보냈는지가 `∞` 열로 드러난다).')
print('- hb 간격 = 호스트가 50 ms마다 보내는 UDP 하트비트의 응답 사이 최대 간격(K-0.1 s 이후). 정상은 약 50~60 ms.')
print('\n## 원인 표지(콘솔) 에피소드 수\n')
print('| 구성 | 결함 | oops | panic | softlockup | hung_task | 복구 성공(모듈 재적재) | 복구 실패 | 감시기 stall 감지 |')
print('|---|---|---|---|---|---|---|---|---|')
for k, rs in detail:
    s = lambda c: sum(int(r[c] or 0) for r in rs if r[c] not in ('', None))
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | {s('oops')} | {s('panic')} | {s('softlockup')} | {s('hung')} | {sum(1 for r in rs if (r['reload_ok'] or '0') not in ('0',''))} | {sum(1 for r in rs if (r['reload_fail'] or '0') not in ('0',''))} | {sum(1 for r in rs if (r['first_detect_ms'] or '-1') not in ('-1',''))} |")
print('\n## 재부팅 에피소드의 타이밍\n')
print('| 구성 | 결함 | 재부팅 수 | 첫 부팅(QEMU 시작->첫 하트비트) p50 | 재부팅 첫 하트비트까지 먹통 p50 / max | 재부팅->첫 프레임 p50 |')
print('|---|---|---|---|---|---|')
for k, rs in detail:
    reb = [r for r in rs if r['rebooted'] == '1']
    if not reb: continue
    fb = [fnum(r['boot_ms_first']) for r in rs if fnum(r['boot_ms_first']) is not None]
    ou = [fnum(r['reboot_outage_ms']) for r in reb if fnum(r['reboot_outage_ms']) is not None]
    rf = [fnum(r['reboot_to_frame_ms']) for r in reb if fnum(r['reboot_to_frame_ms']) is not None]
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | {len(reb)} | {fmt(pct(fb,.5))} | {fmt(pct(ou,.5))} / {fmt(max(ou) if ou else None)} | {fmt(pct(rf,.5))} |")
print('\n## d(R 지연) 구간별 ≤2.0 s (같은 d 시퀀스를 모든 구성이 씀)\n')
print('| 구성 | 결함 | d 0.2~1.0 s | d 1.0~2.0 s | d 2.0~3.0 s |')
print('|---|---|---|---|---|')
for k, rs in detail:
    cells = []
    for lo, hi in ((200, 1000), (1000, 2000), (2000, 3001)):
        sub = [r for r in rs if lo <= int(r['d_ms']) < hi]; cells.append(f"{sum(int(r['le2'] or 0) for r in sub)}/{len(sub)}")
    cname = k[0].split('_bd')[0]
    print(f"| {names.get(cname, cname)} | {k[1]} | " + ' | '.join(cells) + ' |')
