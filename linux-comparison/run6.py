#!/usr/bin/env python3
"""Host-side harness/receiver (WSL, root). Boots a fresh QEMU guest for every episode and tests one fault.
Usage: run6.py --cfg Luser|Lk_def|Lk_hard --fault crash|spin|block|irqoff --n 30 --rep 1 [--lane 0] [--out DIR]
Output (<out>/<cfg>_<fault>_r<rep>.*): .csv (frames received by the host, the usual 10 columns + ep), .ep.csv (per-episode summary), .drv.txt (guest events with host receive time), .con.txt (console lines with host time)."""
import argparse, os, random, select, signal, socket, struct, subprocess, sys, time

W = os.environ.get('V6L_WORK', '/root/v6l')
HDR = struct.Struct('<4I4q2I')   # magic flags rid seq t_cap t_rsent t_rrecv t_send stale pad
ap = argparse.ArgumentParser()
ap.add_argument('--cfg', required=True); ap.add_argument('--fault', required=True)
ap.add_argument('--n', type=int, default=30); ap.add_argument('--rep', type=int, default=1)
ap.add_argument('--lane', type=int, default=0); ap.add_argument('--out', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'results_v6linux'))
ap.add_argument('--start', type=int, default=0, help='first episode number (for resuming)')
ap.add_argument('--cap', type=float, default=8.0, help='maximum observation after the planned R time (s)')
ap.add_argument('--rule', type=int, default=0, help='1 = same seq-progress rule as QNX'); ap.add_argument('--qemu-extra', default=''); ap.add_argument('--bootdelay', type=int, default=0, help='guest init delay (s), for the slow-boot sensitivity test')
a = ap.parse_args()
CFG = {'Luser': ('user', 0), 'Lk_def': ('kernel', 0), 'Lk_hard': ('kernel', 1), 'Lk_hard2': ('kernel', 2)}
mode, hard = CFG[a.cfg]
os.makedirs(a.out, exist_ok=True)
tag = f'{a.cfg}{"_bd%d" % a.bootdelay if a.bootdelay else ""}_{a.fault}_r{a.rep}'
FP = 7822 + 10 * a.lane; EP = FP + 2; HBP = 17830 + a.lane * 10; GOP = HBP + 1; RP = HBP + 2
HARD_ARGS = 'oops=panic panic=-1 softlockup_panic=1 hung_task_panic=1'
if os.environ.get('V6L_NMI', '0') == '1': HARD_ARGS += ' nmi_watchdog=1 hardlockup_panic=1'

def mksock(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 16 << 20)
    s.bind(('0.0.0.0', port)); s.setblocking(False); return s
fsock, esock = mksock(FP), mksock(EP)
hsock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); hsock.bind(('127.0.0.1', 0)); hsock.setblocking(False)
osock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
fcsv = open(f'{a.out}/{tag}.csv', 'a'); fdrv = open(f'{a.out}/{tag}.drv.txt', 'a'); fcon = open(f'{a.out}/{tag}.con.txt', 'a'); fep = f'{a.out}/{tag}.ep.csv'
if not os.path.exists(fep) or os.path.getsize(fep) == 0: open(fep, 'w').write('')
if os.path.getsize(f'{a.out}/{tag}.csv') == 0: fcsv.write('host_ns,flags,rid,seq,t_cap,t_rsent,t_rrecv,t_send,stale,nbytes,ep\n')
EPCOLS = ['cfg','fault','rep','ep','rid','d_ms','boot_ok','K_host_ns','Rplan_host_ns','first_frame','t_img_guest_ms','t_img_host_ms','t_img_ms','t_img_src','le2','rebooted','boot_ms_first','reboot_outage_ms','reboot_to_frame_ms','hb_max_gap_ms','hb_censored','hb_n','view_end','sup_adv','end_seen','stale_sent','frames','oops','panic','softlockup','hung','hardlock','wdt','restarts_cam','restarts_view','reload_ok','reload_fail','first_detect_ms','observe_s','qemu_rc']
if os.path.getsize(fep) == 0: open(fep, 'w').write(','.join(EPCOLS) + '\n')

