#!/usr/bin/env python3
"""Fixed-oracle GARAGE VU1 trace: matrices, plain float transform, lighting model (read-only).

Inputs (never written): a PS2X_TRACE_VU trace with PS2X_TRACE_VU_RUNMEM=1 of the static GARAGE
(build/native_ref/trace_garage_gt1, V 2160..2161), the game files (game/BUILD.TOC/DAT through kaido_model.py) and
the assembled microcode image build/garage_scratch/vu1.bin (only for `asm` hints). Outputs go to stdout or under
build/native_ref/garage_vu/ (never tracked).

  python -I native/tools/match_vu_gt.py passes             # mirror / upright segments of the window
  python -I native/tools/match_vu_gt.py order              # draw order of all runs -> build/native_ref/garage_vu/order.txt
  python -I native/tools/match_vu_gt.py refl               # reflection pass (prim 0x27C) model vs oracle
  python -I native/tools/match_vu_gt.py mats               # object matrices decomposed (angle, flip, translation, wheel tilt)
  python -I native/tools/match_vu_gt.py match [--matrix kick|param]   # disc vertices x captured / parameter-built matrix vs oracle XGKICK vertices
  python -I native/tools/match_vu_gt.py light              # per-vertex colour / reflection model vs oracle RGBA / ST
  python -I native/tools/match_vu_gt.py wheels             # disc -> trace vertex rewrite of the wheel / tyre packages

Model (FACT, garage.md 7 and oracle_3d_audit.md 11): the matrix applied by the microcode is
S = Obj(qw 41..44) x View(qw 17..20) x Proj(qw 21..24) (row-vector convention, p' = [x y z 1] S); the lights are
L(qw 9..11, columns = direction towards the light) transformed with Obj's rotation into qw 88..90.
"""
import argparse
import collections
import math
import os
import re
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_model as km   # noqa: E402
import match_vu as mv      # noqa: E402

TRACE = 'build/native_ref/trace_garage_gt1'
OUT = 'build/native_ref/garage_vu'
CAR_TOCS = [2474, 2475, 2479, 2180, 2181, 2185] + list(range(2576, 2583)) + [2780, 2829] + list(range(262, 266))
np.set_printoptions(precision=5, suppress=True, linewidth=200)


# ------------------------------------------------------------------------------------------------ trace
class Run:
    """One VU1 run (MSCAL .. E-bit)."""
    __slots__ = ('idx', 'vsync', 'pc', 'vi09', 'mem', 'vf', 'xg', 'unpack', 'top', 'batch', 'n', 'kind', 'hdr')


def load_runs(trace=TRACE):
    """All runs of the window with: start state qw 0..127 (runmem), vf01..04 at the end of the run, XGKICK packets,
    the vertex batch the run processes (copied from a mirror of VU data memory driven by the traced UNPACKs)."""
    ev = mv.read_trace(trace)
    rm = open(os.path.join(trace, 'runmem.bin'), 'rb').read()
    snap = open(os.path.join(trace, 'memsnap.bin'), 'rb').read()
    dm = np.frombuffer(snap[:16384], dtype='<u4').reshape(1024, 4).copy()
    runs, pend, cur = [], [], None
    for e in ev:
        t = e['t']
        if t == 'UNPACK':
            mv_unpack(dm, e)
            pend.append(e)
        elif t == 'MSCAL':
            cur = Run()
            cur.unpack, cur.xg, cur.top, cur.kind = pend, [], int(e['top']), e['kind']
            pend = []
            top = cur.top
            cur.batch = dm[top:top + 206].copy()
        elif t == 'RUNSTART' and cur is not None:
            cur.idx, cur.vsync, cur.pc, cur.vi09 = len(runs), int(e['vsync']), int(e['startpc'], 16), int(e['vi09'])
            m = re.search(r'off:(\d+):len=(\d+)', e['runmem'])
            o = int(m.group(1))
            cur.mem = np.frombuffer(rm[o:o + 2048], dtype='<u4').reshape(128, 4).copy()
        elif t == 'XGKICK' and cur is not None:
            cur.xg.append(e)
        elif t == 'RUN' and cur is not None:
            pass
        elif t == 'RUNEND' and cur is not None:
            cur.vf = np.array([[float(x) for x in e['vf0%d' % k].split(',')] for k in (1, 2, 3, 4)])
            hd = cur.batch
            cur.hdr = (hd[0], hd[1])
            cur.n = int(hd[1][3]) & 0x7FFF
            runs.append(cur)
            cur = None
    return runs


