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
IDBUF = None                # debug: int array (h, w) receiving the TX value of the last triangle drawn per pixel
SKIPTYPES = ()              # descriptor types not drawn (study)
QUV = False                # quantise the sampled texel coordinate to 1/16 (GS 12.4 fixed point)
QUV_ROUND = 0.0
ZEPS = 0.0                 # relative depth tolerance of the depth test (race_start.md 19)
DBGTYPE = None             # texture-choice study: descriptor type whose pixels are recorded in DBGREC instead of drawn
DBGREC = None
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
    CO = np.array(CO, np.float32)
    if GSROUND:        # VU1: V = FTOI0(byte * (qw218 / 255) * qw54) with qw218 = 128 (race_start.md 16.2); out = V / 128 after the GS modulate scale
        CO = np.floor(CO * np.float32(128.0) * np.float32(0.00392156979)) / np.float32(128.0)
        return (np.array(P, np.float32), np.array(UV, np.float32), CO, np.array(TX))
    return (np.array(P, np.float32), np.array(UV, np.float32), CO / (256.0 if TRACED_COL else 128.0), np.array(TX))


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


SNAP16 = False                    # experiment: snap projected vertices down to 1/16 pixel
GSROUND = False                   # emulate the 8-bit truncations of VU1 FTOI0 / GS modulate >> 7 / fog >> 8
COL_BIAS = 0.0                    # experiment: constant subtracted from every drawn colour (GS / VU truncation emulation)


def vu_fog(w, near, far):
    """F byte of the VU1 program (PC 0x748 / 0x8D8 loops): F = min(k * (c - w), 255) with c = far, k = float32(255 / (far - near)) (VU data qw 32 .z / .w), FTOI4 (trunc),
    stored in the low 16 bits of the XYZF2 word, GS F = bits 4..11: F < 0 wraps (16-bit two's complement). Verified on 66157 / 66166 traced vertices (race_start.md 16.1)."""
    k = np.float32(255.0 / (far - near)); c = np.float32(far)
    f = np.minimum(k * (c - np.asarray(w, np.float32)), np.float32(255.0))
    v = np.trunc(f * 16).astype(np.int64) & 0xFFFF
    return ((v >> 4) & 0xFF).astype(np.float32)


def sample(ta, tw, th, u, v, clamp=False):
    """GS bilinear (TEX1 MMAG/MMIN = linear, no mipmaps): 4 texel average with wrap (or clamp) addressing, texel centres at +0.5."""
    fu, fv = u * tw - 0.5, v * th - 0.5
    x0, y0 = np.floor(fu).astype(int), np.floor(fv).astype(int)
    ax, ay = (fu - x0)[..., None], (fv - y0)[..., None]
    def g(yy, xx):
        if clamp == 'v': return ta[np.clip(yy, 0, th - 1), xx % tw].astype(np.float32)      # sky headers: WMS 3 (repeat U), WMT 2 (clamp V)
        if clamp: return ta[np.clip(yy, 0, th - 1), np.clip(xx, 0, tw - 1)].astype(np.float32)
        return ta[yy % th, xx % tw].astype(np.float32)
    return (g(y0, x0) * (1 - ax) * (1 - ay) + g(y0, x0 + 1) * ax * (1 - ay) + g(y0 + 1, x0) * (1 - ax) * ay + g(y0 + 1, x0 + 1) * ax * ay)


# ---- code / disc rules (race_start.md 13): type table of TOC 14192, start camera from the 14190 polyline ----
RULE_BASE = 10000                   # TX >= RULE_BASE: texture rule of descriptor type TX - RULE_BASE (legacy values stay picture indices)


