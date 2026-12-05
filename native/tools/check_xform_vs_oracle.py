#!/usr/bin/env python3
"""Vertex check: native CPU twin (`kaido_native --dev-garage3d --dump-xform FILE`) vs the oracle's XGKICK vertices.

Oracle side: build/native_ref/trace_garage_gt1 (fixed oracle, PS2X_TRACE_VU_RUNMEM), the runs of one frame (vsync 2160 by
default, theta 11.2305 deg). Each run's lit packet (prim 0x2C / 0x3C / 0x6C) is matched to its disc batch with
match_vu_gt.match_batch (the same logic as `match_vu_gt.py match`). Native side: the dump rows
   pass toc mesh sub batch vertex x16 y16 z16 s t r g b a [px py pz]
(pass M = floor reflection, S = shadow, U = upright). Oracle runs of the shadow (2479/0) are tagged U in the trace and
compared against the native S rows.

Compared: every non-ADC vertex that is on screen (the criterion of `match_vu_gt.py match`). Per (pass, toc, mesh):
max |dX|,|dY| in 1/16 px (GS units), max |dZ| (GS units), max |dS|,|dT| / |Q| (ST relative to Q), max |dRGBA| per byte.
Tolerance: 1 unit XY and Z, RGBA equal (the task's target; the wheels and tyres are not in the dump).

  python -I native/tools/check_xform_vs_oracle.py --dump <dump.txt> [--vsync 2160] [--trace build/native_ref/trace_garage_gt1]

Run from the repository root (it reads game/ for the disc batches). Output: stdout table; nothing is written.
"""
import argparse
import collections
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import match_vu_gt as mg  # noqa: E402

BODY_TOCS = (2474, 2475, 2479)