def mv_unpack(dm, e):
    """Apply one UNPACK to a uint32 (1024,4) mirror (same semantics as match_vu.unpack_apply)."""
    vn, vl, usn = int(e['vn']), int(e['vl']), int(e['usn'])
    num, cl, wl = int(e['num']), int(e['cl']), int(e['wl'])
    dest, data = int(e['dest_qw']), e['data']
    comps, bits, off = vn + 1, (32, 16, 8, 5)[vl], 0
    for i in range(num):
        a = (dest + (i // wl) * cl + (i % wl) if cl >= wl else dest + i) & 1023
        if vn == 0:
            vals = None
        for c in range(comps):
            if bits == 32:
                x = struct.unpack_from('<I', data, off)[0]; off += 4
            elif bits == 16:
                x = struct.unpack_from('<H' if usn else '<h', data, off)[0] & 0xFFFFFFFF; off += 2
            else:
                x = (data[off] if usn else struct.unpack_from('<b', data, off)[0]) & 0xFFFFFFFF; off += 1
            if vn == 0:
                dm[a, :] = x
            else:
                dm[a, c] = x
    return dm


def f32(a):
    return np.asarray(a, dtype=np.uint32).view(np.float32)


def mem_f(r, a, n=1):
    return r.mem[a:a + n].view(np.float32).astype(np.float64)


def batch_arrays(r):
    """pos (n,3 float), uv (n,2 int), nrm (n,3 int), q3 (n,4 uint = flag/colour qw) of the run's vertex batch."""
    b = r.batch
    n = r.n
    pos = b[2:2 + 4 * n:4, :3].view(np.float32).astype(np.float64)
    uv = b[3:3 + 4 * n:4, :2].view(np.int32)
    nrm = b[4:4 + 4 * n:4, :3].view(np.int32)
    q3 = b[5:5 + 4 * n:4, :]
    return pos, uv, nrm, q3


def packets(r):
    """XGKICK packets of the run that are vertex packets (3 packed regs): list of (prim, [(st, rgba, xyzf)...])."""
    out = []
    for x in r.xg:
        d = x['data']
        if len(d) > 64:
            pk = mv.parse_gif3(d)
            if pk:
                out.append((mv.prim_of(d), pk))
    return out


def pass_of(runs):
    """Pass id per run: 0 = reflection pass (qw10 y component negative), 1 = shadow (first setup of a frame after
    the mirror pass), 2 = upright car. Derived from qw 32.y (winding sign) and the object matrix flatten."""
    out = []
    for r in runs:
        out.append('M' if mem_f(r, 32)[0][1] < 0 else 'U')
    return out


# ------------------------------------------------------------------------------------------------ disc
def disc_table(game='game'):
    return mv.load_disc_batches(CAR_TOCS, game)


def match_batch(r, disc):
    """(class, toc, mesh, sub, batch_index, offset(3), spread, discbatch) of the run's batch, or None."""
    if r.n == 0:
        return None
    pos, _, _, _ = batch_arrays(r)
    key = (struct.pack('<3f', *r.hdr[0][:3].view(np.float32)) + struct.pack('<3f', *r.hdr[1][:3].view(np.float32)), r.n)
    c = disc.get(key)
    if not c:
        return None
    data = pos.astype('<f4').tobytes()
    # match_one wants the packed 12-byte positions
    k, t, mi, si, bi, off, spread = mv.match_one(c, r.n, data)
    b = [x for x in c if x[0] == t and x[1] == mi and x[2] == si and x[3] == bi][0][4]
    return k, t, mi, si, bi, off, spread, b


# ------------------------------------------------------------------------------------------------ screen transform
def project(S, p):
    """VU1 vertex loop: XYZW = [p 1] S ; Q = 1/W ; xyz*Q ; FTOI4 (toward zero). p (n,3). returns int arrays x,y,z,w."""
    p4 = np.concatenate([p, np.ones((len(p), 1))], axis=1)
    X = p4 @ S
    W = X[:, 3]
    with np.errstate(divide='ignore', invalid='ignore'):
        q = 1.0 / W
    sx = np.trunc(X[:, 0] * q * 16.0)
    sy = np.trunc(X[:, 1] * q * 16.0)
    sz = np.trunc(X[:, 2] * q * 16.0)
    return sx, sy, sz, W


SCR_X0, SCR_Y0 = 1728.0, 1824.0   # GS primitive offset of the 3D target (OFX 27648, OFY 29184 in 1/16)


def on_screen(x, y):
    sx, sy = x / 16.0 - SCR_X0, y / 16.0 - SCR_Y0
    return (sx >= 0) & (sx < 640) & (sy >= 0) & (sy < 448)


# ------------------------------------------------------------------------------------------------ commands
def obj_matrices(runs):
    """Setup runs (start pc 0) -> list of (run index, 4x4 object matrix qw 41..44 the EE uploaded just before)."""
    out = []
    for r in runs:
        if r.pc == 0:
            u = [x for x in r.unpack if x['dest_qw'] == '41']
            if u:
                out.append((r.idx, np.frombuffer(u[0]['data'], dtype='<f4').reshape(-1, 4).astype(np.float64)))
    return out


def ry(th):
    c, s_ = math.cos(th), math.sin(th)
    return np.array([[c, 0, s_], [0, 1, 0], [-s_, 0, c]])


def cmd_mats(a):
    runs = load_runs(a.trace)
    tags = pass_of(runs)
    objs = obj_matrices(runs)
    # frame 2: shadow (first setup after run 1384) and upright 1388..1893; mirror 928..1383 (same angle as 1384 frame)
    seen = collections.OrderedDict()
    for idx, M in objs:
        key = (tags[idx], tuple(np.round(M[:12].ravel(), 6)))
        seen.setdefault(key, []).append(idx)
    print('distinct object matrices (qw 41..44; first 12 floats of the UPLOAD = obj 4x3 + c1,c2 clip matrices ignored):', len(seen))
    for key, idxs in seen.items():
        r = runs[idxs[0]]
        M = [m for i, m in objs if i == idxs[0]][0]
        R, t = M[:3, :3], M[3, :3]
        row = np.linalg.norm(R, axis=1)
        det = np.linalg.det(R)
        print('run %4d..%4d n=%2d pass %s vsync %d  det %+.3f rownorm %s  t=(%.4f %.4f %.4f)' % (idxs[0], idxs[-1], len(idxs), key[0], r.vsync, det, row.round(4), *t))
        print('       R rows', R.round(4).tolist())


def cmd_order(a):
    """Draw order: per run object-matrix label, program (start pc / vi09), packets, disc package / mesh of the batch."""
    runs = load_runs(a.trace)
    disc = disc_table(a.game)
    tags = pass_of(runs)
    objs = dict(obj_matrices(runs))
    cur_obj, label = None, {}
    rows = []
    for r in runs:
        if r.idx in objs:
            M = objs[r.idx]
            R, t = M[:3, :3], M[3, :3]
            cur_obj = M
        m = match_batch(r, disc) if r.n and r.pc != 0 and r.pc != 0x1C0 else None
        mesh = '%d/%d' % (m[1], m[2]) if m else '-'
        if m and m[0] == 'transformed':
            mesh += 'T'
        pk = ','.join('%X' % mv.prim_of(x['data']) for x in r.xg if len(x['data']) > 64)
        t = cur_obj[3, :3] if cur_obj is not None else (0, 0, 0)
        rows.append((r.idx, r.vsync, tags[r.idx], 'pc%04X' % r.pc, r.vi09, pk, r.n, mesh, tuple(np.round(t, 3))))
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'order.txt'), 'w') as f:
        for x in rows:
            f.write(' '.join(str(y) for y in x) + chr(10))
    # compressed view of runs a.lo..a.hi: consecutive runs with the same (pass, program, mesh, object translation)
    lo, hi = a.lo, a.hi
    prev, cnt = None, 0
    for x in rows[lo:hi]:
        key = (x[2], x[3], x[4], x[5], x[7], x[8])
        if key == prev:
            cnt += 1
            continue
        if prev:
            print('x%-3d' % cnt, *prev)
        prev, cnt = key, 1
    print('x%-3d' % cnt, *prev)