def load_rules(game='game', no_ate_fix=False):
    """type -> dict(pic (rgba array), w, h, tw, th (TEX0 atlas size from the TIM2 picture header), ws/wt/minu/maxu/minv/maxv (CLAMP_1), ate, alpha, bank, block).
    Source: sub-part header table of TOC 14192 at 0x36DB0, 0xA0 bytes x 0x4B (race_start.md 12.1); the TIM2 TEX0 of the picture gives TW/TH of the atlas."""
    d1, d2 = C.load_entry(14191, game), C.load_entry(14192, game)
    _, pA = C.tim2_pics(d1, 0x40, 0x4B1D0)
    _, pC = C.tim2_pics(d2, 0x50, 0x368E0)
    texs = load_textures(game)
    pics = {0: (pA, 0), 3: (pC, 53)}
    out = {}
    for ty in range(0x4B):
        h = d2[0x36DB0 + 0xA0 * ty: 0x36DB0 + 0xA0 * (ty + 1)]
        bank, blk = h[0x45], struct.unpack_from('<H', h, 0x46)[0]
        if bank not in pics or blk >= len(pics[bank][0]):
            continue
        cl = struct.unpack_from('<Q', h, 0x58)[0]
        test = struct.unpack_from('<Q', h, 0x60)[0]
        alpha = struct.unpack_from('<Q', h, 0x50)[0]
        p = pics[bank][0][blk]
        tw, th, ta = texs[pics[bank][1] + blk]
        t0 = p['tex0']
        out[ty] = dict(pic=ta, w=tw, h=th, tw=1 << (t0 >> 26 & 15), th=1 << (t0 >> 30 & 15), ws=cl & 3, wt=cl >> 2 & 3,
                       minu=cl >> 4 & 0x3FF, maxu=cl >> 14 & 0x3FF, minv=cl >> 24 & 0x3FF, maxv=cl >> 34 & 0x3FF,
                       ate=bool(test & 1), atst=test >> 1 & 7, aref=test >> 4 & 0xFF, alpha=alpha & 0xFF, bank=bank, block=blk)
    return out


def _wrap(x, mode, size, mn, mx):
    """GS CLAMP_1 addressing of one integer coordinate (0 repeat, 1 clamp, 2 region clamp [mn, mx], 3 region repeat (x & mn) | mx)."""
    if mode == 0: return x % size
    if mode == 1: return np.clip(x, 0, size - 1)
    if mode == 2: return np.clip(x, mn, mx)
    return (x & mn) | mx


def sample_rule(r, u, v, rcl=True):
    """GS bilinear sample of the picture of rule r placed in its TEX0 atlas (tw x th): the 4 neighbours are wrapped by CLAMP, then the
    atlas texel is mapped to the picture by the atlas offset (region clamp: MINU/MINV, region repeat: MAXU/MAXV; 0 otherwise)."""
    ta, w, h = r['pic'], r['w'], r['h']
    offu = r['minu'] if r['ws'] == 2 else (r['maxu'] if r['ws'] == 3 else 0)
    offv = r['minv'] if r['wt'] == 2 else (r['maxv'] if r['wt'] == 3 else 0)
    fu, fv = u * r['tw'], v * r['th']
    if QUV:                                         # GS texel coordinate is 12.4 fixed point (race_start.md 19)
        fu, fv = np.floor(fu * 16 + QUV_ROUND) / 16, np.floor(fv * 16 + QUV_ROUND) / 16
    fu, fv = fu - 0.5, fv - 0.5
    x0, y0 = np.floor(fu).astype(int), np.floor(fv).astype(int)
    ax, ay = (fu - x0)[..., None], (fv - y0)[..., None]
    def g(yy, xx):
        xa = _wrap(xx, r['ws'], r['tw'], r['minu'], r['maxu']) - offu
        ya = _wrap(yy, r['wt'], r['th'], r['minv'], r['maxv']) - offv
        return ta[np.clip(ya, 0, h - 1), np.clip(xa, 0, w - 1)].astype(np.float32)
    return g(y0, x0) * (1 - ax) * (1 - ay) + g(y0, x0 + 1) * ax * (1 - ay) + g(y0 + 1, x0) * (1 - ax) * ay + g(y0 + 1, x0 + 1) * ax * ay


# GUESS constants of the follow camera (race_start.md 12.2): trace-fitted, not found in code
CAR_Y, FOLLOW_BACK, FOLLOW_UP, TARGET_UP = 0.365, 6.424, 1.696, 0.988
FOCAL_X, FOCAL_ASPECT = 614.714, 0.9125
CAR_PITCH = 0.00242                 # forward.y of the settled car matrix at the start (dump of race1; suspension settle, GUESS: not from code)


