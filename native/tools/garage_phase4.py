#!/usr/bin/env python3
"""Phase 4 checks (garage.md 7.8): meaningful-vertex census of the oracle comparison, and real-microcode vs plain-float model on SANE matrices.

  python -I native/tools/garage_phase4.py orig          # oracle memory, matrix at XGKICK (as 7.7); counts on-screen / non-saturated / distinct vertices
  python -I native/tools/garage_phase4.py A             # sane camera A, object = identity (trace batches already contain the EE offset), microcode vs plain transform
  python -I native/tools/garage_phase4.py B             # same, object = translate(1.4, 0.21, 0.8) (one wheel corner, GUESS) for the wheel meshes
Reads build/native_ref/vu_garage2 (not tracked), the VU image in build/garage_scratch/vu1.bin and the game files. Writes nothing.
"""
import collections, math, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import match_vu as M

W, H = 640, 448
mode = sys.argv[1]
TOCS = [2474, 2475, 2479, 2582, 2780]


def look():
    eye, tgt = (0.0, 1.65, 10.0), (0.0, 0.53, 0.0)
    f = [tgt[i] - eye[i] for i in range(3)]
    l = math.sqrt(sum(x * x for x in f)); f = [x / l for x in f]
    r = [1.0, 0.0, 0.0]
    up = [r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0]]   # true up (y > 0)
    u = [-x for x in up]                                                                      # view Y down (GS y down)
    d = lambda a, b: sum(a[i] * b[i] for i in range(3))
    return [[r[0], u[0], f[0], 0], [r[1], u[1], f[1], 0], [r[2], u[2], f[2], 0], [-d(eye, r), -d(eye, u), -d(eye, f), 1]]


V = look()
fx, fy = 1080.3, 985.775
PS = [[fx, 0, 0, 0], [0, fy, 0, 0], [2048, 2048, -63.06, 1], [0, 0, 32531.5, 0]]
n_, f_ = 0.5, 100.0
PC = [[fx / 320.0, 0, 0, 0], [0, fy / 224.0, 0, 0], [0, 0, (f_ + n_) / (f_ - n_), 1], [0, 0, -2 * f_ * n_ / (f_ - n_), 0]]
O = [[1, 0, 0, 0], [0, 1, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]]
if mode == 'B':
    O[3] = [1.4, 0.21, 0.8, 1]
MS = M.mat_mul(M.mat_mul(O, V), PS)
MC = M.mat_mul(M.mat_mul(O, V), PC)


class A:
    pass


a = A()
a.trace = 'build/native_ref/vu_garage2'; a.game = 'game'; a.image = 'build/garage_scratch/vu1.bin'; a.start_snap = 0; a.max_runs = 10 ** 9


def setq(vu, q, row):
    for i in range(4):
        vu.dm[4 * q + i] = struct.unpack('<I', struct.pack('<f', row[i]))[0]


if mode != 'orig':
    def pre(vu):
        for i in range(4):
            setq(vu, 17 + i, V[i]); setq(vu, 21 + i, PS[i]); setq(vu, 41 + i, O[i]); setq(vu, 45 + i, MC[i]); setq(vu, 49 + i, MC[i])
    a.pre_run = pre

ev = M.read_trace(a.trace); tb = M.trace_batches(ev)
disc = M.load_disc_batches(TOCS, 'game')
lut = {}
for (key, n, data), i in tb.items():
    c = disc.get((key, n))
    if c:
        k, t, mi, si, bi, off, sp = M.match_one(c, n, data)
        if k != 'transformed':
            b = [x for x in c if x[:4] == (t, mi, si, bi)][0][4]
            lut[(key, n, data)] = (t, mi, b, off)
