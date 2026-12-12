#!/usr/bin/env python3
"""Software renderer prototype for the KAIDO TEST COURSE sections (see race_start.md section 9).
Reads game/ at run time. Camera: OpenGL-style, world Y up, yaw 0 looks along -Z, +X is right.
  python -I native/tools/course_render.py OUT.png --cam X Y Z YAW_DEG PITCH_DEG FOCAL_PX [--ref ORACLE.ppm] [--sections 14222-14233]
"""
import argparse, math, os, struct, sys
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_course as C   # noqa: E402

W, H = 640, 448
ALPHA_TEST = False
TRACED_COL = False          # traced GS vertex colour = byte / 2 (race_start.md 10.4); the old guess used byte x 1


def load_textures(game='game'):
    d = C.load_entry(14191, game)
    t0 = C.decode_pics(d, 0x40, 0x4B1D0) + C.decode_pics(d, 0x4B1D0, 0x91D60)
    d2 = C.load_entry(14192, game)
    t1 = C.decode_pics(d2, 0x50, 0x368E0)
    return [(w, h, np.frombuffer(b, np.uint8).reshape(h, w, 4)) for w, h, b in t0 + t1]


def triangles(sections, tex_of_type, sec_ids=None, tex_of_obj=None):
    """-> arrays P(n,3,3) UV(n,3,2) COL(n,3,3) TEX(n).  tex_of_obj(section_toc, object_index) -> texture index or None (traced, race_start.md 10)."""
    P, UV, CO, TX = [], [], [], []
    for si, sec in enumerate(sections):
        descs, objs = sec
        for oi, (dsc, o) in enumerate(zip(descs, objs)):
            tx = tex_of_type(dsc[0], dsc[1])
            if tex_of_obj is not None:
                t2 = tex_of_obj(sec_ids[si], oi)
                tx = -2 if t2 is None else t2         # -2: object not in the traced frame (not drawn there)
            for b in o['batches']:
                pos, uv, col = b['pos'], b['uv'], b['col']
                notex = len(uv) != len(pos)          # a few batches have no UV slot: flat vertex colour
                if notex:
                    uv = [(0, 0)] * len(pos)
                k = 0
                for i in range(2, len(pos)):
                    if col[i][3] & 1:
                        k = 0
                        continue          # ADC set: no triangle ends here
                    tri = (i - 2, i - 1, i) if k % 2 == 0 else (i - 1, i - 2, i)   # strip parity keeps the winding
                    k += 1
                    p = [pos[k] for k in tri]
                    P.append(p); UV.append([(uv[k][0] / 4096.0, uv[k][1] / 4096.0) for k in tri])
                    CO.append([tuple(col[k][:3]) for k in tri]); TX.append(-1 if notex else tx)
    return (np.array(P, np.float32), np.array(UV, np.float32), np.array(CO, np.float32) / (256.0 if TRACED_COL else 128.0), np.array(TX))


def cam_basis(yaw, pitch):
    y, p = math.radians(yaw), math.radians(pitch)
    f = np.array([math.sin(y) * math.cos(p), math.sin(p), -math.cos(y) * math.cos(p)])
    r = np.cross(f, [0, 1, 0]); r /= np.linalg.norm(r)
    u = np.cross(r, f)
    return f, r, u