F32 = np.float32


def ftoi0(v):
    return np.trunc(v).astype(np.int64)


def predict_rgba(r):
    """Colour the microcode writes for the lit/vertex-colour programs. Returns (n,4) int array or None.
    Families by vi09 (FACT, disassembly 0x16A8 / 0xDA8 / 0x700):
      0x400 set (3088, 3152; 0x16A8/0x1CB8): lit by normal x material: min(qw1, trunc(L * qw218 * qw54))
      bit0..2 in (0,2) (2064, 2066, 2128; 0xDA8/0xFD0): min(qw1, trunc(L * (vcol * qw218/255 * qw54)))
      bit0..2 odd (2049, 2065, 2067, 2075; 0x700/0x8C0/0xA30): trunc(vcol * qw218/255 * qw54), no lighting
    L = qw8*qw56 + qw5*d0 + qw6*d1 + qw7*d2, d_i = max(n_world . L_i, 0) with n = ITOF0(normal)/127 and qw88..90."""
    pos, uv, nrm, q3 = batch_arrays(r)
    n = r.n
    q1 = mem_f(r, 1)[0]
    q54 = mem_f(r, 54)[0]
    q56 = mem_f(r, 56)[0]
    q5, q6, q7, q8 = (mem_f(r, i)[0] for i in (5, 6, 7, 8))
    q218 = np.array([255.0, 255.0, 255.0, 128.0])
    if r.vi09 & 0x40:
        q218[:3] = 255.0 * F32(0.501999974)
    nf = nrm.astype(np.float64)
    nn = np.concatenate([nf, np.zeros((n, 1))], axis=1) * F32(0.00787402038)
    Lm = mem_f(r, 88, 3)                      # 3x4 rows qw 88..90
    d = np.maximum(nn[:, :3] @ Lm[:, :3], 0.0)    # (n,3): d_i = n_world . L_i   (qw88..90 lanes x,y,z = lights 0..2)
    lit = (q8 * q56)[None, :] + q5[None, :] * d[:, 0:1] + q6[None, :] * d[:, 1:2] + q7[None, :] * d[:, 2:3]
    fam = 'lit' if (r.vi09 & 0x400) else ('vcl' if (r.vi09 & 7) in (0, 2) else 'vc')
    vcol = q3.astype(np.int64).astype(np.float64)
    if fam == 'lit':
        out = np.minimum(lit * (q218 * q54)[None, :], q1[None, :])
    elif fam == 'vcl':
        vf26 = q218 * F32(0.00392156979) * q54
        out = np.minimum(lit * (vcol * vf26[None, :]), q1[None, :])
    else:
        vf26 = q218 * F32(0.00392156979) * q54
        out = vcol * vf26[None, :]
    return fam, ftoi0(out)