def read_dump(path):
    rows = {}
    theta = None
    with open(path, 'r', encoding='utf-8') as f:
        for line in f:
            if line.startswith('#'):
                parts = line.split()
                if 'theta_deg' in parts:
                    theta = float(parts[parts.index('theta_deg') + 1])
                continue
            t = line.split()
            if len(t) not in (15, 18):  # 18 = with the native position (px py pz)
                continue
            key = (t[0], int(t[1]), int(t[2]), int(t[3]), int(t[4]), int(t[5]))
            rows[key] = (int(t[6]), int(t[7]), int(t[8]), float(t[9]), float(t[10]),
                         int(float(t[11])), int(float(t[12])), int(float(t[13])), int(float(t[14])))
    return theta, rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--dump', required=True)
    ap.add_argument('--trace', default=mg.TRACE)
    ap.add_argument('--vsync', type=int, default=2160)
    ap.add_argument('--game', default='game')
    ap.add_argument('--verbose', action='store_true')
    ap.add_argument('--materials', action='store_true', help='per sub-part vi09 / prim / qw54 / qw56 / qw53.w summary')
    ap.add_argument('--write-materials', default='', help='write the per sub-part material table (TODO(material) input of --dev-material)')
    a = ap.parse_args(argv)

    theta_dump, rows = read_dump(a.dump)
    print('dump rows %d, theta %s deg' % (len(rows), theta_dump))

    runs = mg.load_runs(a.trace)
    tags = dict(zip([r.idx for r in runs], mg.pass_of(runs)))
    # The trace's vsync tag groups the runs of two turntable frames (audit 11.6): a run belongs to the frame whose angle
    # its own object matrix carries. Upright and mirror view x projection (the mirror pass has its own Zs / Zo).
    V, P_up = mg.param_view_proj()
    P_up = P_up.copy()
    P_up[2, 2] = np.float32(-63.063064575)
    P_up[3, 2] = np.float32(32531.53125)
    P_mir = P_up.copy()
    P_mir[2, 2] = np.float32(-160.902252197)
    P_mir[3, 2] = np.float32(32580.451171875)
    VP = {'U': V.astype(np.float64) @ P_up.astype(np.float64), 'M': V.astype(np.float64) @ P_mir.astype(np.float64)}
    inv = {k: np.linalg.inv(m) for k, m in VP.items()}

    def theta_of(r):
        O = r.vf.astype(np.float64) @ inv[tags[r.idx]]
        return math.degrees(math.atan2(O[0, 2], O[0, 0]))

    in_vsync = [r for r in runs if r.vsync == a.vsync]
    if not in_vsync:
        print('no runs of vsync %d in %s' % (a.vsync, a.trace))
        return 1
    th_all = {r.idx: theta_of(r) for r in in_vsync}
    if theta_dump is None:
        theta_dump = th_all[in_vsync[0].idx]
    frame = [r for r in in_vsync if abs(th_all[r.idx] - theta_dump) < 1e-4]
    th_trace = theta_dump
    print('oracle V%d: %d runs, %d of them at theta %.9f deg (the other frame: %d runs)' % (
        a.vsync, len(in_vsync), len(frame), theta_dump, len(in_vsync) - len(frame)))
    if theta_dump is not None and th_trace is not None and abs(theta_dump - th_trace) > 1e-5:
        print('WARNING: dump theta differs from the oracle frame theta by %.3g deg' % (theta_dump - th_trace))

    # Native batches by (pass, vertex count): the candidates for each oracle packet. The disc matcher (match_vu_gt)
    # only classifies the packet (class, body TOC); the native batch is the candidate that reproduces its vertices best,
    # because neighbouring LOD0 / LOD1 subs can have nearly the same geometry.
    disc = mg.disc_table(a.game)
    cand = collections.defaultdict(list)
    counts = collections.Counter()
    for (ps, toc_, mi_, si_, bi_, vi_) in rows:
        counts[(ps, toc_, mi_, si_, bi_)] += 1
    for key, n in counts.items():
        cand[(key[0], n)].append(key)
    arr = {}
    for key in counts:
        ps, toc_, mi_, si_, bi_ = key
        n = counts[key]
        m = np.zeros((n, 9))
        for vi in range(n):
            m[vi] = rows[(ps, toc_, mi_, si_, bi_, vi)]
        arr[key] = m
    st = collections.defaultdict(collections.Counter)
    mx = collections.defaultdict(lambda: collections.defaultdict(float))
    fits = collections.Counter()
    mat_rows = []
    for r in frame:
        pk = [p for p in mg.packets(r) if p[0] in (0x2C, 0x3C, 0x6C)]
        if not pk:
            continue
        m = mg.match_batch(r, disc)
        if m is None:
            continue
        cls, t, mi, si, bi, off, spread, db = m
        if cls == 'transformed' or t not in BODY_TOCS:
            continue
        tag = tags.get(r.idx, 'U')
        prim, verts = pk[0]
        if len(verts) != r.n:
            st[('?', t, mi)]['skipped_clipped'] += 1
            continue
        # oracle vertex arrays (meaningful only, not ADC)
        ov = np.array([[x, y, z] for (_, _, (x, y, z, w)) in verts], dtype=np.float64)
        ok_mask = np.array([((w >> 15) & 1) == 0 and mg.on_screen(x, y) and not (x in (0, 0xFFFF) or y in (0, 0xFFFF))
                            and z < 16777000 for (_, _, (x, y, z, w)) in verts])
        best = None
        for ps in ((tag, 'S') if tag == 'U' else (tag,)):
            for key in cand.get((ps, r.n), []):
                if key is None:
                    continue
                c = arr[key]
                if ok_mask.sum() == 0:
                    continue
                e = np.maximum(np.abs(c[ok_mask, 0] - ov[ok_mask, 0]), np.abs(c[ok_mask, 1] - ov[ok_mask, 1]))
                ez = np.abs(c[ok_mask, 2] - ov[ok_mask, 2])
                score = float(max(e.max(), ez.max()))
                if best is None or score < best[0]:
                    best = (score, key)
        if best is None:
            fits['no candidate'] += 1
            if a.verbose:
                print('no candidate tag=%s disc=(%d,%d,%d,%d) n=%d cls=%s meaningful=%d' % (tag, t, mi, si, bi, r.n, cls, int(ok_mask.sum())))
            continue
        score, key = best
        mat_rows.append((key, int(r.vi09), prim, tuple(round(float(v), 4) for v in mg.mem_f(r, 54, 1)[0]),
                         round(float(mg.mem_f(r, 56, 1)[0][0]), 4), round(float(mg.mem_f(r, 53, 1)[0][3]), 4), score))
        ps, toc_, mi_, si_, bi_ = key
        name = (ps, toc_, mi_)
        fits['fit<=1' if score <= 1.0 else 'fit>1'] += 1
        if score > 1.0 and a.verbose:
            print('no-fit tag=%s disc=(%d,%d,%d,%d) n=%d best=%s score=%.0f' % (tag, t, mi, si, bi, r.n, key, score))
        s = st[name]
        s['batches'] += 1
        mm = mx[name]
        c = arr[key]
        for k, (stv, rgba, (x, y, z, w)) in enumerate(verts):
            if ((w >> 15) & 1) or not ok_mask[k]:
                continue
            cx, cy, cz, cs, ct, cr, cg, cb, ca = c[k]
            s['meaningful'] += 1
            mm['dxy'] = max(mm['dxy'], abs(cx - x), abs(cy - y))
            mm['dz'] = max(mm['dz'], abs(cz - z))
            q = float(stv[2])
            if prim == 0x3C and q != 0.0:
                mm['dst'] = max(mm['dst'], abs(cs - stv[0]) / abs(q), abs(ct - stv[1]) / abs(q))
            mm['drgba'] = max(mm['drgba'], abs(cr - rgba[0]), abs(cg - rgba[1]), abs(cb - rgba[2]), abs(ca - rgba[3]))
        s['verts'] += r.n
    print('packets: %s' % dict(fits))
    matched_subs = {(k[0], k[1], k[2], k[3]) for (k, _, _, _, _, _, sc) in mat_rows if sc <= 1.0}
    native_subs = collections.Counter((k[0], k[1], k[2], k[3]) for k in arr)
    unmatched = sorted(k for k in native_subs if k not in matched_subs)
    print('native sub-parts without a fitted oracle packet (pass, toc, mesh, sub): %d of %d' % (len(unmatched), len(native_subs)))
    for k in unmatched:
        print('   %s %d/%d sub %d  (%d batches / %d vertices)' % (k[0], k[1], k[2], k[3],
              sum(1 for kk in arr if kk[:4] == k), sum(arr[kk].shape[0] for kk in arr if kk[:4] == k)))
    # Per sub-part material table (the values are constant per sub-part in the trace, see --materials). The key is
    # (toc, mesh, sub); the most common values of the fitted packets are written.
    sub_rows = collections.defaultdict(collections.Counter)
    for key, vi09, prim, q54, q56, q53w, score in mat_rows:
        if score <= 1.0:
            sub_rows[(key[1], key[2], key[3])][(vi09, q54, q56, q53w)] += 1
    if a.write_materials:
        os.makedirs(os.path.dirname(os.path.abspath(a.write_materials)), exist_ok=True)
        with open(a.write_materials, 'w', encoding='utf-8') as f:
            f.write('# toc mesh sub vi09 qw54.r qw54.g qw54.b qw54.a qw56 qw53.w   (from %s, theta %.9f deg; TODO(material))\n'
                    % (os.path.basename(a.trace), theta_dump if theta_dump is not None else float('nan')))
            for k in sorted(sub_rows):
                (vi09, q54, q56, q53w), n = sub_rows[k].most_common(1)[0]
                f.write('%d %d %d %x %.6g %.6g %.6g %.6g %.6g %.6g\n' % (k[0], k[1], k[2], vi09, q54[0], q54[1], q54[2],
                                                                          q54[3], q56, q53w))
        print('materials written: %d sub-parts -> %s' % (len(sub_rows), a.write_materials))
    if a.materials:
        # per native sub-part (pass, toc, mesh, sub): the vi09 / prim / qw54 / qw56 / qw53.w values of its fitted packets
        grp = collections.defaultdict(collections.Counter)
        for key, vi09, prim, q54, q56, q53w, score in mat_rows:
            if score > 1.0:
                continue
            grp[key[:4]][(hex(vi09), hex(prim), q54, q56, q53w)] += 1
        for sub_key in sorted(grp, key=str):
            vals = ', '.join('%s x%d' % (k, n) for k, n in grp[sub_key].most_common(6))
            print('%s/%d/%d sub %d: %s' % (sub_key[0], sub_key[1], sub_key[2], sub_key[3], vals))
    print('%-5s %-6s %-5s %8s %10s %8s %6s %10s %7s' % ('pass', 'toc', 'mesh', 'batches', 'meaningful',
                                                     'maxdXY', 'maxdZ', 'dST/Q', 'dRGBA'))
    worst = 0.0
    for name in sorted(st, key=lambda n: (n[0], n[1], n[2])):
        s, m = st[name], mx[name]
        print('%-5s %-6d %-5d %8d %10d %8.0f %6.0f %10.2e %7.0f' % (name[0], name[1], name[2], s['batches'],
                                                             s['meaningful'], m['dxy'], m['dz'], m['dst'], m['drgba']))
        worst = max(worst, m['dxy'], m['dz'], m['drgba'])
    print('max |dXY|,|dZ|,|dRGBA| over all rows: %.0f' % worst)
    return 0


if __name__ == '__main__':
    sys.exit(main())