def clip_near(P, UV, CO, TX, M, near):
    """Clip triangles against clip.w > near (VU1 matrix M); attributes interpolate linearly in object space."""
    Pn = np.concatenate([P, np.ones(P.shape[:2] + (1,), np.float32)], axis=2).astype(np.float64)
    wv = Pn @ M[:, 3]
    inside = wv > near
    full = inside.all(axis=1); part = inside.any(axis=1) & ~full
    outP, outU, outC, outT = [P[full]], [UV[full]], [CO[full]], [TX[full]]
    nP, nU, nC, nT = [], [], [], []
    for t in np.nonzero(part)[0]:
        poly = []
        for i in range(3):
            j = (i + 1) % 3
            a, b = wv[t, i], wv[t, j]
            if a > near: poly.append((P[t, i], UV[t, i], CO[t, i]))
            if (a > near) != (b > near):
                f = (near - a) / (b - a)
                poly.append((P[t, i] + f * (P[t, j] - P[t, i]), UV[t, i] + f * (UV[t, j] - UV[t, i]), CO[t, i] + f * (CO[t, j] - CO[t, i])))
        for i in range(1, len(poly) - 1):
            for v in (poly[0], poly[i], poly[i + 1]):
                pass
            nP.append([poly[0][0], poly[i][0], poly[i + 1][0]]); nU.append([poly[0][1], poly[i][1], poly[i + 1][1]])
            nC.append([poly[0][2], poly[i][2], poly[i + 1][2]]); nT.append(TX[t])
    if nP:
        outP.append(np.array(nP, np.float32)); outU.append(np.array(nU, np.float32)); outC.append(np.array(nC, np.float32)); outT.append(np.array(nT))
    return np.concatenate(outP), np.concatenate(outU), np.concatenate(outC), np.concatenate(outT)


FOG_COL = (192.0, 216.0, 230.0)       # FOGCOL 0xe6d8c0 (BGR) of every course / sky object (trace-derived, race_start.md 11)
FOG_A, FOG_B = 433.35, -0.2288        # F = clamp(A + B * w, 0, 255); least-squares fit on 10k traced vertices (mean err 2.5, not exact, 11.3)


def sample(ta, tw, th, u, v, clamp=False):
    """GS bilinear (TEX1 MMAG/MMIN = linear, no mipmaps): 4 texel average with wrap (or clamp) addressing, texel centres at +0.5."""
    fu, fv = u * tw - 0.5, v * th - 0.5
    x0, y0 = np.floor(fu).astype(int), np.floor(fv).astype(int)
    ax, ay = (fu - x0)[..., None], (fv - y0)[..., None]
    def g(yy, xx):
        if clamp: return ta[np.clip(yy, 0, th - 1), np.clip(xx, 0, tw - 1)].astype(np.float32)
        return ta[yy % th, xx % tw].astype(np.float32)
    return (g(y0, x0) * (1 - ax) * (1 - ay) + g(y0, x0 + 1) * ax * (1 - ay) + g(y0 + 1, x0) * (1 - ax) * ay + g(y0 + 1, x0 + 1) * ax * ay)