def cmd_light(a):
    runs = load_runs(a.trace)
    st = collections.defaultdict(collections.Counter)
    for r in runs:
        if r.pc in (0, 0x1C0) or r.n == 0:
            continue
        pk = [p for p in packets(r) if p[0] in (0x2C, 0x3C, 0x6C) and len(p[1]) == r.n]
        if not pk:
            continue
        fam, pred = predict_rgba(r)
        v = pk[0][1]
        key = (fam, r.vi09, '%X' % pk[0][0])
        s = st[key]
        for k in range(r.n):
            got = np.array(v[k][1])
            d = np.abs(got - pred[k])
            s['verts'] += 1
            s['exact'] += int(d.max() == 0)
            s['max'] = max(s['max'], int(d.max()))
            s['rgb_ok1'] += int(d[:3].max() <= 1)
    print('%-4s %6s %5s %7s %7s %7s %5s' % ('fam', 'vi09', 'prim', 'verts', 'exact', 'rgb<=1', 'maxd'))
    for key in sorted(st):
        s = st[key]
        print('%-4s %6d %5s %7d %7d %7d %5d' % (*key, s['verts'], s['exact'], s['rgb_ok1'], s['max']))


def predict_reflection(r, q):
    """0x27C pass (0x1B48..0x1CA0, vi09 & 0x80 clear). q = first pass Q per vertex (ST z lane).
    vn = n/127 rotated by the rotation rows of Obj x View (qw 92..94); e = vn + (qw57.x, qw57.y, 1);
    ST = (e.x * qw58.x, e.y * qw58.y) * Q ; rgb = min(255, 128.01 * (1 + 2 e.z^2)) ; a = trunc(128 * qw53.w * 1)."""
    pos, uv, nrm, q3 = batch_arrays(r)
    n = r.n
    nn = nrm.astype(np.float64) * F32(0.00787402038)
    R = mem_f(r, 92, 3)[:, :3]
    q57, q58, q53 = mem_f(r, 57)[0], mem_f(r, 58)[0], mem_f(r, 53)[0]
    e = nn @ R + np.array([q57[0], q57[1], 1.0])
    stp = np.stack([e[:, 0] * q58[0] * q, e[:, 1] * q58[1] * q, q], axis=1)
    base = 255.0 * F32(0.501999974)
    z = 1.0 + 2.0 * e[:, 2] ** 2
    rgb = np.minimum(base * z, 255.0)
    alpha = 128.0 * q53[3] * 1.0
    rgba = np.concatenate([np.trunc(rgb)[:, None].repeat(3, 1), np.full((n, 1), np.trunc(alpha))], axis=1).astype(np.int64)
    return stp, rgba


