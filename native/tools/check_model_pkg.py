#!/usr/bin/env python3
"""Self-check of the native model decoder (native/src/formats/model_pkg.cpp, car_db.cpp) against kaido_model.py.

Runs `kaido_native.exe --selftest-model TOC` for each TOC (JSON written under build/), decodes the same entry with
kaido_model.py, and compares:
  - package chunk count, mesh list (index, flags, bbox), sub-part list (flags, DMA length, raw 0xA0 header hash,
    batch count, sub-part bbox union), batch list (count, header words, bbox min / max xyz, vertex count, layout);
  - first and last vertex of every batch (position, uv, normal, S-8 / V4-8 bytes, raw Y bits, raw V3-16);
  - triangle list of every batch (count and FNV-1a of the index list) against an independent implementation of the
    FORMATS 10.6 ADC rule (kaido_model.strips_to_tris is the old 10.5 guess and is NOT used);
  - texture bank: block list (sizes, PSM, TEX0), pixel hash of every block with pixels (FNV-1a 64 of RGBA8).
Car choice: `kaido_native.exe --selftest-car` against kaido_model.car_model_id / car_toc_ids.

The raw walker below mirrors kaido_model._decode_batches and keeps the bytes that the reference does not keep
(S-8 / V4-8 / V3-16 data, Y bits, header w lane). Tolerance for floats: 1e-5.

Usage (repo root; never writes under native/):
  python -I native/tools/check_model_pkg.py                  # default TOC list
  python -I native/tools/check_model_pkg.py --tocs 2474 2858
Exit code 0 only if every check passes.
"""
import argparse
import json
import os
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_model as km  # noqa: E402
import kaido_extract as kx  # noqa: E402

REPO = os.path.dirname(os.path.dirname(HERE))
DEFAULT_TOCS = [2474, 2475, 2479, 2858, 2579, 2582, 1395]
TOL = 1e-5
FNV_OFF, FNV_PRIME, MASK64 = 1469598103934665603, 1099511628211, (1 << 64) - 1


def fnv1a(data):
    h = FNV_OFF
    for x in data:
        h = ((h ^ x) * FNV_PRIME) & MASK64
    return h


def hex64(v):
    return '%016x' % v


def close(a, b):
    return abs(a - b) <= TOL


