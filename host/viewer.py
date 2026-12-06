#!/usr/bin/env python3
"""Rearview Guard host viewer: receives the video/warning/state/event packets the QNX target sends (UDP 7830) and
  * serves a one-page "dashboard display" on http://localhost:7831  (live picture, red CAMERA FAULT banner, 2.0 s timer, event log)
  * optionally records every packet to a CSV for the analysis scripts (--csv).
  * optional AI distance (RG_AI): draws the overlay rear_view attached to each frame (nearest obstacle box, distance with a colour band,
    or "거리 정보 없음 / NO DISTANCE") and shows the last 8-byte CAN-format distance message (copies from dist_tx, kind 5).
    The distance is hidden here too once the frame it is about is older than 500 ms (QNX age at send + host time since arrival).
  * optional depth distance (RG_DEPTH): a second overlay record (depth, age limit 800 ms) follows the AI record; the band shows the nearest
    obstacle of the two (each source's age re-checked here, a stale one dropped on its own), "WALL"/"OBSTACLE" for depth, the class name for
    detection, magenta for a person or animal; a line under it shows both sources separately.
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
K_FRAME, K_WARN, K_STATE, K_EVENT, K_CAN = 1, 2, 3, 4, 5
AI = struct.Struct('<6I4h2q2I')      # ai_ovl_t: magic state cls dist_cm ai_seq score_pm x1 y1 x2 y2 ai_t_cap ai_t_done n_det infer_us
AIMAGIC = 0x41494431
DEPTHMAGIC = 0x44455031
DCLS = {0xF0: 'OBSTACLE', 0xF1: 'WALL'}
AI_STALE, DEPTH_STALE = 0.5, 0.8
def vru(cls): return cls == 0 or 14 <= cls <= 23          # COCO person, bird .. giraffe
AI_OFF, AI_NODIST, AI_CLEAR, AI_OBST = 0, 1, 2, 3
COCO = ('person bicycle car motorcycle airplane bus train truck boat traffic_light fire_hydrant stop_sign parking_meter bench bird cat dog horse sheep cow '
        'elephant bear zebra giraffe backpack umbrella handbag tie suitcase frisbee skis snowboard sports_ball kite baseball_bat baseball_glove skateboard '
        'surfboard tennis_racket bottle wine_glass cup fork knife spoon bowl banana apple sandwich orange broccoli carrot hot_dog pizza donut cake chair couch '
        'potted_plant bed dining_table toilet tv laptop mouse remote keyboard cell_phone microwave oven toaster sink refrigerator book clock vase scissors '
        'teddy_bear hair_drier toothbrush').split()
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
        self.ai = None; self.ai_age0 = 0.0; self.can = None; self.can_t = 0.0; self.dep = None; self.dep_age0 = 0.0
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
#bbox{position:absolute;display:none;border:3px solid #fff;box-sizing:border-box}
#dist{width:512px;padding:8px 3px;font-size:22px;font-weight:700;text-align:center;display:none;margin-top:4px;border-radius:3px}
#src{font:13px monospace;color:#bbc;margin-top:3px}
#can{font:12px monospace;color:#9ab;margin-top:4px}
#t{font-size:22px;margin:10px 0}.ok{color:#4c4}.bad{color:#f55}pre{background:#000;padding:8px;width:496px;font-size:12px;min-height:150px;overflow:hidden}</style>
<h2>Rearview Guard - rear display (host viewer)</h2>
<div id=box><img id=im><div id=bbox></div><div id=stby>STANDBY<br>gear not in R</div><div id=banner></div></div>
<div id=dist></div><div id=src></div><div id=can></div>
<div id=t></div><pre id=ev></pre>
<script>
let last=-1;
async function tick(){try{const s=await (await fetch('/state')).json();
 const b=document.getElementById('banner'),st=document.getElementById('stby'),im=document.getElementById('im');
 b.style.display=s.fault?'block':'none'; if(s.fault)b.innerHTML='CAMERA FAULT<small>'+s.fault+'</small>';
 st.style.display=s.mode=='standby'?'block':'none'; im.style.visibility=(s.mode=='live')?'visible':'hidden';
 if(s.mode=='live'&&s.seq!=last){last=s.seq;im.src='/frame.png?'+s.seq}
 const d=document.getElementById('dist'),bb=document.getElementById('bbox'),a=s.ai;
 d.style.display=(s.mode=='live'&&a)?'block':'none'; bb.style.display='none';
 if(s.mode=='live'&&a){d.style.background=a.bg;d.style.color=a.fg;d.textContent=a.text;
  if(a.box){bb.style.display='block';bb.style.borderColor=a.bg;bb.style.left=(a.box[0]*2)+'px';bb.style.top=(a.box[1]*2)+'px';bb.style.width=((a.box[2]-a.box[0])*2)+'px';bb.style.height=((a.box[3]-a.box[1])*2)+'px';}}
 document.getElementById('can').textContent=s.can||''; document.getElementById('src').textContent=(s.mode=='live'&&s.src)?s.src:'';
 bb.style.borderWidth=(a&&a.vru)?'6px':'3px';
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
        ai = None; src = ''
        since = now - S.frame_t
        def eff(rec, age0, lim):                         # one source's state now: None (not configured), 1 no distance, 2 clear, 3 obstacle
            if rec is None or rec[1] == AI_OFF: return None
            return rec[1] if rec[1] in (AI_CLEAR, AI_OBST) and age0 + since <= lim else AI_NODIST
        if mode == 'live':
            de, pe = eff(S.ai, S.ai_age0, AI_STALE), eff(S.dep, S.dep_age0, DEPTH_STALE)
            best = None
            if de == AI_OBST: best = ('det', S.ai)
            if pe == AI_OBST and (best is None or S.dep[3] < best[1][3]): best = ('dep', S.dep)
            isvru = de == AI_OBST and vru(S.ai[2])
            if best:
                kind, r = best; dcm = r[3]
                name = DCLS.get(r[2], 'OBSTACLE') if kind == 'dep' else (COCO[r[2]] if r[2] < 80 else '?')
                bg = '#c2c' if isvru else '#d22' if dcm < 100 else '#e90' if dcm < 200 else '#2a4'
                tag = 'CHECK BEHIND' if isvru else ('depth, camera only' if kind == 'dep' else 'AI, camera only, assistive')
                ai = dict(text=f'{name}  {dcm / 100:.1f} m  ({tag})', bg=bg, fg='#fff', box=r[6:10], vru=isvru)
            elif de is None and pe is None: ai = None
            elif de in (None, AI_CLEAR) and pe in (None, AI_CLEAR): ai = dict(text='no obstacle detected (AI, camera only)', bg='#344', fg='#cdd', box=None, vru=False)
            else: ai = dict(text='거리 정보 없음 / NO DISTANCE', bg='#555', fg='#eee', box=None, vru=False)
            if de is not None and pe is not None:
                a = (f'{COCO[S.ai[2]] if S.ai[2] < 80 else "?"} {S.ai[3] / 100:.1f} m' if de == AI_OBST else 'clear' if de == AI_CLEAR else 'no distance')
                b = (f'{DCLS.get(S.dep[2], "OBSTACLE")} {S.dep[3] / 100:.1f} m' if pe == AI_OBST else 'clear' if pe == AI_CLEAR else '깊이 거리 없음 / no depth distance')
                src = f'detection: {a}  |  depth: {b}'
        can = ''
        if S.can is not None:
            b, via = S.can
            can = f"CAN 0x3A0 [{'virtual CAN' if via == 1 else 'UDP'}] " + ' '.join(f'{x:02X}' for x in b) + f'   ({now - S.can_t:.1f} s ago)'
        return dict(mode=mode, fault=fault, timer=timer, seq=S.frame_seq, events=list(S.events), ai=ai, src=src, can=can)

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
        f = open(a.csv, 'w'); f.write('host_ns,kind,flags,rid,seq,t_cap,t_rsent,t_rrecv,t_send,reason,aux,pix_ok,ai_state,ai_cls,ai_dist_cm,ai_seq,ai_t_cap,ai_t_done,can,d_state,d_cls,d_dist_cm,d_seq,d_t_cap,d_t_done,d_fit_pm\n')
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
                pok = ''; aicol = ',,,,,'; cancol = ''; dcol = ',,,,,,'
                with S.lock:
                    if kind == K_FRAME:
                        pix = d[HDR.size:HDR.size + W * H]; tail = d[HDR.size + W * H:]
                        if len(tail) >= AI.size:
                            ov = AI.unpack_from(tail)
                            if ov[0] == AIMAGIC:
                                S.ai = ov; S.ai_age0 = (tsd - ov[10]) / 1e9 if ov[10] else 9.9
                                aicol = f'{ov[1]},{ov[2]},{ov[3]},{ov[4]},{ov[10]},{ov[11]}'
                        else: S.ai = None
                        S.dep = None
                        if len(tail) >= 2 * AI.size:
                            dv = AI.unpack_from(tail, AI.size)
                            if dv[0] == DEPTHMAGIC:
                                S.dep = dv; S.dep_age0 = (tsd - dv[10]) / 1e9 if dv[10] else 9.9
                                dcol = f'{dv[1]},{dv[2]},{dv[3]},{dv[4]},{dv[10]},{dv[11]},{dv[5]}'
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
                    elif kind == K_CAN:
                        b = d[HDR.size:HDR.size + 8]; S.can, S.can_t = (b, fl), now; cancol = b.hex()
                if kind == K_EVENT and a.text: print('EVENT', d[HDR.size:].decode('utf-8', 'replace'), flush=True)
                if f: f.write(f'{hn},{kind},{fl},{rid},{seq},{tc},{trs},{trr},{tsd},{rs},{aux},{pok},{aicol},{cancol},{dcol}\n')
        if a.text:
            v = view_state(); key = (v['mode'], v['fault'])
            if key != last_mode: print('DISPLAY', v['mode'].upper(), v['fault'], flush=True); last_mode = key
    if f: f.close()
main()