def cmd_refl(a):
    runs = load_runs(a.trace)
    st = collections.defaultdict(collections.Counter)
    mx = collections.defaultdict(float)
    for r in runs:
        if r.n == 0:
            continue
        pks = packets(r)
        lit = [p for p in pks if p[0] in (0x2C, 0x3C, 0x6C)]
        rf = [p for p in pks if p[0] == 0x27C]
        if not rf or not lit or len(lit[0][1]) != r.n or len(rf[0][1]) != r.n:
            continue
        q = np.array([v[0][2] for v in lit[0][1]])
        stp, rgba = predict_reflection(r, q)
        key = (r.vi09, '%X' % lit[0][0])
        s = st[key]
        for k in range(r.n):
            (g, c, xyz) = rf[0][1][k]
            s['verts'] += 1
            d = np.abs(np.array(c) - rgba[k])
            s['rgba_exact'] += int(d.max() == 0)
            s['rgba_max'] = max(s['rgba_max'], int(d.max()))
            for j in range(2):
                if abs(g[j]) > 1e-4 * abs(g[2]):
                    mx[key + (j,)] = max(mx[key + (j,)], abs(g[j] - stp[k][j]) / abs(g[j]))
            mx[key + ('q',)] = max(mx[key + ('q',)], abs(g[2] - stp[k][2]) / abs(g[2]))
    for key in sorted(st):
        s = st[key]
        print(key, dict(s), 'ST rel err x,y,q:', ['%.2e' % mx[key + (j,)] for j in (0, 1, 'q')])


def rx(ph):
    c, s_ = math.cos(ph), math.sin(ph)
    return np.array([[1, 0, 0], [0, c, s_], [0, -s_, c]])