def render(tri, texs, cam, w=W, h=H, use_tex=True, cull=0, img0=None, zb0=None, ztest=True, fog=False, clamp=False, bilinear=True):
    P, UV, CO, TX = tri
    img = img0 if img0 is not None else np.zeros((h, w, 3), np.float32)
    if img0 is None: img[:] = (150, 175, 210)
    zb = zb0 if zb0 is not None else np.full((h, w), 1e9, np.float32)
    near = 0.5
    if isinstance(cam, dict):          # traced VU1 matrix: vf01..vf04 (4x4, rows = vf), screen = X/W - (2048 - w/2, 2048 - h/2)
        M = np.array(cam['mvp'], np.float64)
        P, UV, CO, TX = clip_near(P, UV, CO, TX, M, near)
        clip = np.concatenate([P, np.ones(P.shape[:2] + (1,), np.float32)], axis=2).astype(np.float64) @ M
        cz = clip[..., 3].astype(np.float32)
        ok = (cz > near * 0.99).all(axis=1)
        den_ = np.maximum(clip[..., 3], near)
        k = cam.get('k', 1.0)
        sx = (w / 2 + k * (clip[..., 0] / den_ - 2048)).astype(np.float32); sy = (h / 2 + k * (clip[..., 1] / den_ - 2048) + cam.get('oy', 0.5)).astype(np.float32)
    else:
        x, y, z, yaw, pitch, foc = cam
        f, r, u = cam_basis(yaw, pitch)
        rel = P - np.array([x, y, z], np.float32)
        cx, cy, cz = rel @ r, rel @ u, rel @ f
        ok = (cz > near).all(axis=1)
        sx = w / 2 + foc * cx / np.maximum(cz, near); sy = h / 2 - foc * cy / np.maximum(cz, near)
    idx = np.nonzero(ok)[0]
    # far-to-near painter order is not needed with a z buffer; keep python loop short
    for t in idx:
        if TX[t] == -2:
            continue
        ate = TX[t] >= 1000                       # +1000 = TEST.ATE set (alpha cut-out, 0x5040d); road / ground textures carry no usable alpha
        xs, ys, zs = sx[t], sy[t], cz[t]
        x0, x1 = max(int(xs.min()), 0), min(int(xs.max()) + 1, w - 1)
        y0, y1 = max(int(ys.min()), 0), min(int(ys.max()) + 1, h - 1)
        if x0 > x1 or y0 > y1 or (x1 - x0) * (y1 - y0) > 400000:
            continue
        den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
        if abs(den) < 1e-6 or (cull and den * cull < 0):
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        l0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
        l1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
        l2 = 1 - l0 - l1
        m = (l0 >= 0) & (l1 >= 0) & (l2 >= 0)
        if not m.any():
            continue
        # perspective-correct
        iz = np.array([1 / zs[0], 1 / zs[1], 1 / zs[2]])
        q0, q1, q2 = l0 * iz[0], l1 * iz[1], l2 * iz[2]
        qs = q0 + q1 + q2
        zz = 1 / qs
        if ztest: m &= zz < zb[y0:y1 + 1, x0:x1 + 1]
        if not m.any():
            continue
        b0, b1, b2 = q0 / qs, q1 / qs, q2 / qs
        col = (b0[..., None] * CO[t, 0] + b1[..., None] * CO[t, 1] + b2[..., None] * CO[t, 2]) * 128
        col = np.clip(col, 0, 255)
        if use_tex and 0 <= TX[t] % 1000 < len(texs) and TX[t] >= 0:
            tw, th, ta = texs[TX[t] % 1000]
            u_ = b0 * UV[t, 0, 0] + b1 * UV[t, 1, 0] + b2 * UV[t, 2, 0]
            v_ = b0 * UV[t, 0, 1] + b1 * UV[t, 1, 1] + b2 * UV[t, 2, 1]
            if bilinear: tcA = sample(ta, tw, th, u_, v_, clamp)
            else: tcA = ta[(np.floor(v_ * th).astype(int)) % th, (np.floor(u_ * tw).astype(int)) % tw]
            tc = tcA[..., :3]
            col = np.clip(tc * col / 128.0, 0, 255)
            if ALPHA_TEST and ate:
                m &= tcA[..., 3] > 128                 # TEST ATE=1 ATST=GREATER AREF=0x40 (0x5040d), alpha 0x80 = 1.0
        if fog:                                            # GS FOG: C = F*C + (1-F)*FOGCOL, F from the VU program (fit of w)
            F = np.clip(FOG_A + FOG_B * zz, 0, 255)[..., None] / 255.0
            col = col * F + np.array(FOG_COL, np.float32) * (1 - F)
        sub = img[y0:y1 + 1, x0:x1 + 1]
        sub[m] = col[m]
        if ztest: zb[y0:y1 + 1, x0:x1 + 1][m] = zz[m]
    return img.astype(np.uint8), zb