def run_episode(ep, retry=0):
    rid = 1000 * a.rep + ep + 1
    rng = random.Random(1000 * a.rep + ep)
    d_ms = int(200 + rng.random() * 2800)
    sockpath = f'/tmp/rc6_con_{a.lane}.sock'
    if os.path.exists(sockpath): os.unlink(sockpath)
    lst = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); lst.bind(sockpath); lst.listen(1); lst.setblocking(False)
    cmd = ['qemu-system-x86_64', '-enable-kvm', '-cpu', 'host', '-smp', '2', '-m', '512', '-kernel', f'{W}/vmlinuz', '-initrd', f'{W}/rc6.cpio.gz',
           '-append', f'console=hvc0 loglevel=5 rc.mode={mode} rc.hard={hard} rc.hostport={FP} rc.bootdelay={a.bootdelay} rc.rule={a.rule} ' + (HARD_ARGS if hard else ''),
           '-display', 'none', '-monitor', 'none', '-serial', 'none', '-device', 'virtio-serial-pci', '-chardev', f'socket,id=con0,path={sockpath}', '-device', 'virtconsole,chardev=con0',
           '-netdev', f'user,id=n0,hostfwd=udp:127.0.0.1:{HBP}-:7830,hostfwd=udp:127.0.0.1:{GOP}-:7831,hostfwd=udp:127.0.0.1:{RP}-:7801',
           '-device', 'virtio-net-pci,netdev=n0']
    if hard: cmd += ['-device', 'i6300esb', '-action', 'watchdog=reset']
    if a.qemu_extra: cmd += a.qemu_extra.split()
    t_start = time.monotonic_ns()
    qp = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=open(f'/tmp/rc6_qemu_err_{a.lane}.txt', 'w'))
    con = None; conbuf = b''
    ev = {}; boots = []; hb_rx = []; hb_seq = 0; hb_sent = {}; next_hb = t_start
    K_host = None; R_host = None; first = None; rows = 0; stale_sent = 0; end_info = None; con_lines = []
    reboot_host = None; last_go = 0; last_rfb = 0; fr_rows = []
    d_ns = d_ms * 1000000
    end_t = None; abort = None
    while True:
        now = time.monotonic_ns()
        if now >= next_hb:
            hb_seq += 1; hb_sent[hb_seq] = now; hsock.sendto(struct.pack('<Q', hb_seq), ('127.0.0.1', HBP)); next_hb += 50_000_000
            if next_hb < now: next_hb = now + 50_000_000
        if K_host is None and boots and now - last_go >= 100_000_000:
            osock.sendto(f'GO {rid} {a.fault} {d_ms}'.encode(), ('127.0.0.1', GOP)); last_go = now
        if reboot_host is not None and first is None and K_host is not None and now >= K_host + d_ns and now - last_rfb >= 100_000_000:
            osock.sendto(struct.pack('<IIq', 0x52454152, rid, 0), ('127.0.0.1', RP)); last_rfb = now   # after a reboot the host announces gear R (t_sent=0)
        rl = [fsock, esock, hsock] + ([con] if con else [lst])
        r, _, _ = select.select(rl, [], [], 0.004)
        now = time.monotonic_ns()
        for s in r:
            if s is lst:
                con, _ = lst.accept(); con.setblocking(False)
            elif s is con:
                try: d = con.recv(65536)
                except BlockingIOError: continue
                if not d: continue
                conbuf += d
                while b'\n' in conbuf:
                    ln, conbuf = conbuf.split(b'\n', 1); t = time.monotonic_ns(); txt = ln.decode('latin1').rstrip('\r')
                    con_lines.append((t, txt)); fcon.write(f'{ep} {t} {txt}\n')
            elif s is hsock:
                while True:
                    try: d, _ = hsock.recvfrom(100)
                    except BlockingIOError: break
                    if len(d) >= 16:
                        sq, tg = struct.unpack('<Qq', d[:16]); hb_rx.append((time.monotonic_ns(), tg))
                        if len(hb_rx) >= 2 and tg < hb_rx[-2][1] - 100_000_000 and reboot_host is None: reboot_host = time.monotonic_ns()
            elif s is esock:
                while True:
                    try: d, _ = esock.recvfrom(1000)
                    except BlockingIOError: break
                    t = time.monotonic_ns(); txt = d.decode('latin1').strip(); fdrv.write(f'{ep} {t} {txt}\n')
                    p = txt.split()
                    if len(p) >= 3 and p[0] == 'EV':
                        nm = p[1]
                        if nm == 'BOOT':
                            boots.append(t)
                            if len(boots) >= 2 and reboot_host is None: reboot_host = t
                        elif nm == 'K' and K_host is None: K_host = t
                        elif nm == 'R': R_host = t
                        elif nm == 'END': end_info = dict(kv.split('=') for kv in p[3:] if '=' in kv)
            elif s is fsock:
                while True:
                    try: d, _ = fsock.recvfrom(70000)
                    except BlockingIOError: break
                    t = time.monotonic_ns()
                    if len(d) < HDR.size: continue
                    m, fl, rd, sq, tc, trs, trr, tsd, st, _p = HDR.unpack_from(d)
                    if m != 0x504b5431: continue
                    fcsv.write(f'{t},{fl},{rd},{sq},{tc},{trs},{trr},{tsd},{st},{len(d)},{ep}\n'); rows += 1
                    if tsd - tc > 210_000_000: stale_sent += 1
                    if fl == 1 and rd == rid and first is None: first = (t, tc, trs, trr, tsd, st)
        # end decision
        if K_host is None and now - t_start > 15_000_000_000:
            abort = 'boot_fail'; break
        if K_host is not None:
            rplan = K_host + d_ns
            if first is not None and (end_info is not None or now >= rplan + 3_900_000_000) and now >= rplan + 3_300_000_000: break
            if now >= rplan + int(a.cap * 1e9): break
        if qp.poll() is not None and K_host is None and now - t_start > 3_000_000_000:
            abort = 'qemu_exit'; break
    t_end = time.monotonic_ns()
    qrc = qp.poll()
    if qrc is None:
        qp.kill()
        try: qp.wait(timeout=5)
        except Exception: pass
    for s in (con, lst):
        try: s.close()
        except Exception: pass
    if abort:
        fdrv.write(f'{ep} {t_end} ABORT {abort}\n'); fdrv.flush()
        if retry < 3: return run_episode(ep, retry + 1)
    # summary
    row = dict(cfg=a.cfg, fault=a.fault, rep=a.rep, ep=ep, rid=rid, d_ms=d_ms, boot_ok=int(K_host is not None), qemu_rc='' if qrc is None else qrc)
    ms = lambda x: f'{x / 1e6:.3f}'
    row['K_host_ns'] = K_host or ''; rplan = (K_host + d_ns) if K_host else None; row['Rplan_host_ns'] = rplan or ''
    row['first_frame'] = int(first is not None); row['frames'] = rows; row['stale_sent'] = stale_sent
    row['rebooted'] = int(reboot_host is not None)
    hb_t = [t for t, _ in hb_rx]
    row['hb_n'] = len(hb_t)
    if hb_t: row['boot_ms_first'] = ms(hb_t[0] - t_start)
    # reboot: last heartbeat of the old boot to first heartbeat of the new boot
    if reboot_host is not None:
        idx = None
        for i in range(1, len(hb_rx)):
            if hb_rx[i][1] < hb_rx[i - 1][1] - 100_000_000: idx = i; break
        if idx: row['reboot_outage_ms'] = ms(hb_rx[idx][0] - hb_rx[idx - 1][0])
        if first: row['reboot_to_frame_ms'] = ms(first[0] - reboot_host)
    t_img_g = t_img_h = None
    if first is not None:
        if first[2] != 0: t_img_g = (first[4] - first[2]) / 1e6; row['t_img_guest_ms'] = f'{t_img_g:.3f}'
        if rplan: t_img_h = (first[0] - rplan) / 1e6; row['t_img_host_ms'] = f'{t_img_h:.3f}'
        if t_img_g is not None: row['t_img_ms'] = f'{t_img_g:.3f}'; row['t_img_src'] = 'guest'
        elif t_img_h is not None: row['t_img_ms'] = f'{t_img_h:.3f}'; row['t_img_src'] = 'host'
        row['le2'] = int(float(row['t_img_ms']) <= 2000.0) if 't_img_ms' in row else 0
    else:
        row['t_img_ms'] = 'inf'; row['t_img_src'] = 'none'; row['le2'] = 0
    # heartbeat stall: largest gap after K-0.1 s (censored if there is no answer until the end)
    if K_host and hb_t:
        w0 = K_host - 100_000_000; pts = [t for t in hb_t if t >= w0]
        prev = max([t for t in hb_t if t < w0] or [w0]); mg = 0
        for t in pts: mg = max(mg, t - prev); prev = t
        cens = int(t_end - prev > 400_000_000)
        if cens: mg = max(mg, t_end - prev)
        row['hb_max_gap_ms'] = ms(mg); row['hb_censored'] = cens
    elif K_host: row['hb_max_gap_ms'] = ms(t_end - K_host); row['hb_censored'] = 1
    row['end_seen'] = int(end_info is not None)
    if end_info:
        row['view_end'] = end_info.get('view', ''); row['sup_adv'] = end_info.get('supadv', '')
        for k in ('restarts_cam', 'restarts_view', 'reload_ok', 'reload_fail', 'first_detect_ms'): row[k] = end_info.get(k, '')
    txt = '\n'.join(t for _, t in con_lines)
    row['oops'] = int('Oops:' in txt or 'BUG:' in txt); row['panic'] = int('Kernel panic' in txt); row['softlockup'] = int('soft lockup' in txt)
    row['hung'] = int('blocked for more than' in txt); row['hardlock'] = int('Hard LOCKUP' in txt or 'hard LOCKUP' in txt); row['wdt'] = int('watchdog' in txt.lower() and 'i6300' in txt.lower())
    row['observe_s'] = f'{(t_end - (K_host or t_start)) / 1e9:.2f}'
    open(fep, 'a').write(','.join(str(row.get(c, '')) for c in EPCOLS) + '\n')
    for f in (fcsv, fdrv, fcon): f.flush()
    return row

for ep in range(a.start, a.n):
    r = run_episode(ep)
    print(f"{tag} ep={ep} d={r['d_ms']} T_img={r['t_img_ms']} ({r['t_img_src']}) reboot={r['rebooted']} hbgap={r.get('hb_max_gap_ms')} view={r.get('view_end')}", flush=True)