def rules_camera(game='game'):
    """Start camera from the 14190 polyline start slot (file offset 0x1868; heading = direction from the next record 0x1874 to the start)."""
    d = C.load_entry(14190, game)
    P = np.array(struct.unpack_from('<3f', d, 0x1868), np.float64); N = np.array(struct.unpack_from('<3f', d, 0x1874), np.float64)
    P[1] = CAR_Y
    f = P - N; f[1] = 0; f /= np.linalg.norm(f)
    up0 = np.array([0, 1.0, 0])
    f = f + np.array([0, CAR_PITCH, 0]); f /= np.linalg.norm(f)          # car forward / right / up rows (row-vector matrix, race_start.md 12.3)
    rc = np.cross(f, up0); rc /= np.linalg.norm(rc)
    uc = np.cross(rc, f)
    eye = P - FOLLOW_BACK * f + FOLLOW_UP * uc
    tgt = P + TARGET_UP * uc
    fw = tgt - eye; fw /= np.linalg.norm(fw)
    rt = np.cross(fw, up0); rt /= np.linalg.norm(rt)
    up = np.cross(rt, fw)
    fx, fy = FOCAL_X, FOCAL_X * FOCAL_ASPECT
    M = np.zeros((4, 4))
    dep = fw; cx = 2048 * fw + fx * rt; cy = 2048 * fw - fy * up
    for c, vec in ((0, cx), (1, cy), (2, dep * 0), (3, dep)):
        M[:3, c] = vec
        M[3, c] = -vec @ eye
    return {'mvp': M.tolist(), 'k': 1.0, 'oy': 0.0, 'ox': 0.0, 'eye': eye.tolist(), 'target': tgt.tolist()}


def render(tri, texs, cam, w=W, h=H, use_tex=True, cull=0, img0=None, zb0=None, ztest=True, fog=False, clamp=False, bilinear=True, rules=None, fogwin=None):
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
        sx = (w / 2 + cam.get('ox', 0.0) + k * (clip[..., 0] / den_ - 2048)).astype(np.float32); sy = (h / 2 + k * (clip[..., 1] / den_ - 2048) + cam.get('oy', 0.5)).astype(np.float32)
    else:
        x, y, z, yaw, pitch, foc = cam
        f, r, u = cam_basis(yaw, pitch)
        rel = P - np.array([x, y, z], np.float32)
        cx, cy, cz = rel @ r, rel @ u, rel @ f
        ok = (cz > near).all(axis=1)
        sx = w / 2 + foc * cx / np.maximum(cz, near); sy = h / 2 - foc * cy / np.maximum(cz, near)
    if SNAP16:                                      # VU1 FTOI4 (truncate) of X/W: vertices sit on the GS 1/16 sub-pixel grid
        sx = np.floor(sx * 16) / 16; sy = np.floor(sy * 16) / 16
    idx = np.nonzero(ok)[0]
    # far-to-near painter order is not needed with a z buffer; keep python loop short
    for t in idx:
        if TX[t] == -2:
            continue
        if SKIPTYPES and TX[t] - RULE_BASE in SKIPTYPES:      # texture-choice study: leave these descriptor types out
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
        if ztest: m &= zz < zb[y0:y1 + 1, x0:x1 + 1] * (1.0 + ZEPS)     # ZEPS > 0: GS ZTST GEQUAL (TEST 0x50000) - a later draw wins near-ties
        if not m.any():
            continue
        b0, b1, b2 = q0 / qs, q1 / qs, q2 / qs
        col = (b0[..., None] * CO[t, 0] + b1[..., None] * CO[t, 1] + b2[..., None] * CO[t, 2]) * 128
        col = np.clip(np.floor(col) if GSROUND else col, 0, 255)
        if use_tex and rules is not None and TX[t] >= RULE_BASE:
            r = rules[TX[t] - RULE_BASE]
            u_ = b0 * UV[t, 0, 0] + b1 * UV[t, 1, 0] + b2 * UV[t, 2, 0]
            v_ = b0 * UV[t, 0, 1] + b1 * UV[t, 1, 1] + b2 * UV[t, 2, 1]
            if DBGTYPE is not None and TX[t] == RULE_BASE + DBGTYPE:      # texture-choice study (race_start.md 19): record, do not draw
                if fog:
                    Fv = vu_fog(zs, *(fogwin or (800.0, 1600.0))); Fq = (l0 * Fv[0] + l1 * Fv[1] + l2 * Fv[2])
                else: Fq = np.full(l0.shape, 255.0)
                ys_, xs_ = np.nonzero(m)
                R_ = DBGREC
                for yy, xx in zip(ys_, xs_):
                    if zz[yy, xx] < R_['z'][y0 + yy, x0 + xx]:
                        R_['z'][y0 + yy, x0 + xx] = zz[yy, xx]; R_['uv'][y0 + yy, x0 + xx] = (u_[yy, xx], v_[yy, xx])
                        R_['col'][y0 + yy, x0 + xx] = col[yy, xx]; R_['F'][y0 + yy, x0 + xx] = Fq[yy, xx]
                continue
            tcA = sample_rule(r, u_, v_)
            col = np.clip(tcA[..., :3] * col / 128.0, 0, 255)
            if GSROUND: col = np.floor(col)
            if r['ate']:
                m &= tcA[..., 3] > 128                 # TEST ATE, ATST GREATER, AREF 0x40 (after the loader fix-up); texel alpha 0x80 = 1.0
        elif use_tex and 0 <= TX[t] % 1000 < len(texs) and TX[t] >= 0:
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
            if fogwin is not None:                         # exact: per-vertex F from the VU program, linear in screen space (GS)
                Fv = vu_fog(zs, *fogwin)
                F = (l0 * Fv[0] + l1 * Fv[1] + l2 * Fv[2])[..., None] / 255.0
            else:
                F = np.clip(FOG_A + FOG_B * zz, 0, 255)[..., None] / 255.0
            if GSROUND:                                    # GS: Cv = (F * Cs + (255 - F) * FOGCOL) >> 8
                Fi = np.clip(F * 255.0, 0.0, 255.0)       # F * 255 can land a hair above 255 (float): (255 - Fi) < 0 then floored a channel of 0 to -1 -> uint8 255 (green pixels on type 0xE)
                col = np.floor((col * Fi + np.array(FOG_COL, np.float32) * (255.0 - Fi)) / 256.0)
            else:
                col = col * F + np.array(FOG_COL, np.float32) * (1 - F)
        if COL_BIAS: col = np.maximum(col - COL_BIAS, 0)
        sub = img[y0:y1 + 1, x0:x1 + 1]
        sub[m] = col[m]
        if IDBUF is not None: IDBUF[y0:y1 + 1, x0:x1 + 1][m] = TX[t]
        if ztest: zb[y0:y1 + 1, x0:x1 + 1][m] = zz[m]
    return img.astype(np.uint8), zb