def walk_sub(d, dd, qwc):
    """Raw re-walk of one DMA chain (same rules as kaido_model._decode_batches). Returns per-batch dicts."""
    out = []
    o = dd + 0x30
    end = o + qwc * 16
    cl, wl = 1, 1
    while o < end:
        tag = struct.unpack_from('<Q', d, o)[0]
        qw, tid = tag & 0xFFFF, (tag >> 28) & 7
        po, pe = o + 16, o + 16 + qw * 16
        bt = {'slots': [], 'hdr_min': None, 'hdr_max': None, 'hdr_w': None, 'posy_bits': [], 'pos_n': 0,
              's8': None, 'v4_8': None, 'v3_16': None}
        cur = po
        while cur < pe:
            v = struct.unpack_from('<I', d, cur)[0]
            cur += 4
            cmd, num, imm = (v >> 24) & 0x7F, (v >> 16) & 0xFF, v & 0xFFFF
            if cmd & 0x60 == 0x60:
                fmt = cmd & 0xF
                comps = ((cmd >> 2) & 3) + 1
                bits = (32, 16, 8, 5)[cmd & 3]
                nb = ((num * 16 + 31) // 32) * 4 if bits == 5 else ((num * comps * bits + 31) // 32) * 4
                addr = imm & 0x3FF
                v4 = (cl, wl) == (4, 1)
                bt['slots'].append((fmt, num, addr))
                if fmt == 12 and addr == 0 and num == 2:
                    q0 = struct.unpack_from('<4f', d, cur)
                    q1 = struct.unpack_from('<3fI', d, cur + 16)
                    bt['hdr_min'], bt['hdr_max'], bt['hdr_w'] = q0, q1[:3], q1[3]
                elif fmt == 8 and addr % cl == 2 % cl and (cl, wl) == (4, 1):
                    bt['posy_bits'] = [struct.unpack_from('<I', d, cur + 12 * i + 4)[0] for i in range(num)]
                    bt['pos_n'] = num
                elif fmt == 14 and v4:
                    bt['v4_8'] = bytes(d[cur:cur + 4 * num])
                elif fmt == 9 and v4:
                    bt['v3_16'] = [struct.unpack_from('<3h', d, cur + 6 * i) for i in range(num)]
                elif fmt == 2 and v4:  # S-8 is code 2 (vn 0, vl 2); code 0 is S-32
                    bt['s8'] = bytes(d[cur:cur + num])
                cur = (cur + nb + 3) & ~3
            elif cmd == 1:
                cl, wl = imm & 0xFF, imm >> 8
            elif cmd == 0x20:
                cur += 4
            elif cmd in (0x30, 0x31):
                cur += 16
        out.append(bt)
        o = pe
        if tid in (0, 6, 7):
            break
    return out


def strips_rule(bt, n, winding, posy):
    """FORMATS 10.6 ADC rule, written independently of model_pkg.cpp."""
    flag_slot = bt['s8'] is not None  # V4-8 is RGBA colour in this data, not a strip flag
    tris = []
    for i in range(2, n):
        if flag_slot:
            bit = bt['s8'][i] & 1
        else:
            bit = posy[i] & 1
        if bit:
            continue
        a, b, c = i - 2, i - 1, i
        if i & 1:
            a, b = b, a
        if winding < 0:
            b, c = c, b
        tris += [a, b, c]
    return tris


class Report:
    def __init__(self):
        self.fails = []
        self.counts = {}

    def check(self, ok, what):
        if not ok:
            self.fails.append(what)
        return ok

    def add(self, key, n=1):
        self.counts[key] = self.counts.get(key, 0) + n


def run_exe(exe, args, out_path):
    cmd = [exe] + args + ['--out', out_path]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
    if r.returncode != 0:
        raise RuntimeError('kaido_native failed (%d): %s %s' % (r.returncode, r.stderr.strip(), r.stdout.strip()))
    with open(out_path, encoding='utf-8') as f:
        return json.load(f)


def check_toc(exe, game, toc, outdir, rep):
    tag = 'TOC %d' % toc
    cj = run_exe(exe, ['--selftest-model', str(toc), '--game', game], os.path.join(outdir, 'toc%d.json' % toc))
    data, _ = km.load(toc, game)
    pk = km.Package(data)
    model = km.parse_model(data, pk.offs[0])
    tex = km.parse_texbank(data, pk.offs[1]) if pk.count > 1 else None

    ok = rep.check(cj['toc'] == toc and cj['bytes'] == len(data), tag + ' size')
    ok &= rep.check(len(cj['chunks']) == pk.count and [c['offset'] for c in cj['chunks']] == pk.offs,
                    tag + ' chunk offsets')
    cm = cj['model']
    ok &= rep.check(len(cm['meshes']) == len(model['meshes']) and cm['nmesh'] == model['nmesh'], tag + ' mesh count')
    n_subs = n_batches = n_verts = n_tris = 0
    for mi, (cmesh, pm) in enumerate(zip(cm['meshes'], model['meshes'])):
        ok &= rep.check(cmesh['index'] == pm.index and cmesh['offset'] == pm.off and
                        int(cmesh['flags'], 16) == pm.flags, '%s mesh %d id/offset/flags' % (tag, mi))
        if pm.bmin:
            ok &= rep.check(all(close(cmesh['bmin'][k], pm.bmin[k]) and close(cmesh['bmax'][k], pm.bmax[k])
                                for k in range(3)), '%s mesh %d bbox' % (tag, mi))
        ok &= rep.check(len(cmesh['subs']) == len(pm.subs), '%s mesh %d sub count' % (tag, mi))
        for si, (cs, ps) in enumerate(zip(cmesh['subs'], pm.subs)):
            n_subs += 1
            where = '%s mesh %d sub %d' % (tag, mi, si)
            ok &= rep.check(int(cs['flags'], 16) == ps.flags and cs['qwc'] == ps.qwc, where + ' flags/qwc')
            ok &= rep.check(cs['header_bytes'] == len(ps.header) and cs['header_fnv1a64'] == hex64(fnv1a(ps.header)),
                            where + ' raw header bytes')
            ok &= rep.check(cs['batch_count'] == len(ps.batches) == len(cs['batches']), where + ' batch count')
            walk = walk_sub(data, ps.data_off, ps.qwc)
            ok &= rep.check(len(walk) == len(ps.batches), where + ' walker batch count')
            sub_verts = sub_tris = 0
            union = None
            for bi, (cb, pb, wb) in enumerate(zip(cs['batches'], ps.batches, walk)):
                w = '%s batch %d' % (where, bi)
                n = len(pb.pos)
                sub_verts += n
                n_batches += 1
                ok &= rep.check(cb['n'] == n, w + ' vertex count')
                ok &= rep.check(cb['layout'] == ','.join('%s@%d' % (km_name(f), a) for f, _, a in wb['slots']),
                                w + ' layout')
                if wb['hdr_min'] is not None:
                    ok &= rep.check(cb['count'] == pb.n and cb['bmax_w'] == wb['hdr_w'], w + ' header count')
                    ok &= rep.check(all(close(cb['bmin'][k], pb.bmin[k]) and close(cb['bmax'][k], pb.bmax[k])
                                        for k in range(3)), w + ' batch bbox')
                    ok &= rep.check(close(cb['bmin'][3], wb['hdr_min'][3]) or cb['bmin'][3] == wb['hdr_min'][3],
                                    w + ' header w')
                    winding = -1 if wb['hdr_min'][3] == -1.0 else 1
                    ok &= rep.check(cb['winding'] == winding, w + ' winding')
                    rep.add('batches_with_header')
                    if winding < 0:
                        rep.add('batches_flipped')
                    lo = [min(a, b) for a, b in zip(union[0], wb['hdr_min'][:3])] if union else list(wb['hdr_min'][:3])
                    hi = [max(a, b) for a, b in zip(union[1], wb['hdr_max'])] if union else list(wb['hdr_max'])
                    union = (lo, hi)
                else:
                    winding = 1
                    ok &= rep.check(cb['winding'] == 1, w + ' winding without header')
                posy = [b for b in wb['posy_bits']]
                tris = strips_rule(wb, n, winding, posy)
                sub_tris += len(tris) // 3
                ok &= rep.check(cb['tris'] == len(tris) // 3, w + ' triangle count')
                blob = b''.join(struct.pack('<I', t) for t in tris)
                ok &= rep.check(cb['tri_fnv'] == hex64(fnv1a(blob)), w + ' triangle index hash')
                if n:
                    first = cb['first']
                    last = cb['last']
                    ok &= rep.check(compare_first_last(rep, w + ' first', first, pb, 0, wb), w + ' first vertex')
                    ok &= rep.check(compare_first_last(rep, w + ' last', last, pb, n - 1, wb), w + ' last vertex')
                    if wb['posy_bits']:
                        ok &= rep.check(first['posy_bits'] == '%08x' % wb['posy_bits'][0], w + ' posy bits first')
                        ok &= rep.check(last['posy_bits'] == '%08x' % wb['posy_bits'][n - 1], w + ' posy bits last')
                    rep.add('vertices_checked', 2)
            if union is not None:
                ok &= rep.check(cs['bbox_union'] is not None and all(
                    close(cs['bbox_union'][0][k], union[0][k]) and close(cs['bbox_union'][1][k], union[1][k])
                    for k in range(3)), where + ' sub bbox union')
            ok &= rep.check(cs['verts'] == sub_verts and cs['tris'] == sub_tris, where + ' sub totals')
            n_verts += sub_verts
            n_tris += sub_tris
    ok &= rep.check(cj['totals']['batches'] == n_batches and cj['totals']['verts'] == n_verts
                    and cj['totals']['tris'] == n_tris and cj['totals']['subparts'] == n_subs, tag + ' totals')

    # texture bank
    ctex = cj['textures']
    want_kind = 'none' if tex is None else ('tim2' if tex['kind'] == 'TIM2' else 'raw')
    ok &= rep.check(ctex['kind'] == want_kind, tag + ' texture bank kind')
    if tex is not None:
        pics = tex['pics'] if tex['kind'] == 'TIM2' else tex['blocks']
        bank_data = data[pk.offs[1]:] if tex['kind'] == 'TIM2' else data
        ok &= rep.check(len(ctex['blocks']) == len(pics), tag + ' texture block count')
        for i, (cb, pb) in enumerate(zip(ctex['blocks'], pics)):
            w = '%s tex %d' % (tag, i)
            ok &= rep.check((cb['total'], cb['clut_size'], cb['img_size'], cb['w'], cb['h'], cb['psm'], cb['clut_colors'])
                            == (pb['total'], pb['clut_size'], pb['img_size'], pb['width'], pb['height'], pb['psm'],
                                pb['clut_colors']), w + ' header fields')
            ok &= rep.check(int(cb['tex0'], 16) == pb['tex0'], w + ' TEX0')
            ok &= rep.check(cb['has_pixels'] == (pb['img_size'] != 0), w + ' has pixels')
            if pb['img_size']:
                tw, th, rgba = kx.decode_tim2_picture(bank_data, pb)
                ok &= rep.check(cb['rgba_bytes'] == len(rgba) and cb['rgba_fnv1a64'] == hex64(fnv1a(rgba)),
                                w + ' RGBA8 hash')
                rep.add('texture_hashes_checked')
    status = 'PASS' if ok else 'FAIL'
    print('%s: %s  meshes %d subparts %d batches %d verts %d tris %d textures %d (%s)' % (
        tag, status, len(cm['meshes']), n_subs, n_batches, n_verts, n_tris, len(ctex['blocks']), ctex['kind']))
    return ok


def km_name(fmt):
    return km.UNPACK_FMT.get(fmt, '?')


def compare_first_last(rep, tag, cv, pb, idx, wb):
    """cv: C++ vertex JSON; pb: kaido_model batch; wb: walker batch."""
    ok = True
    for k in range(3):
        ok &= rep.check(close(cv['pos'][k], pb.pos[idx][k]), '%s pos[%d]' % (tag, k))
    if pb.uv:
        for k in range(2):
            ok &= rep.check(close(cv['uv'][k], pb.uv[idx][k] / 4096.0), '%s uv[%d]' % (tag, k))
    if pb.nrm:
        for k in range(3):
            ok &= rep.check(close(cv['nrm'][k], pb.nrm[idx][k] / 127.0), '%s nrm[%d]' % (tag, k))
    if pb.flag:
        ok &= rep.check(cv['flag'] == [pb.flag[idx]] * 4, '%s S-8 flag' % tag)
    if wb['v4_8'] is not None:
        ok &= rep.check(cv['flag'] == list(wb['v4_8'][4 * idx:4 * idx + 4]), '%s V4-8 bytes' % tag)
    if wb['v3_16'] is not None:
        ok &= rep.check(cv['nrm16'] == list(wb['v3_16'][idx]), '%s V3-16' % tag)
    return ok


def check_car(exe, game, rep, outdir):
    """Car 247 (save snapshot and --car-id) against kaido_model.car_model_id / car_toc_ids."""
    ok = True
    mc = os.path.join(REPO, 'build', 'native_ref', 'save_snapshot', 'mc0')
    cases = [('save', ['--selftest-car', '--game', game, '--memcard', mc])]
    cases += [('car 247', ['--selftest-car', '--game', game, '--car-id', '247'])]
    cases += [('car 0', ['--selftest-car', '--game', game, '--car-id', '0'])]
    cases += [('car 263', ['--selftest-car', '--game', game, '--car-id', '263'])]
    for name, args in cases:
        cj = run_exe(exe, args, os.path.join(outdir, 'car_%s.json' % name.replace(' ', '_')))
        py_model = km.car_model_id(cj['car_id'], game)
        py_shared, py_lods = km.car_toc_ids(py_model)
        same = (cj['model_id'] == py_model and cj['shared'] == py_shared and cj['lod'] == py_lods
                and cj['room_env1'] == 2857 and cj['room_env2'] == 2858)
        ok &= rep.check(same, 'car %s' % name)
        print('car (%s): car id %d -> model %d, shared %d, lod %s  [%s]' % (
            name, cj['car_id'], cj['model_id'], cj['shared'], cj['lod'], 'PASS' if same else 'FAIL'))
        if name == 'save':
            ok &= rep.check(cj['car_id'] == 247 and cj['model_id'] == 437 and cj['lod'] == [2474, 2475, 2476, 2477, 2478]
                            and cj['shared'] == 2479, 'save car: expected 247 -> 437, TOC 2474..2479')
    return ok


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--exe', default=os.path.join(REPO, 'build', 'native', 'Release', 'kaido_native.exe'))
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--tocs', type=int, nargs='*', default=DEFAULT_TOCS)
    ap.add_argument('--outdir', default=os.path.join(REPO, 'build', 'native', 'selftest_json'))
    a = ap.parse_args(argv)
    os.makedirs(a.outdir, exist_ok=True)
    rep = Report()
    results = {}
    for toc in a.tocs:
        try:
            results[toc] = check_toc(a.exe, a.game, toc, a.outdir, rep)
        except Exception as e:  # report and continue with the next TOC
            results[toc] = False
            rep.fails.append('TOC %d: exception %s' % (toc, e))
            print('TOC %d: EXCEPTION %s' % (toc, e))
    car_ok = check_car(a.exe, a.game, rep, a.outdir)
    print('counts:', rep.counts)
    if rep.fails:
        print('first failures:')
        for f in rep.fails[:30]:
            print('  -', f)
    all_ok = all(results.values()) and car_ok and not rep.fails
    print('RESULT: %s' % ('ALL PASS' if all_ok else 'FAIL'))
    return 0 if all_ok else 1


if __name__ == '__main__':
    sys.exit(main())