def cmd_wheels(a):
    """Decompose every object matrix of the last full frame (upright pass) as
         p' = ((p [x F]) Rx(camber) Ry(toe)) Ry(theta) + hub Ry(theta)        (row vectors; mirror pass: x diag(1,-1,1))
    with F = diag(-1,1,-1) for the 180-degree copy of the rim, then write the disc -> trace ring tables of the 'transformed'
    batches to build/native_ref/garage_vu/wheel_map.txt (derived from game data: untracked)."""
    runs = load_runs(a.trace)
    objs = dict(obj_matrices(runs))
    last = [i for i in sorted(objs) if 1388 <= i < 1894]
    body = objs[1389]
    th = math.atan2(body[0, 2], body[0, 0])
    print('body yaw theta = %.5f deg, hub height (body translation y) = %.7f' % (math.degrees(th), body[3, 1]))
    seen = set()
    for i in last:
        M = objs[i]
        key = tuple(np.round(M[:4, :3].ravel(), 5))
        if key in seen or abs(M[1, 1]) < 0.5 or np.abs(M[3, [0, 2]]).max() < 1e-3:
            continue
        seen.add(key)
        R, t = M[:3, :3], M[3, :3]
        Rl = R @ ry(th).T
        flip = Rl[0, 0] < 0
        if flip:
            Rl = np.diag([-1.0, 1, -1]) @ Rl
        camber = math.atan2(Rl[1, 2], Rl[1, 1])
        rest = Rl @ rx(camber).T
        toe = math.atan2(rest[0, 2], rest[0, 0])
        rec = (np.diag([-1.0, 1, -1]) if flip else np.eye(3)) @ rx(camber) @ ry(toe) @ ry(th)
        # (reconstruction order: F first when flipped; Rx and Ry(toe) commute to < 1e-6 for these small angles)
        hub = t @ ry(th).T
        print('run %4d hub(car) (%+.4f %+.4f %+.4f) camber %+.4f deg toe %+.4f deg flip180 %s  recon err %.1e' % (
            i, *hub, math.degrees(camber), math.degrees(toe), flip, np.abs(rec - R).max()))
    # ring tables
    disc = disc_table(a.game)
    maps = collections.defaultdict(dict)
    for r in runs:
        if r.n == 0 or r.pc in (0, 0x1C0):
            continue
        m = match_batch(r, disc)
        if not m or m[0] != 'transformed':
            continue
        pos, _, _, _ = batch_arrays(r)
        d = np.array(m[7].pos)
        for k in range(r.n):
            rr, r2 = float(np.hypot(*d[k][:2])), float(np.hypot(*pos[k][:2]))
            maps[(m[1], m[2])].setdefault((round(rr, 4), round(float(d[k][2]), 4)), set()).add((round(r2, 4), round(float(pos[k][2]), 4)))
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'wheel_map.txt'), 'w') as f:
        for key in sorted(maps):
            for rz, im in sorted(maps[key].items()):
                f.write('%d/%d r=%.4f z=%+.4f -> %s' % (key[0], key[1], rz[0], rz[1], sorted(im)) + chr(10))
    print('ring tables written to', os.path.join(OUT, 'wheel_map.txt'))


def cmd_passes(a):
    runs = load_runs(a.trace)
    print('runs', len(runs))
    tags = pass_of(runs)
    seg = []
    for i, r in enumerate(runs):
        if i == 0 or tags[i] != tags[i - 1]:
            seg.append(i)
    print('mirror/upright segments (start run, tag):', [(i, tags[i]) for i in seg])


F32M = np.float32
WHEELS = {  # (sign of hub x, sign of hub z) -> hub (x, z), camber deg, toe deg (decoded from the uploaded matrices, 11.1)
    (+1, -1): (1.2, -0.735, 2.0001, 0.0), (+1, +1): (1.2, 0.735, -2.0001, 0.0),
    (-1, -1): (-1.2, -0.755, 3.4166, 0.0684), (-1, +1): (-1.2, 0.755, -3.4166, -0.0684)}


def param_view_proj():
    """View (preset A: eye (0,1.65,10), target (0,0.53,0), view-Y down) x projection, built in float32 from the camera numbers only."""
    eye, tgt = np.array([0, 1.65, 10.0], F32M), np.array([0, 0.53, 0.0], F32M)
    zv = (tgt - eye) / np.linalg.norm(tgt - eye)
    up = np.array([0, 1.0, 0], F32M)
    yv = -(up - up @ zv * zv)
    yv /= np.linalg.norm(yv)
    xv = np.cross(yv, zv).astype(F32M)
    R = np.stack([xv, yv, zv], axis=1)                  # rows = images of the world axes
    V = np.eye(4, dtype=F32M)
    V[:3, :3] = R
    V[3, :3] = -eye @ R
    fx = F32M(320.0 / math.tan(math.radians(16.5)))
    P = np.zeros((4, 4), F32M)
    P[0, 0], P[1, 1] = fx, fx * F32M(0.9125)
    P[2, 0] = P[2, 1] = 2048
    P[2, 3] = 1
    return V, P


