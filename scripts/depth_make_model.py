"""Make a fixed-input-size copy of the community ncnn DA-V2 Small model (exported at 518x518, 37x37 patches).

The .param has the 518 grid baked in (pos-embedding MemoryData 384x1370, Reshape 37x37, Interp 37/74/148/518).
This rewrites those numbers for a gh x gw patch grid (input (14*gh) x (14*gw)) and bicubic-resamples the
position embedding the way DINOv2/DA-V2 does at run time (F.interpolate bicubic, A=-0.75, align_corners=False,
scale_factor=(g+0.1)/37, interpolate_offset 0.1). Weights of every other layer are copied unchanged.
Usage: python3 -I depth_make_model.py <src_dir with dptv2_s.param/.bin> <out_dir> <gh> <gw>
Writes <out_dir>/dptv2_s_<14gh>x<14gw>.param/.bin (outside the repo: weights are not committed).
Rearview Guard uses gh=14, gw=25 (input 350x196), called by scripts/depth_put.sh. Same file as experiments/depth-qnx/make_model.py.
"""
import array, os, sys

src, out, gh, gw = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
M, DIM = 37, 384
H, W = 14 * gh, 14 * gw
lines = open(os.path.join(src, "dptv2_s.param")).read().splitlines()

def sub(line, old, new):
    assert old in line, (old, line); return line.replace(old, new)

new = []
for ln in lines:
    f = ln.split()
    if len(f) > 1 and f[1] == "/Cast_output_0": ln = sub(ln, "1=1370", f"1={1 + gh * gw}")
    elif f and f[0] == "Reshape" and "0=37 1=37 2=384" in ln: ln = sub(ln, "0=37 1=37", f"0={gw} 1={gh}")
    elif f and f[0] == "Interp":
        if f[1] == "/depth_head/refinenet4/Resize": ln = sub(ln, "3=37 4=37", f"3={gh} 4={gw}")
        elif f[1] == "/depth_head/refinenet3/Resize": ln = sub(ln, "3=74 4=74", f"3={2*gh} 4={2*gw}")
        elif f[1] == "/depth_head/refinenet2/Resize": ln = sub(ln, "3=148 4=148", f"3={4*gh} 4={4*gw}")
        elif f[1] in ("/depth_head/Resize", "/Resize_1"): ln = sub(ln, "3=518 4=518", f"3={H} 4={W}")
    new.append(ln)
assert sum(1 for a, b in zip(lines, new) if a != b) == 1 + 4 + 5, "unexpected param layout"

raw = open(os.path.join(src, "dptv2_s.bin"), "rb").read()
# MemoryData is the first layer with weights and stores raw float32 without a type tag: bytes [0, 384*1370*4).
n_old = DIM * (1 + M * M) * 4
pe = array.array("f"); pe.frombytes(raw[:n_old]); assert sys.byteorder == "little"

def cubic_w(t, A=-0.75):
    def c1(x): return ((A + 2) * x - (A + 3)) * x * x + 1
    def c2(x): return ((A * x - 5 * A) * x + 8 * A) * x - 4 * A
    return [c2(t + 1), c1(t), c1(1 - t), c2(2 - t)]

def taps(n_out):
    scale = (n_out + 0.1) / M  # DINOv2 interpolate_offset
    res = []
    for o in range(n_out):
        s = (o + 0.5) / scale - 0.5
        i0 = int(s // 1); t = s - i0
        res.append([(min(max(i0 - 1 + k, 0), M - 1), w) for k, w in enumerate(cubic_w(t))])
    return res

ty, tx = taps(gh), taps(gw)
outpe = array.array("f", pe[:DIM])  # cls token position embedding unchanged
for y in range(gh):
    for x in range(gw):
        acc = [0.0] * DIM
        for (sy, wy) in ty[y]:
            for (sx, wx) in tx[x]:
                w = wy * wx; base = DIM * (1 + sy * M + sx)
                for c in range(DIM): acc[c] += w * pe[base + c]
        outpe.extend(acc)
os.makedirs(out, exist_ok=True)
stem = os.path.join(out, f"dptv2_s_{H}x{W}")
open(stem + ".param", "w").write("\n".join(new) + "\n")
with open(stem + ".bin", "wb") as fo: fo.write(outpe.tobytes()); fo.write(raw[n_old:])
print(stem, H, W, "tokens", 1 + gh * gw)
