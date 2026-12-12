#!/usr/bin/env python3
"""Match GS textures (PS2X_TRACE_GS_DUMPTEX raw VRAM dumps) used by course batches with TIM2 pictures of game entries 14191 / 14192.
  python -I native/tools/race_tex_match.py WALK.json GS_TEX_DIR OUT.json     (repo root, game/ present)"""
import glob, json, os, re, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_course as C
import compose_load as L

def pics():
    out = []   # (name, w, h, psm, index array)
    d = C.load_entry(14191)
    base = 0
    for a, b in ((0x40, 0x4B1D0), (0x4B1D0, 0x91D60)):
        t, p = C.tim2_pics(d, a, b)
        for i, x in enumerate(p):
            out.append(('14191:%d' % (base + i), x, t))
        base += len(p)
    d2 = C.load_entry(14192)
    t, p = C.tim2_pics(d2, 0x50, 0x368E0)
    for i, x in enumerate(p):
        out.append(('14192:%d' % i, x, t))
    res = []
    for n, x, t in out:
        w, h, off = x['width'], x['height'], x['offset'] + x['hdr_size']
        raw = np.frombuffer(t, np.uint8, count=(w * h if x['img_type'] == 5 else w * h // 2), offset=off)
        if x['img_type'] == 5: idx = raw.reshape(h, w)
        else:
            nb = np.empty(w * h, np.uint8); nb[0::2] = raw & 15; nb[1::2] = raw >> 4; idx = nb.reshape(h, w)
        res.append((n, w, h, x['img_type'], idx))
    return res

def main():
    walk, gsdir, out = sys.argv[1:4]
    P = pics()
    B = json.load(open(walk))
    def tex0(v): return dict(tbp0=v & 0x3fff, tbw=(v >> 14) & 63, psm=(v >> 20) & 63, tw=1 << ((v >> 26) & 15), th=1 << ((v >> 30) & 15), cbp=(v >> 37) & 0x3fff)
    seen = {}
    for b in B:
        if not b['mat'] or not b['match']: continue
        for v in b['mat'].get('TEX0', [])[-1:]:
            t = tex0(v); seen[(t['tbp0'], t['psm'], t['tbw'], t['tw'], t['th'])] = t
    ans = {}
    for key in sorted(seen):
        tbp0, psm, tbw, tw, th = key
        fs = glob.glob(os.path.join(gsdir, 'vram_tbp%d_psm%d_*_tex.bin' % (tbp0, psm)))
        if not fs: ans[str(key)] = None; continue
        vr = np.frombuffer(open(fs[0], 'rb').read(), np.uint8)
        best = (0, None)
        ys, xs = np.mgrid[0:th, 0:tw]
        if psm == 20:
            a = L.a_t4(0, tbw, xs, ys); nib = (vr[a >> 1] >> ((a & 1) * 4)) & 15; img = nib
        else:
            a = L.a_t8(0, tbw, xs, ys); img = vr[a]
        for n, w, h, it, idx in P:
            if (it == 4) != (psm == 20): continue
            ww, hh = min(w, tw), min(h, th)
            if ww < 16 or hh < 8: continue
            sc = float((img[:hh, :ww] == idx[:hh, :ww]).mean())
            if sc > best[0]: best = (sc, n, w, h)
        ans[str(key)] = best
        print(key, best)
    json.dump(ans, open(out, 'w'))

main()