def param_obj(kind, theta, mirror, hub=None, flip=False):
    """Object matrix from parameters (11.1): body / shadow / wheel; float32."""
    th = F32M(theta)
    c, s_ = np.cos(th), np.sin(th)
    Ryt = np.array([[c, 0, s_], [0, 1, 0], [-s_, 0, c]], F32M)
    M = np.eye(4, dtype=F32M)
    if kind == 'body':
        M[:3, :3] = Ryt
        M[3, :3] = [0, 0.3179, 0]
    elif kind == 'shadow':
        M[:3, :3] = Ryt * np.array([[1], [0], [1]], F32M)
        M[3, :3] = [0, 0.01, 0]
    else:
        hx, hz, cam, toe = hub
        ca, sa = np.cos(F32M(math.radians(cam))), np.sin(F32M(math.radians(cam)))
        Rx_ = np.array([[1, 0, 0], [0, ca, sa], [0, -sa, ca]], F32M)
        ct, st_ = np.cos(F32M(math.radians(toe))), np.sin(F32M(math.radians(toe)))
        Rt = np.array([[ct, 0, st_], [0, 1, 0], [-st_, 0, ct]], F32M)
        F = np.diag([-1, 1, -1]).astype(F32M) if flip else np.eye(3, dtype=F32M)
        M[:3, :3] = F @ Rx_ @ Rt @ Ryt
        M[3, :3] = np.array([hx, 0.3179, hz], F32M) @ Ryt
    if mirror:
        M = M @ np.diag([1, -1, 1, 1]).astype(F32M)
    return M


def param_screen(kind_info, theta, mirror):
    V, P = param_view_proj()
    if mirror:
        P = P.copy()
        P[2, 2], P[3, 2] = F32M(-160.902252197), F32M(32580.451171875)
    else:
        P = P.copy()
        P[2, 2], P[3, 2] = F32M(-63.063064575), F32M(32531.53125)
    kind, hub, flip = kind_info
    return param_obj(kind, theta, mirror, hub, flip) @ V @ P


