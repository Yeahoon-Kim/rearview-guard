#!/usr/bin/env python3
"""Rearview Guard host viewer: receives the video/warning/state/event packets the QNX target sends (UDP 7830) and
  * serves a one-page "dashboard display" on http://localhost:7831  (live picture, red CAMERA FAULT banner, 2.0 s timer, event log)
  * optionally records every packet to a CSV for the analysis scripts (--csv).
The host side is only a display + recorder. Frame validity is re-checked here independently of the QNX code: every frame is compared
with the exact synthetic image for its sequence number (a black / damaged / frozen-wrong frame fails 'pix_ok').
Usage: viewer.py [--udp-port 7830] [--http-port 7831 | 0 = no web page] [--csv out.csv] [--text] [--seconds N]"""
import argparse, collections, json, signal, socket, struct, sys, threading, time, zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HDR = struct.Struct('<4I4q4I')       # magic kind rid seq t_cap t_rsent t_rrecv t_send flags reason aux pad
PMAGIC = 0x52475031
W, H = 256, 192
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from scene import expected_scene
K_FRAME, K_WARN, K_STATE, K_EVENT = 1, 2, 3, 4
REASON = {1: 'no camera data (driver dead or blocked)', 2: 'camera frames stale / frozen', 3: 'camera frames invalid (black or corrupt)'}