def sky_triangles(skytex, chunk='c2', game='game'):
    """Sky / mountain / hill objects = TOC 14191 chunk 2 (sub-entry 2: 6 chains) and chunk 3 (1 chain), same VIF1 batch format as the sections.
    Drawn by the same VU1 program (PC 0x8C0) with the course matrix but WITHOUT the camera translation (VF04 = (0, 0, 32502.25, 0)): the objects are
    centred on the camera.  Returns (tri, mvp)."""
    d = C.load_entry(14191, game)
    tmap = {}
    for kv in skytex.split(','):
        k, v = kv.split('='); tmap[k] = int(v)
    secs, ids = [], []
    for name, (a, b) in ((chunk, {'c2': (0x91D60, 0x96D30), 'c3': (0x96D30, 0x98B60)}[chunk]),):
        c = d[a:b]
        objs, descs = [], []
        for s_, e_ in C.find_chains(c):
            objs.append(dict(batches=C.decode_chain2(c, s_, e_))); descs.append((0, 0, 0, 0))
        secs.append((descs, objs)); ids.append(name)
    tri = triangles(secs, lambda t, k: t, ids, lambda sec, oi: tmap.get('%s:%d' % (sec, oi)))
    return tri


def main(a=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--cam', nargs=6, type=float, default=[0] * 6)
    ap.add_argument('--sections', default='14222-14233')
    ap.add_argument('--ref')
    ap.add_argument('--notex', action='store_true')
    ap.add_argument('--cull', type=int, default=0)
    ap.add_argument('--traced', help='JSON {mvp: 4 rows of vf01..vf04, objtex: {"toc:obj": texture index}} (race_start.md section 10)')
    ap.add_argument('--sky', action='store_true', help='draw the sky / mountain / hill objects of 14191 chunks 2,3 with the camera-relative matrix (race_start.md 11)')
    ap.add_argument('--skytex', default='c2:2=48,c2:3=47,c2:4=1051,c3:0=1024', help='chunk:chain=texture index (47..50 sky 256x256, 51 mountains 256x64, 52 64x64)')
    ap.add_argument('--fog', action='store_true')
    ns = ap.parse_args(a)
    ids = []
    for part in ns.sections.split(','):            # e.g. 14222-14233,14193-14194
        lo, hi = [int(v) for v in part.split('-')]
        ids += list(range(lo, hi + 1))
    secs = [C.load_section(i) for i in ids]
    texs = load_textures()
    cam = ns.cam
    if ns.traced:
        import json
        global ALPHA_TEST
        tj = json.load(open(ns.traced)); ALPHA_TEST = True; globals()['TRACED_COL'] = True
        cam = {'mvp': tj['mvp'], 'k': 1.0}
        ot = tj['objtex']
        tri = triangles(secs, lambda t, k: t, ids, lambda sec, oi: ot.get('%d:%d' % (sec, oi)))
    else:
        tri = triangles(secs, lambda t, k: t)          # type -> texture index GUESS
    img0 = zb0 = None
    if ns.sky:
        stri = sky_triangles(ns.skytex, 'c2')
        sc = dict(cam); sc['mvp'] = [list(r) for r in cam['mvp'][:3]] + [[0.0, 0.0, 32502.252, 0.0]]
        img0, _ = render(stri, texs, sc, use_tex=not ns.notex, ztest=False, clamp=True)
        img0 = img0.astype(np.float32)
    if ns.sky:                                     # hills (c3) are world-space objects drawn with the course matrix (race_start.md 11.2)
        h_ = sky_triangles(ns.skytex, 'c3')
        tri = tuple(np.concatenate([a_, b_]) for a_, b_ in zip(tri, h_))
    img, _ = render(tri, texs, cam, use_tex=not ns.notex, cull=ns.cull, img0=img0, fog=ns.fog)
    from PIL import Image
    im = Image.fromarray(img)
    if ns.ref:
        ref = Image.open(ns.ref).convert('RGB').resize((W, H))
        both = Image.blend(ref, im, 0.5)
        sb = Image.new('RGB', (W * 3, H)); sb.paste(ref, (0, 0)); sb.paste(im, (W, 0)); sb.paste(both, (2 * W, 0))
        sb.save(ns.out)
    else:
        im.save(ns.out)


if __name__ == '__main__':
    main()