def cmd_match(a):
    """Disc vertices (+ the constant EE offset of the batch class) x the matrix captured at the end of the run (vf01..04,
    equal to Obj x View x Proj) against the oracle's XGKICK vertices of the lit passes (0x2C/0x3C/0x6C).
    Class 'transformed' (EE rewrote the tyre / rim vertices): the matrix is checked with the traced positions and, in the
    last column, the plain disc vertices (+ offset) are projected to show what the EE rewrite changes on screen."""
    runs = load_runs(a.trace)
    disc = disc_table(a.game)
    tags = pass_of(runs)
    st = collections.defaultdict(lambda: collections.Counter())
    mx = collections.defaultdict(lambda: collections.defaultdict(float))
    objs = dict(obj_matrices(runs))
    cur = None
    theta_of = {}
    for r, tag in zip(runs, tags):
        if r.idx in objs:
            cur = objs[r.idx]
        pk = [p for p in packets(r) if p[0] in (0x2C, 0x3C, 0x6C)]
        if not pk:
            continue
        m = match_batch(r, disc)
        if m is None:
            st[('nomatch', 0, tag, '')]['batches'] += 1
            continue
        cls, t, mi, si, bi, off, spread, db = m
        key = (t, mi, tag, 'T' if cls == 'transformed' else '')
        s, mm = st[key], mx[key]
        s['batches'] += 1
        if len(pk[0][1]) != r.n:
            s['clipped_batches'] += 1          # the clipper rebuilt the packet: vertex order differs, skipped
            continue
        pos, uv, nrm, q3 = batch_arrays(r)
        pd = np.array(db.pos, dtype=np.float64) + np.array(off if cls != 'transformed' else (0, 0, 0))
        p = pos if cls == 'transformed' else pd
        S = r.vf
        if a.matrix == 'param' and cur is not None:
            # matrix rebuilt from parameters only: theta (turntable), preset A camera, hubs / camber / toe table
            th = math.atan2(cur[0, 2], cur[0, 0]) if cur[0, 0] > 0 else math.atan2(-cur[0, 2], -cur[0, 0])
            if abs(cur[1, 1]) < 0.5:
                info = ('shadow', None, False)
            elif np.abs(cur[3, [0, 2]]).max() < 1e-3:
                info = ('body', None, False)
            else:
                hub = WHEELS[(1 if cur[3, 0] > 0 else -1, 1 if cur[3, 2] > 0 else -1)]
                info = ('wheel', hub, cur[0, 0] < 0)
            mirror = cur[3, 1] < -0.2 and info[0] != 'shadow' or (info[0] == 'wheel' and cur[1, 1] < 0) or (info[0] == 'body' and cur[1, 1] < 0)
            S = param_screen(info, th if info[0] != 'wheel' or cur[0, 0] > 0 else th, mirror).astype(np.float64)
        sx, sy, sz, W = project(S, p)
        if cls == 'transformed':
            dx, dy, dz_, Wd = project(S, np.array(db.pos) + np.array([0, 0, -0.0635]))
        fam, pred = predict_rgba(r)
        prim, v = pk[0]
        for k in range(r.n):
            (stv, rgba, (x, y, z, w)) = v[k]
            adc = (w >> 15) & 1
            s['verts'] += 1
            mm['drgba'] = max(mm['drgba'], float(np.abs(np.array(rgba) - pred[k]).max()))
            if adc:
                continue
            s['drawn'] += 1
            ok = W[k] > 0 and on_screen(x, y) and not (x in (0, 0xFFFF) or y in (0, 0xFFFF)) and z < 16777000
            if not ok:
                continue
            s['meaningful'] += 1
            mm['dxy'] = max(mm['dxy'], abs(sx[k] - x), abs(sy[k] - y))
            mm['dz'] = max(mm['dz'], abs(sz[k] - z))
            if cls == 'transformed':
                mm['dxy_disc'] = max(mm['dxy_disc'], abs(dx[k] - x), abs(dy[k] - y))
            q = 1.0 / W[k]
            u0, u1 = uv[k][0] / 4096.0 * q, uv[k][1] / 4096.0 * q
            if prim == 0x3C:                    # ST is meaningful only for textured prims (untextured meshes have no UV stream)
                mm['dst'] = max(mm['dst'], abs(u0 - stv[0]) / abs(stv[2]), abs(u1 - stv[1]) / abs(stv[2]))   # relative to Q
            mm['dq'] = max(mm['dq'], abs(q - stv[2]) / abs(stv[2]))
    print('%-9s %-4s %7s %7s %7s %10s %7s %5s %10s %6s %9s' % ('toc/mesh', 'pass', 'batches', 'clipped', 'drawn', 'meaningful', 'maxdXY', 'dZ', 'dST/Q', 'dRGBA', 'dXY(disc)'))
    tot = collections.Counter()
    for key in sorted(st, key=str):
        s, mm = st[key], mx[key]
        if key[0] == 'nomatch':
            print('nomatch', dict(s), key[2])
            continue
        for k in ('batches', 'clipped_batches', 'drawn', 'meaningful'):
            tot[k] += s[k]
        print('%-9s %-4s %7d %7d %7d %10d %7.0f %5.0f %10.2e %6.0f %9s' % ('%d/%d%s' % (key[0], key[1], key[3]), key[2], s['batches'], s['clipped_batches'], s['drawn'], s['meaningful'], mm['dxy'], mm['dz'], mm['dst'], mm['drgba'], ('%.0f' % mm['dxy_disc']) if key[3] else '-'))
    print('total', dict(tot))

def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=('refl', 'order', 'passes', 'mats', 'match', 'light', 'wheels'))
    ap.add_argument('--trace', default=TRACE)
    ap.add_argument('--game', default='game')
    ap.add_argument('--matrix', default='kick', choices=('kick', 'param'), help='match: vf01..04 at the end of the run, or a matrix rebuilt from the parameters of audit 11.1')
    ap.add_argument('--lo', type=int, default=1384)
    ap.add_argument('--hi', type=int, default=1894)
    a = ap.parse_args()
    {'passes': cmd_passes, 'wheels': cmd_wheels, 'refl': cmd_refl, 'light': cmd_light, 'order': cmd_order, 'mats': cmd_mats, 'match': cmd_match}.get(a.cmd, lambda a: print('todo'))(a)


if __name__ == '__main__':
    main()