st = collections.defaultdict(lambda: collections.Counter())
mx = collections.defaultdict(lambda: collections.defaultdict(float))
dist = collections.defaultdict(set)
for run, cur, mine, vu in M.replay(a):
    hdr = next((e for e in cur['unpack'] if e['vn'] == '3' and e['cl'] == '2' and e['wl'] == '2' and len(e['data']) == 32), None)
    pos = next((e for e in cur['unpack'] if e['vn'] == '2' and e['vl'] == '0' and e['cl'] == '4'), None)
    if not hdr or not pos:
        continue
    n = struct.unpack_from('<I', hdr['data'], 28)[0] & 0x7FFF
    hit = lut.get((hdr['data'][:12] + hdr['data'][16:28], n, pos['data']))
    if not hit:
        continue
    t, mi, b, off = hit
    if mode == 'B' and t not in (2582, 2780):
        continue
    if mode == 'A' and t in (2582, 2780):
        pass
    src = mine if mode != 'orig' else cur['xg']
    xi = pkt = None
    for j, x in enumerate(src):
        g = M.parse_gif3(x)
        if g and len(g) == n and M.prim_of(x) in (0x2C, 0x3C, 0x6C):
            xi, pkt = j, g
            break
    if pkt is None:
        continue
    Mx = vu.kick_vf[xi] if mode == 'orig' and xi < len(vu.kick_vf) else MS
    key = (t, mi); s = st[key]; s['batches'] += 1
    if xi < len(vu.kick_vf) and max(abs(v) for r in vu.kick_vf[xi] for v in r) < 1e-6:
        s['zerovf_batches'] += 1
    if os.environ.get('P4DBG') and t == 2582 and s['batches'] < 4:
        print('DBG', hex(cur['pc0']), 'xi', xi, 'nk', len(vu.kick_vf), 'kickvf', [[round(v, 2) for v in r] for r in vu.kick_vf[xi]] if xi < len(vu.kick_vf) else None, 'v1', pkt[1][2][:3], 'dm41', [struct.unpack('<f', struct.pack('<I', vu.dm[4 * 41 + j]))[0] for j in range(4)])
    for k in range(n):
        p = [b.pos[k][j] + off[j] for j in range(3)]
        X = [p[0] * Mx[0][j] + p[1] * Mx[1][j] + p[2] * Mx[2][j] + Mx[3][j] for j in range(4)]
        u = pkt[k]
        if (u[2][3] >> 15) & 1:
            s['adc'] += 1
            continue
        s['drawn'] += 1
        px, py, pz = u[2][0] / 16.0 - 1728, u[2][1] / 16.0 - 1824.5, u[2][2]
        onscr = 0 <= px < W and 0 <= py < H
        clamp = u[2][0] in (0, 0xFFFF) or u[2][1] in (0, 0xFFFF)
        zsat = pz >= 16777000
        if onscr: s['onscreen'] += 1
        if clamp: s['xyclamp'] += 1
        if zsat: s['zsat'] += 1
        good = onscr and not clamp and not zsat
        if good:
            s['meaningful'] += 1
            dist[key].add((u[2][0], u[2][1], u[2][2]))
            if X[3] > 0:
                q = 1.0 / X[3]
                sx, sy, sz = int(X[0] * q * 16), int(X[1] * q * 16), int(X[2] * q * 16) & 0xFFFFFFFF
                mx[key]['dxy'] = max(mx[key]['dxy'], abs(sx - u[2][0]), abs(sy - u[2][1]))
                mx[key]['dz'] = max(mx[key]['dz'], abs(sz - pz))
                if b.uv and k < len(b.uv):
                    for val, ref in ((b.uv[k][0] / 4096.0 * q, u[0][0]), (b.uv[k][1] / 4096.0 * q, u[0][1])):
                        if abs(ref) > 1e-20:
                            mx[key]['dst'] = max(mx[key]['dst'], abs(val - ref) / abs(ref))
            else:
                s['wle0'] += 1
print('mode', mode)
print('batches whose vf01..04 at the kick are ~0 (stale):', {'%d/%d' % k: v['zerovf_batches'] for k, v in st.items() if v['zerovf_batches']})
print('%-9s %7s %7s %8s %8s %7s %6s %10s %8s %6s %6s %9s' % ('toc/mesh', 'batches', 'drawn', 'onscreen', 'xyclamp', 'zsat', 'meanin', 'distinct', 'dXY', 'dZ', 'wle0', 'dST/ST'))
for key in sorted(st):
    s = st[key]
    print('%-9s %7d %7d %8d %8d %7d %6d %10d %8d %6d %6d %9.1e' % ('%d/%d' % key, s['batches'], s['drawn'], s['onscreen'], s['xyclamp'], s['zsat'], s['meaningful'], len(dist[key]), mx[key]['dxy'], mx[key]['dz'], s['wle0'], mx[key]['dst']))