_bg = [bytes((40 + (x * 60) // W + (y * 40) // H) & 255 for x in range(W)) for y in range(H)]
_bars = bytes(120 if (x // 16) & 1 else 0 for x in range(W))
def expected(seq):
    """exact synthetic frame produced by cam_drv for this sequence number"""
    bx, by = (seq * 4) % (W - 40), 76 + (seq // 3) % 40
    rows = []
    for y in range(H):
        r = bytearray(_bg[y])
        if by <= y < by + 40: r[bx:bx + 40] = b'\xf0' * 40
        if y > H - 20: r = bytearray(b if m else o for o, b, m in zip(r, _bars, _bars))   # bars: 120 where (x/16)&1 else keep
        rows.append(bytes(r))
    return b''.join(rows)

def png_gray(pix, w=W, h=H):
    raw = b''.join(b'\x00' + pix[y * w:(y + 1) * w] for y in range(h))
    def chunk(t, d): c = struct.pack('>I', len(d)) + t + d; return c + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw, 1)) + chunk(b'IEND', b'')

class State:
    def __init__(self):
        self.lock = threading.Lock(); self.events = collections.deque(maxlen=14)
        self.frame = None; self.frame_t = 0.0; self.frame_seq = 0; self.warn_t = 0.0; self.warn_reason = 0
        self.engaged = False; self.eng_t = 0.0; self.first_ms = None; self.state_t = 0.0; self.rid = 0
    def event(self, txt): self.events.append(time.strftime('%H:%M:%S ') + txt)
S = State()

def page():
    return """<!doctype html><meta charset=utf-8><title>Rearview Guard - display</title>
<style>body{background:#111;color:#ddd;font:15px system-ui,sans-serif;margin:0;padding:16px}
#box{position:relative;width:512px;height:384px;background:#000;border:3px solid #444}
#box img{width:512px;height:384px;image-rendering:pixelated;display:block}
#banner{position:absolute;inset:0;display:none;background:rgba(160,0,0,.92);color:#fff;font-size:30px;font-weight:700;text-align:center;padding-top:120px}
#banner small{display:block;font-size:15px;font-weight:400;margin-top:12px}
#stby{position:absolute;inset:0;display:none;color:#888;font-size:24px;text-align:center;padding-top:160px}
#t{font-size:22px;margin:10px 0}.ok{color:#4c4}.bad{color:#f55}pre{background:#000;padding:8px;width:496px;font-size:12px;min-height:150px;overflow:hidden}</style>
<h2>Rearview Guard - rear display (host viewer)</h2>
<div id=box><img id=im><div id=stby>STANDBY<br>gear not in R</div><div id=banner></div></div>
<div id=t></div><pre id=ev></pre>
<script>
let last=-1;
async function tick(){try{const s=await (await fetch('/state')).json();
 const b=document.getElementById('banner'),st=document.getElementById('stby'),im=document.getElementById('im');
 b.style.display=s.fault?'block':'none'; if(s.fault)b.innerHTML='CAMERA FAULT<small>'+s.fault+'</small>';
 st.style.display=s.mode=='standby'?'block':'none'; im.style.visibility=(s.mode=='live')?'visible':'hidden';
 if(s.mode=='live'&&s.seq!=last){last=s.seq;im.src='/frame.png?'+s.seq}
 const t=document.getElementById('t'); t.innerHTML=s.timer; document.getElementById('ev').textContent=s.events.join('\\n');
}catch(e){} setTimeout(tick,80)} tick();
</script>"""

def view_state():
    now = time.monotonic()
    with S.lock:
        mode, fault, timer = 'standby', '', 'gear: not R'
        if S.engaged:
            fresh_frame = S.frame is not None and now - S.frame_t < 0.30 and S.frame_t >= S.warn_t
            if fresh_frame: mode = 'live'
            elif now - S.warn_t < 0.60 and S.warn_t > 0: mode, fault = 'fault', REASON.get(S.warn_reason, 'camera fault')
            elif S.first_ms is None and now - S.eng_t < 0.35: mode = 'wait'
            else: mode, fault = 'fault', 'no video from rear_view'
            if S.first_ms is not None:
                cls = 'ok' if S.first_ms <= 2000 else 'bad'
                timer = f'gear R | time to first image <span class={cls}>{S.first_ms:.0f} ms</span> (limit 2000 ms, host clock)'
            else:
                el = (now - S.eng_t) * 1000; timer = f'gear R | waiting for first image {el:.0f} ms' + (' <span class=bad>&gt; 2000 ms</span>' if el > 2000 else '')
        return dict(mode=mode, fault=fault, timer=timer, seq=S.frame_seq, events=list(S.events))

class Web(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        if self.path.startswith('/state'): body, ct = json.dumps(view_state()).encode(), 'application/json'
        elif self.path.startswith('/frame.png'):
            with S.lock: pix = S.frame
            body, ct = png_gray(pix if pix else bytes(W * H)), 'image/png'
        else: body, ct = page().encode(), 'text/html; charset=utf-8'
        self.send_response(200); self.send_header('Content-Type', ct); self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body)

def main():
    ap = argparse.ArgumentParser(); ap.add_argument('--udp-port', type=int, default=7830); ap.add_argument('--http-port', type=int, default=7831)
    ap.add_argument('--csv'); ap.add_argument('--text', action='store_true', help='print events and state changes'); ap.add_argument('--seconds', type=float, default=0)
    ap.add_argument('--video', action='store_true', help='camera source is a video file (RG_CAM=raw:...): only check that frames are not uniform')
    a = ap.parse_args()
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 8 << 20)
    s.bind(('0.0.0.0', a.udp_port)); s.settimeout(0.3)
    if a.http_port:
        srv = ThreadingHTTPServer(('0.0.0.0', a.http_port), Web); threading.Thread(target=srv.serve_forever, daemon=True).start()
        print(f'viewer: http://localhost:{a.http_port}  (UDP {a.udp_port})', flush=True)
    f = None
    if a.csv:
        f = open(a.csv, 'w'); f.write('host_ns,kind,flags,rid,seq,t_cap,t_rsent,t_rrecv,t_send,reason,aux,pix_ok\n')
    stop = []
    for sg in (signal.SIGTERM, signal.SIGINT): signal.signal(sg, lambda *_: stop.append(1))
    t_end = time.monotonic() + a.seconds if a.seconds else None
    last_mode = None
    while not stop and (t_end is None or time.monotonic() < t_end):
        try: d, _ = s.recvfrom(70000)
        except socket.timeout:
            d = None
        if d is not None and len(d) >= HDR.size:
            hn = time.monotonic_ns(); now = hn / 1e9
            m, kind, rid, seq, tc, trs, trr, tsd, fl, rs, aux, _p = HDR.unpack_from(d)
            if m == PMAGIC:
                pok = ''
                with S.lock:
                    if kind == K_FRAME:
                        pix = d[HDR.size:]
                        ok = len(pix) == W * H and (pix == expected(seq) or pix == expected_scene(seq) or (a.video and max(pix) - min(pix) >= 8)); pok = int(ok)
                        S.frame, S.frame_t, S.frame_seq, S.rid = pix, now, seq, rid
                        if S.engaged and S.first_ms is None: S.first_ms = (now - S.eng_t) * 1000
                    elif kind == K_WARN:
                        S.warn_t, S.warn_reason = now, rs
                    elif kind == K_STATE:
                        S.state_t = now
                        if aux and not S.engaged: S.engaged, S.eng_t, S.first_ms = True, now, None; S.event(f'gear R (rid {rid})')
                        if not aux and S.engaged: S.engaged, S.frame = False, None; S.event('gear left R')
                    elif kind == K_EVENT: S.event(d[HDR.size:].decode('utf-8', 'replace'))
                if kind == K_EVENT and a.text: print('EVENT', d[HDR.size:].decode('utf-8', 'replace'), flush=True)
                if f: f.write(f'{hn},{kind},{fl},{rid},{seq},{tc},{trs},{trr},{tsd},{rs},{aux},{pok}\n')
        if a.text:
            v = view_state(); key = (v['mode'], v['fault'])
            if key != last_mode: print('DISPLAY', v['mode'].upper(), v['fault'], flush=True); last_mode = key
    if f: f.close()
main()