def sky_rule_map(game='game'):
    """chain -> picture of the sky / mountain / hill objects from the 0xA0-byte sub-part headers that 14191 chunks 2 / 3 carry in sub-entry 1 (race_start.md 16.2):
    header k = sub-entry 1 + 0x10 * (1 + count) + 0xA0 * k (chunk 2: 0x1B0, chunk 3: 0x160), +0x45 bank (0 = 14191 chunk 0 TIM2, 1 = chunk 1 TIM2 = pictures 47..), +0x46 block, TEST bit 0 = ATE (+1000).
    Returns the --skytex string and a list of (chunk, chain, bank, block, ate)."""
    import struct
    d = C.load_entry(14191, game)
    out, info = [], []
    for name, (a, b) in (('c2', (0x91D60, 0x96D30)), ('c3', (0x96D30, 0x98B60))):
        c = d[a:b]
        off1 = struct.unpack_from('<I', c, 8)[0]
        cnt = struct.unpack_from('<I', c, off1)[0]
        for k in range(cnt):
            h = c[off1 + 0x10 * (1 + cnt) + 0xA0 * k:off1 + 0x10 * (1 + cnt) + 0xA0 * (k + 1)]
            bank, block = h[0x45], struct.unpack_from('<H', h, 0x46)[0]
            test = struct.unpack_from('<I', h, 0x60)[0]
            pic = (47 if bank == 1 else 0) + block
            ate = test & 1
            out.append('%s:%d=%d' % (name, k, pic + (1000 if ate else 0)))
            info.append((name, k, bank, block, ate))
    return ','.join(out), info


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
    ap.add_argument('--skyrules', action='store_true', help='chain -> picture from the sub-part headers inside 14191 chunks 2 / 3 (race_start.md 16.2)')
    ap.add_argument('--skytex', default='c2:2=48,c2:3=47,c2:4=1051,c3:0=1024', help='chunk:chain=texture index (47..50 sky 256x256, 51 mountains 256x64, 52 64x64)')
    ap.add_argument('--fog', action='store_true')
    ap.add_argument('--gsround', action='store_true', help='emulate the 8-bit truncations: VU1 vertex colour FTOI0, GS modulate >> 7, fog >> 8 (race_start.md 16.1)')
    ap.add_argument('--fogexact', action='store_true', help='fog from the VU program rule per vertex (course 800/1600, hills 500/2640, sky 5000/10000; race_start.md 16.1)')
    ap.add_argument('--rules', action='store_true', help='no trace-derived file: texture / GS state per type from TOC 14192, camera from the 14190 start slot (race_start.md 13)')
    ap.add_argument('--oy', type=float, help='screen y offset in pixels added to the projection (default: 0.5 legacy / --traced, 0.0 with --rules: the GS drops the half pixel of XYOFFSET)')
    ap.add_argument('--raw', help='also write the plain render (no reference triptych) to this PNG')
    ap.add_argument('--no-ate', action='store_true', help='rules: ignore TEST ATE (ablation)')
    ns = ap.parse_args(a)
    ids = []
    for part in ns.sections.split(','):            # e.g. 14222-14233,14193-14194
        lo, hi = [int(v) for v in part.split('-')]
        ids += list(range(lo, hi + 1))
    if ns.gsround: globals()['GSROUND'] = True
    if ns.skyrules:
        ns.skytex = ','.join(t for t in sky_rule_map()[0].split(',') if t.split('=')[0] != 'c2:5')   # chain 5 (cloud dome?) has no run in the oracle frame: not drawn (reason unread)
        print('skytex', ns.skytex)
    secs = [C.load_section(i) for i in ids]
    texs = load_textures()
    cam = ns.cam
    rules = None
    if ns.rules:
        global ALPHA_TEST
        ALPHA_TEST = True; globals()['TRACED_COL'] = True
        rules = load_rules()
        if ns.no_ate:
            for r in rules.values(): r['ate'] = False
        cam = rules_camera()
        tri = triangles(secs, lambda t, k: RULE_BASE + t if t in rules else -1)
    elif ns.traced:
        import json
        tj = json.load(open(ns.traced)); ALPHA_TEST = True; globals()['TRACED_COL'] = True
        cam = {'mvp': tj['mvp'], 'k': 1.0}
        ot = tj['objtex']
        tri = triangles(secs, lambda t, k: t, ids, lambda sec, oi: ot.get('%d:%d' % (sec, oi)))
    else:
        tri = triangles(secs, lambda t, k: t)          # type -> texture index GUESS
    if ns.oy is not None: cam = dict(cam, oy=ns.oy)
    img0 = zb0 = None
    if ns.sky:
        stri = sky_triangles(ns.skytex, 'c2')
        sc = dict(cam); sc['mvp'] = [list(r) for r in cam['mvp'][:3]] + [[0.0, 0.0, 32502.252, 0.0]]
        img0, _ = render(stri, texs, sc, use_tex=not ns.notex, ztest=False, clamp='v' if ns.skyrules else True, fog=ns.fog and ns.fogexact, fogwin=(5000.0, 10000.0) if ns.fogexact else None)
        img0 = img0.astype(np.float32)
    zb0 = None
    if ns.sky:                                     # hills (c3) are world-space objects drawn with the course matrix (race_start.md 11.2)
        h_ = sky_triangles(ns.skytex, 'c3')
        if ns.fogexact:                            # own fog window (500 / 2640), same depth buffer as the course
            img0, zb0 = render(h_, texs, cam, use_tex=not ns.notex, cull=ns.cull, img0=img0, fog=ns.fog, fogwin=(500.0, 2640.0))
            img0 = img0.astype(np.float32)
        else:
            tri = tuple(np.concatenate([a_, b_]) for a_, b_ in zip(tri, h_))
    img, _ = render(tri, texs, cam, use_tex=not ns.notex, cull=ns.cull, img0=img0, zb0=zb0, fog=ns.fog, rules=rules, fogwin=(800.0, 1600.0) if ns.fogexact else None)
    from PIL import Image
    im = Image.fromarray(img)
    if ns.raw: im.save(ns.raw)
    if ns.ref:
        ref = Image.open(ns.ref).convert('RGB').resize((W, H))
        both = Image.blend(ref, im, 0.5)
        sb = Image.new('RGB', (W * 3, H)); sb.paste(ref, (0, 0)); sb.paste(im, (W, 0)); sb.paste(both, (2 * W, 0))
        sb.save(ns.out)
    else:
        im.save(ns.out)


if __name__ == '__main__':
    main()
