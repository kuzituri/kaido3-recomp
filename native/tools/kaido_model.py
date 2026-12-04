#!/usr/bin/env python3
"""KAIDO 3D model container decoder (read-only prototype).

Reads one 3D model package (car, garage/environment room) straight from BUILD.TOC / BUILD.DAT
through kaido_extract.py and prints a summary: meshes, sub-parts, vertex batches, UNPACK formats,
bounding box, texture bank. Optionally exports positions / UVs / normals to OBJ or JSON under build/.

Spec: native/docs/FORMATS.md section 10 and native/docs/scenes/garage.md.

Usage (run from the repo root, never writes into tracked paths):
  python -I native/tools/kaido_model.py --toc 1395                    # summary of one package
  python -I native/tools/kaido_model.py --car 247                     # list the TOC entries of a car
  python -I native/tools/kaido_model.py --car 247 --lod 0 --obj build/garage_scratch/car247.obj
  python -I native/tools/kaido_model.py --toc 2857 --json build/garage_scratch/room.json

Supported: package container, model chunk (meshes / sub-parts / DMA chain / VIF UNPACK stream of the
"4-slot vertex batch" type: pos V3-32, uv V2-16, normal V3-8, flag S-8), texture bank of the raw
car type (header + indexed image + CLUT) and bank/TIM2 detection. NOT supported: VU1 microcode
semantics (strip break rule is a GUESS), sub-part header GS registers, skinned / animated parts,
sub-types with other UNPACK layouts (reported as 'other' in the summary), CLUT unswizzle check.
Pure Python 3 (struct only); Pillow is used only for --tex-png.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_extract as kx  # noqa: E402

# Car TOC mapping (FACT: FUN_00177E00 + tables 0x397550 / 0x3C6C40, see garage.md section 4).
CAR_TBL = {0: (10, 1, 3, 5, 7, 9), 1: (10, 0, 2, 4, 6, 8), 2: (5, 0, 1, 2, 3, 4)}
ENV_BASE = 2856  # TOC id = 0xB28 + env id (FUN_0017BD40), env ids 0..10; day = 1 (2857), night = 2 (2858)
ELF_NAME = 'SLPM_660.22'
CAR_MODEL_TABLE = 0x3C6C40  # u16 [car id][flag] -> model id (FUN_00314D30), 264 cars


def car_model_id(car_id, game='game', flag=0):
    """Model id of a car-DB id (car record +0x08), read from the game ELF (read-only)."""
    with open(os.path.join(game, ELF_NAME), 'rb') as f:
        f.seek(0x80 + CAR_MODEL_TABLE - 0x100000 + 4 * car_id + 2 * flag)
        return struct.unpack('<H', f.read(2))[0]


def car_toc_ids(model_id):
    """Return (shared_toc, [lod0..lod4 toc]) for a car MODEL id (FACT: FUN_00177E00).

    Model ids < 0x17C come in pairs sharing 11 consecutive TOC entries (parity selects the row);
    ids >= 0x17C own 6 entries each (row 2)."""
    if model_id < 0x17C:
        base, row = (model_id >> 1) * 11 + 0x2A, CAR_TBL[model_id & 1]
    else:
        base, row = (model_id - 0x17C) * 6 + 0x82A + 0x2A, CAR_TBL[2]
    return base + row[0], [base + row[k] for k in range(1, 6)]


class Package:
    """u32 count, u32 offsets[count] (relative to the package start)  -- FUN_00144000."""

    def __init__(self, data):
        self.data = data
        self.count = struct.unpack_from('<I', data, 0)[0]
        self.offs = list(struct.unpack_from('<%dI' % self.count, data, 4)) if self.count < 64 else []

    def chunk(self, i):
        end = self.offs[i + 1] if i + 1 < self.count else len(self.data)
        return self.offs[i], end


UNPACK_FMT = {0: 'S-32', 1: 'S-16', 2: 'S-8', 4: 'V2-32', 5: 'V2-16', 6: 'V2-8', 8: 'V3-32', 9: 'V3-16',
              10: 'V3-8', 12: 'V4-32', 13: 'V4-16', 14: 'V4-8', 15: 'V4-5'}
VIF_NAMES = {0: 'NOP', 1: 'STCYCL', 0x14: 'MSCAL', 0x15: 'MSCALF', 0x17: 'MSCNT', 0x11: 'FLUSH', 0x10: 'FLUSHE',
             0x13: 'FLUSHA', 0x20: 'STMASK', 0x30: 'STROW', 0x31: 'STCOL', 0x4A: 'MPG'}


class Batch:
    """One DMA packet = one VU1 vertex batch."""
    __slots__ = ('n', 'bmin', 'bmax', 'hdr_w', 'pos', 'uv', 'nrm', 'flag', 'layout', 'other', 'end_cmd')

    def __init__(self):
        self.n = 0
        self.bmin = self.bmax = None
        self.hdr_w = 0
        self.pos, self.uv, self.nrm, self.flag = [], [], [], []
        self.layout = []
        self.other = []
        self.end_cmd = None


class SubPart:
    def __init__(self, off, flags, data_off, qwc):
        self.off, self.flags, self.data_off, self.qwc = off, flags, data_off, qwc
        self.batches = []
        self.header = b''


class Mesh:
    def __init__(self, off, flags, index, bmin, bmax, subs):
        self.off, self.flags, self.index, self.bmin, self.bmax, self.subs = off, flags, index, bmin, bmax, subs


def _decode_batches(d, sub):
    """Walk the DMA chain of one sub-part (FACT layout, VIF semantics from the PS2 spec)."""
    o = sub.data_off + 0x30
    end = o + sub.qwc * 16
    cyc = (1, 1)
    while o < end:
        tag = struct.unpack_from('<Q', d, o)[0]
        qwc, tid = tag & 0xFFFF, (tag >> 28) & 7
        po, pe = o + 16, o + 16 + qwc * 16
        b = Batch()
        cur = po
        while cur < pe:
            v = struct.unpack_from('<I', d, cur)[0]
            cur += 4
            cmd, num, imm = (v >> 24) & 0x7F, (v >> 16) & 0xFF, v & 0xFFFF
            if cmd & 0x60 == 0x60:
                fmt = UNPACK_FMT.get(cmd & 0xF, '?')
                comps, bits = (cmd >> 2 & 3) + 1, (32, 16, 8, 5)[cmd & 3]
                nb = (num * 2 if bits == 5 else (num * comps * bits + 31) // 32 * 4) if bits != 5 else ((num * 16 + 31) // 32) * 4
                addr = imm & 0x3FF
                b.layout.append((fmt, num, addr, cyc))
                if fmt == 'V4-32' and addr == 0 and num == 2:
                    q0 = struct.unpack_from('<4f', d, cur)
                    q1 = struct.unpack_from('<3fI', d, cur + 16)
                    b.bmin, b.bmax, b.hdr_w = q0[:3], q1[:3], q1[3]
                    b.n = q1[3] & 0x7FFF
                elif fmt == 'V3-32' and addr % cyc[0] == 2 % cyc[0] and cyc == (4, 1):
                    b.pos = [struct.unpack_from('<3f', d, cur + 12 * i) for i in range(num)]
                elif fmt == 'V2-16' and cyc == (4, 1):
                    b.uv = [struct.unpack_from('<2h', d, cur + 4 * i) for i in range(num)]
                elif fmt == 'V4-16' and cyc == (4, 1) and addr % 4 == 3:
                    b.uv = [struct.unpack_from('<2h', d, cur + 8 * i) for i in range(num)]
                    b.other.append((fmt, num, addr))
                elif fmt == 'V3-8' and cyc == (4, 1):
                    b.nrm = [struct.unpack_from('<3b', d, cur + 3 * i) for i in range(num)]
                elif fmt == 'S-8' and cyc == (4, 1):
                    b.flag = list(d[cur:cur + num])
                else:
                    b.other.append((fmt, num, addr))
                cur = (cur + nb + 3) & ~3
            elif cmd == 1:
                cyc = (imm & 0xFF, imm >> 8)   # (CL, WL)
            elif cmd in (0x14, 0x15, 0x17):
                b.end_cmd = VIF_NAMES[cmd]
            elif cmd == 0x20:
                cur += 4
            elif cmd in (0x30, 0x31):
                cur += 16
            elif cmd == 0x4A:
                raise ValueError('MPG inside a model stream at 0x%x' % (cur - 4))
        sub.batches.append(b)
        o = pe
        if tid in (0, 6, 7):
            break
    return sub


def parse_model(d, c0):
    """Parse model chunk 0 (FUN_001A26B0 / FUN_001A2C40 layout)."""
    u32 = lambda o: struct.unpack_from('<I', d, o)[0]
    tags = d[c0:c0 + 8] + d[c0 + 0x10:c0 + 0x20]
    nrec, nmesh, _, slotb = [u32(c0 + 0x20 + 4 * i) for i in range(4)]
    p = c0 + 0x30 + slotb + nrec * 0x30
    meshes = []
    for mi in range(nmesh):
        fl = u32(p)
        bmin = bmax = None
        subs = []
        size = 0x50
        if fl & 0x10:
            bmin = struct.unpack_from('<3f', d, p + 0x60)
            bmax = struct.unpack_from('<3f', d, p + 0x70)
            nsub = u32(p + 0x5C)
            q = p + 0x80
            for _ in range(nsub):
                fq = u32(q)
                if fq & 0x10000:
                    ex = u32(q + 0xA0)
                    dd, hdr = q + ex + 0xB0, 0xA0 + ex + 0x10
                else:
                    dd, hdr = q + 0xA0, 0xA0
                n = u32(dd + 8)
                sp = SubPart(q, fq, dd, n + 1)
                sp.header = d[q:dd]
                _decode_batches(d, sp)
                subs.append(sp)
                size += hdr + (n + 1) * 0x10 + 0x30
                q = dd + (n + 1) * 0x10 + 0x30
            size += 0x30
        meshes.append(Mesh(p, fl, u32(p + 4), bmin, bmax, subs))
        p += size
    return {'tags': tags, 'nrec': nrec, 'nmesh': nmesh, 'slot_bytes': slotb, 'meshes': meshes, 'end': p}


def parse_texbank(d, c1):
    """Texture bank (FACT, FORMATS 10.4): either a TIM2 file (rooms) or a headerless sequence of TIM2
    picture blocks (cars). Block header = TIM2 picture header (total, clut bytes, image bytes,
    header size u16, clut colours u16, mips, clut type, image type, w, h, TEX0 u64)."""
    if d[c1:c1 + 4] == b'TIM2':
        return {'kind': 'TIM2', 'pics': list(kx.tim2_pictures(d[c1:])), 'base': c1}
    blocks, o = [], c1
    while o + 0x30 <= len(d):
        tot, cl, im = struct.unpack_from('<3I', d, o)
        if tot == 0 or o + tot > len(d) + 0x10:
            break
        hs, ncol = struct.unpack_from('<2H', d, o + 12)
        w, h = struct.unpack_from('<2H', d, o + 0x14)
        tex0 = struct.unpack_from('<Q', d, o + 0x18)[0]
        blocks.append({'offset': o, 'total': tot, 'clut_size': cl, 'img_size': im, 'hdr_size': hs,
                       'clut_colors': ncol, 'psm': (tex0 >> 20) & 0x3F, 'mips': d[o + 0x11],
                       'clut_type': d[o + 0x12], 'img_type': d[o + 0x13], 'width': w, 'height': h,
                       'tex0': tex0})
        o += tot
    return {'kind': 'raw', 'blocks': blocks, 'end': o, 'base': c1}


def write_textures(d, tex, outdir, tag):
    """Decode every block that carries pixels to PNG (needs Pillow). Blocks with img_size 0 are
    reference-only entries (TEX0 only) and are skipped."""
    os.makedirs(outdir, exist_ok=True)
    pics = tex['pics'] if tex['kind'] == 'TIM2' else tex['blocks']
    base = 0 if tex['kind'] == 'TIM2' else 0
    n = 0
    for i, pic in enumerate(pics):
        if not pic['img_size']:
            continue
        data = d[tex['base']:] if tex['kind'] == 'TIM2' else d
        w, h, rgba = kx.decode_tim2_picture(data, pic)
        kx.write_png(os.path.join(outdir, '%s_tex%02d.png' % (tag, i)), w, h, rgba)
        n += 1
    return n


def strips_to_tris(batch):
    """Triangle indices of one batch.

    FACT (all 885 flagged vertices of TOC 1395 checked): when the batch carries an S-8 flag slot that
    contains 254, 255 marks a strip's first two vertices (no kick) and 254 the kicked vertices.
    GUESS: batches without such a slot are one plain strip (alternating winding); real VU1 topology
    for these (strip breaks, see garage.md 7.5) still needs the microcode / a GIF capture.
    """
    n = len(batch.pos)
    use = batch.flag if (batch.flag and 254 in batch.flag) else None
    tris = []
    for i in range(2, n):
        if use is not None and use[i] != 254:
            continue
        a, b, c = i - 2, i - 1, i
        tris.append((a, b, c) if (i & 1) == 0 else (b, a, c))
    return tris


def export_obj(model, path, mesh_filter=None):
    lines = ['# KAIDO model export (scratch, do not commit)']
    base = 1
    for m in model['meshes']:
        if mesh_filter is not None and m.index not in mesh_filter:
            continue
        for si, sp in enumerate(m.subs):
            lines.append('o mesh%d_sub%d' % (m.index, si))
            for b in sp.batches:
                if not b.pos:
                    continue
                for i, p in enumerate(b.pos):
                    lines.append('v %.5f %.5f %.5f' % p)
                    u = b.uv[i] if i < len(b.uv) else (0, 0)
                    lines.append('vt %.5f %.5f' % (u[0] / 4096.0, 1.0 - u[1] / 4096.0))
                    nr = b.nrm[i] if i < len(b.nrm) else (0, 0, 0)
                    lines.append('vn %.4f %.4f %.4f' % tuple(c / 127.0 for c in nr))
                for a, bb, c in strips_to_tris(b):
                    lines.append('f %d/%d/%d %d/%d/%d %d/%d/%d' % tuple(x for k in (a, bb, c) for x in (base + k,) * 3))
                base += len(b.pos)
    with open(path, 'w') as f:
        f.write('\n'.join(lines) + '\n')


def summarize(model, tex, out=sys.stdout):
    P = lambda *a: print(*a, file=out)
    P('tags: %r  nrec=%d nmesh=%d slot_bytes=0x%x  mesh data ends at 0x%x' % (
        model['tags'], model['nrec'], model['nmesh'], model['slot_bytes'], model['end']))
    gmin = [1e9] * 3
    gmax = [-1e9] * 3
    tv = tb = ts = 0
    layouts = {}
    for m in model['meshes']:
        nv = sum(len(b.pos) for sp in m.subs for b in sp.batches)
        tv += nv
        ts += len(m.subs)
        tb += sum(len(sp.batches) for sp in m.subs)
        for sp in m.subs:
            for b in sp.batches:
                key = tuple((f, n if f.startswith('V4') else 'N', a if f.startswith('V4') else a - 2 + 2) for f, n, a, c in b.layout)
                layouts[tuple((f, a) for f, n, a, c in b.layout)] = layouts.get(tuple((f, a) for f, n, a, c in b.layout), 0) + 1
        if m.bmin:
            for k in range(3):
                gmin[k] = min(gmin[k], m.bmin[k])
                gmax[k] = max(gmax[k], m.bmax[k])
        P(' mesh %2d @0x%06x flags=0x%02x subs=%d verts=%d bbox=%s..%s' % (
            m.index, m.off, m.flags, len(m.subs), nv,
            tuple(round(x, 3) for x in m.bmin) if m.bmin else None,
            tuple(round(x, 3) for x in m.bmax) if m.bmax else None))
        for si, sp in enumerate(m.subs[:3]):
            P('    sub %d flags=0x%x qwords=%d batches=%d' % (si, sp.flags, sp.qwc, len(sp.batches)))
    P('totals: meshes=%d subparts=%d batches=%d vertices=%d' % (len(model['meshes']), ts, tb, tv))
    P('model bbox: %s .. %s' % (tuple(round(x, 3) for x in gmin), tuple(round(x, 3) for x in gmax)))
    P('UNPACK layouts (fmt, vu addr) -> batch count:')
    for k, v in sorted(layouts.items(), key=lambda kv: -kv[1]):
        P('   ', v, k)
    if tex:
        pics = tex['pics'] if tex['kind'] == 'TIM2' else tex['blocks']
        P('texture bank (%s): %d blocks' % (tex['kind'], len(pics)))
        for i, b in enumerate(pics):
            P('   tex %d total=0x%x clut=0x%x img=0x%x %dx%d psm=0x%02x colours=%d tex0=0x%016x%s' % (
                i, b['total'], b['clut_size'], b['img_size'], b['width'], b['height'], b['psm'],
                b['clut_colors'], b['tex0'], '' if b['img_size'] else '  (reference only, no pixels)'))


def load(toc_index, game):
    toc = kx.Toc(os.path.join(game, 'BUILD.TOC'))
    with open(os.path.join(game, 'BUILD.DAT'), 'rb') as f:
        return kx.read_entry(f, toc, toc_index), toc


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default='game')
    ap.add_argument('--toc', type=int, help='TOC index of a model package')
    ap.add_argument('--car', type=int, help='car DB id (save car record +0x08, e.g. 247); lists TOC ids, with --lod decodes one')
    ap.add_argument('--model', type=int, help='car MODEL id (after the 0x3C6C40 table), instead of --car')
    ap.add_argument('--lod', type=int, default=0, help='0..4, with --car')
    ap.add_argument('--shared', action='store_true', help='with --car: decode the shared (first) entry instead')
    ap.add_argument('--env', type=int, help='room environment id 0..10 (TOC 2856+id)')
    ap.add_argument('--obj', help='export OBJ (under build/)')
    ap.add_argument('--json', help='export JSON (positions, uv, normals per batch)')
    ap.add_argument('--tex-png', help='directory for decoded texture PNGs (needs Pillow)')
    a = ap.parse_args(argv)
    toc_index = a.toc
    if a.car is not None or a.model is not None:
        mid = a.model if a.model is not None else car_model_id(a.car, a.game)
        sh, lods = car_toc_ids(mid)
        print('car db id %s -> model id %d: shared toc %d, lod toc ids %s' % (a.car, mid, sh, lods))
        if toc_index is None:
            toc_index = sh if a.shared else lods[a.lod]
    if a.env is not None:
        toc_index = ENV_BASE + a.env
    if toc_index is None:
        return 0
    data, toc = load(toc_index, a.game)
    pk = Package(data)
    print('toc %d: %d bytes, package chunks=%d offsets=%s' % (toc_index, len(data), pk.count, [hex(x) for x in pk.offs]))
    model = parse_model(data, pk.offs[0])
    tex = parse_texbank(data, pk.offs[1]) if pk.count > 1 else None
    summarize(model, tex)
    for path in (a.obj, a.json, a.tex_png):
        if path and os.path.abspath(path).startswith(os.path.abspath(os.path.join(HERE, '..'))):
            print('refusing to write inside native/'); return 1
    if a.tex_png and tex:
        print('wrote', write_textures(data, tex, a.tex_png, 'toc%d' % toc_index), 'textures to', a.tex_png)
    if a.obj:
        os.makedirs(os.path.dirname(os.path.abspath(a.obj)), exist_ok=True)
        export_obj(model, a.obj)
        print('wrote', a.obj)
    if a.json:
        import json
        out = []
        for m in model['meshes']:
            for si, sp in enumerate(m.subs):
                for b in sp.batches:
                    out.append({'mesh': m.index, 'sub': si, 'pos': b.pos, 'uv': b.uv, 'nrm': b.nrm, 'flag': b.flag})
        os.makedirs(os.path.dirname(os.path.abspath(a.json)), exist_ok=True)
        with open(a.json, 'w') as f:
            json.dump(out, f)
        print('wrote', a.json)
    return 0


if __name__ == '__main__':
    sys.exit(main())
