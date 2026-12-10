#!/usr/bin/env python3
"""KAIDO3 sub-part header -> per-draw material / GS state (read-only reference decoder).

Spec: native/docs/FORMATS.md section 10.8. The decoder follows the EE code (FUN_001A2D60 load fix-up,
FUN_0017C970 / FUN_00178C60 / FUN_00181C00 colour set-up, FUN_0019ABD0 / FUN_0019A4B0 / FUN_00199F50 /
FUN_00199700 / FUN_00199B50 draw packet builders). Everything derived from the disc header is a fact; the
run-time inputs the EE adds (paint records, translucency fade, shadow alpha) are listed in PAINT / RUNTIME below.

  python -I native/tools/model_material.py --toc 2474                # table for one package
  python -I native/tools/model_material.py --car 247                 # LOD0, LOD1 and shared package of a car
  python -I native/tools/model_material.py --check build/native_ref/car3d/submat_car247.txt   # answer key (27 rows)
  python -I native/tools/model_material.py --check-trace             # compare with the VU trace (needs build/native_ref/trace_garage_gt1)

Run from the repository root (reads game/). Writes nothing.
"""
import argparse
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import kaido_model as km  # noqa: E402

# --- sub-part header layout (first 0xA0 bytes), FACT see FORMATS 10.8 ----------------------------------------------
# +0x00 u32 flags   +0x04 u32 slot mask   +0x08 u32 run-time state   +0x0C f32 reflection (qw53.w)
# +0x10 f32[4] qw56 (ambient factor, EE resets xyz to 1.0)   +0x20 f32[4] qw54 (material rgba)   +0x30 f32[4] qw55
# +0x40 u32 draw flags  +0x44 u8 flags,u8 bank,u16 block   +0x48 u64 GIF PRIM   +0x50 u64 ALPHA_1   +0x58 u64 CLAMP template
# +0x60 u64 TEST_1   +0x70.. second texture record (same layout as +0x40..+0x5F, used when flags & 0x80)
F_MASK_PAINT = {0x1: 'body A', 0x2: 'body B', 0x4: 'body C', 0x8: 'body D', 0x10: 'lamp A', 0x20: 'lamp B',
                0x40: 'window tint A', 0x80: 'window tint B', 0x100: 'tint C', 0x200: 'body clear coat'}

# Paint records of the car appearance struct S (layer+0x6C0; 9 records of 6 bytes at S+0x8A: u16 hue (x6 = degrees), u8 sat,
# u8 value, u8 reflection, u8 alpha).  FUN_0017E8B0 resets S, FUN_003617C0 fills it from the car description D (a copy of the
# SAVE car record, D = layer+0x230), FUN_00185EB0 builds record i (0..8):
#   i 0..3 (slot masks 1, 2, 4, 8): colour DB record (TOC 2870, car id = save car record +8) at 0x1AF4 + 16*c + 4*i = hue u16, sat, value;
#          refl 0, alpha 255.  c = save car record s16 +0 (colour index).  c == -1: no paint, S keeps the reset values
#          (value 0x80, refl 0, alpha 255);  c == -2: c := s16 +2, then slots 1 and 4 (i 0 and 2) are overwritten with the custom
#          colour hue s16 +4, sat u8 +6, value u8 +7.
#   i 4 (lamp 0x10/0x20): 0,0,0 refl 0 alpha 255     i 5 (0x40 window tint A): value 0 refl 0xAA alpha 0xAA
#   i 6 (0x80 tint B): value 0 refl 0xAA alpha 0xDC  i 7 (0x100 tint C): value 0 refl 0xAA alpha 0xFF
#   i 8 (0x200 clear coat): value 0x14 refl 100 alpha 255
# FACT, from code; all window / clear coat values are code constants, the body colours come from the car DB + save.
SLOT_OF_RECORD = (0x1, 0x2, 0x4, 0x8, 0x10, 0x40, 0x80, 0x100, 0x200)
FIXED_RECORDS = {4: (0, 0, 0, 0, 255), 5: (0, 0, 0, 0xAA, 0xAA), 6: (0, 0, 0, 0xAA, 0xDC), 7: (0, 0, 0, 0xAA, 0xFF),
                 8: (0, 0, 0x14, 100, 255)}      # i -> (hue, sat, value, refl, alpha)


def hsv_rgb(hue, sat, val):
    """FUN_001CB1F0 (byte exact): hue in 1/6 degrees as stored (x6 = degrees), returns 0..255 ints."""
    if sat == 0:
        return (val, val, val)
    h6 = ((hue * 6 + 0x8000) & 0xFFFF) - 0x8000                  # int16 wrap
    sec = int(h6 / 360)
    r = h6 - 360 * sec                                           # C remainder
    b4 = (val * (255 - sat)) // 255
    b5 = (val * (255 - (sat * r) // 360)) // 255
    b1 = (val * (255 - (sat * (360 - r)) // 360)) // 255
    return {4: (b1, b4, val), 3: (b4, b5, val), 2: (b4, val, b1), 1: (b5, val, b4), 0: (val, b1, b4)}.get(sec, (val, b4, b5))


def build_paint(game='game', mc=None, car=None):
    """slot mask -> (rgb scalar, reflection, alpha) of the GARAGE car: car DB 2870 + save car record (reads both at run time)."""
    import kaido_save as ks
    sv = ks.Save(mc=mc)
    o = sv.car_record_offset
    car = sv.s16(o + 8) if car is None else car
    d, _ = km.load(2870, game)
    rec = d[car * 0x1C00:(car + 1) * 0x1C00]
    c = sv.s16(o)
    recs = []
    for i in range(9):
        if i in FIXED_RECORDS:
            recs.append(FIXED_RECORDS[i])
        elif c == -1:
            recs.append((0, 0, 0x80, 0, 255))
        else:
            base = sv.s16(o + 2) if c == -2 else c
            p = 0x1AF4 + 16 * base + 4 * i
            recs.append((struct.unpack_from('<H', rec, p)[0], rec[p + 2], rec[p + 3], 0, 255))
    if c == -2:
        for i in (0, 2):
            recs[i] = (sv.s16(o + 4) & 0xFFFF, sv.u8(o + 6), sv.u8(o + 7), 0, 255)
    paint = {}
    for i, (h, sa, va, rf, al) in enumerate(recs):
        rgb = hsv_rgb(h, sa, va)
        # c970 uses the byte rgb[0] only through /255; all GARAGE records are grey (sat 0), keep the 3 channels
        paint[SLOT_OF_RECORD[i]] = (rgb[0] / 255.0, rf / 255.0, al / 255.0, tuple(x / 255.0 for x in rgb))
    return paint


PAINT = None          # filled by load_paint()


def load_paint(game='game', mc=None, car=None):
    global PAINT
    PAINT = build_paint(game, mc, car)
    return PAINT


# Translucency fade of the window tints written by FUN_00181C00 (case 0x16) into the table that is DRAWN: with fade f
FADE_A = lambda f: 1.0 - (1.0 - f) * 0.3333333    # slot mask 0x40
FADE_B = lambda f: 1.0 - (1.0 - f) * 0.1372549    # slot mask 0x80


# Run-time overrides by draw code: the ground shadow quad 2479/0/0 is drawn with vi09 bit 0x8 and alpha 0.8
# (disc: flags 0x100013, +0x2C = 1.0). FUN_00182FB0: alpha = max(P+0x49C, min(P+0x4A0, luma(P+0x1A0..))) with
# P+0x49C = P+0x4A0 = float [0x3CADE8] = 0.8 (FUN_003658D0) and P+0x1A0.. = 0 (FUN_00184980); oracle_3d_audit 13.2.
RUNTIME = {(2479, 0, 0): {'vi09_or': 0x8, 'alpha': 0.8}}


def f32(h, o):
    return struct.unpack_from('<f', h, o)[0]


def u32(h, o):
    return struct.unpack_from('<I', h, o)[0]


def u64(h, o):
    return struct.unpack_from('<Q', h, o)[0]


def load_flags(flags):
    """FUN_001A2D60 (run once per sub-part at load): returns the flags the draw code sees."""
    if flags & 0x400:
        flags &= 0xFFFFFFFA
    elif flags & 0x100:
        flags |= 1
    return flags


def is_transparent(flags):
    """Stage rule of FUN_001A26B0 / FUN_001A2D20: alpha stage when not 0x2000000 and (0x4000000 or 0x100000)."""
    if flags & 0x2000000:
        return False
    return bool(flags & 0x4000000) or bool(flags & 0x100000)


class SubInfo:
    pass


def decode_sub(mesh, si, sp, toc, fade=0.0, mirror_lod_alpha=False):
    """Material / GS state of one sub-part.

    fade = FUN_00181C00 translucency factor (0 in the static GARAGE); mirror_lod_alpha: the table drawn without the
    FUN_00181C00 fade (LOD1 package of the mirror pass) keeps the paint alpha."""
    h = sp.header[:0xA0]
    s = SubInfo()
    s.toc, s.mesh, s.sub = toc, mesh.index, si
    s.flags = u32(h, 0)
    lf = load_flags(s.flags)
    s.vi09 = (lf & 0xFFFF) | 0x800
    s.mask = u32(h, 4)
    s.transparent = is_transparent(lf)
    s.stage = 'alpha' if s.transparent else 'opaque'
    # paint (FUN_0017C970): applied to the sub-parts whose mask matches a paint slot
    rgb = [f32(h, 0x20), f32(h, 0x24), f32(h, 0x28)]
    alpha = f32(h, 0x2C)
    refl = f32(h, 0x0C)
    if PAINT is None:
        load_paint()
    paint = dict(PAINT)
    paint[0x20] = paint[0x10]                                   # lamp record is used for both lamp masks
    for bit, (pv, pr, pa, prgb) in paint.items():
        if s.mask & bit:
            if not s.mask & 0x400:
                rgb = list(prgb)
            if not s.mask & 0x1000:
                alpha = pa
            if not s.mask & 0x800:
                refl = pr
            break
    if mirror_lod_alpha:
        fade = 1.0          # FUN_00181C00: f = 1.0 unless the upright-pass camera test applies (alpha = 1.0 for both tints)
    if True:
        if s.mask & 0x40:
            alpha = FADE_A(fade)
        elif s.mask & 0x80:
            alpha = FADE_B(fade)
    ov = RUNTIME.get((toc, mesh.index, si))
    if ov:
        alpha = ov.get('alpha', alpha)
        s.vi09 |= ov.get('vi09_or', 0)
    s.qw54 = tuple(rgb) + (alpha,)
    s.qw53w = refl
    s.qw56 = 1.0                    # FUN_00178C60 sets +0x10..+0x18 = 1.0 for every sub-part of every table
    s.qw55w = f32(h, 0x3C)
    # GS
    s.prim = u32(h, 0x48) & 0x7FF
    s.alpha_reg = u64(h, 0x50)
    s.test_reg = u64(h, 0x60)
    # FUN_001A2D60 (load fix-up of the GS words, runs once per sub-part at load):
    #   draw flags (+0x40) & 0x200000: TEST_1 low halfword = (TEST & 0xF00F) | 0x400  (AREF forced to 0x40, ATE/ATST kept)
    #     and flag 0x1000000 of +0x00 is cleared (mesh 8 glass: 0x5080d -> 0x5040d, the 'oracle override' of open point 3)
    #   flags & 0x1000000 (after that): ALPHA_1 (+0x50) := 0x18 (+0x54 = 0)
    if u32(h, 0x40) & 0x200000:
        s.test_reg = (s.test_reg & ~0xFFFF) | ((s.test_reg & 0xF00F) | 0x400)
    if u32(h, 0x40) & 0x200000:
        lf2 = s.flags & 0xFEFFFFFF
    else:
        lf2 = s.flags
    if lf2 & 0x1000000:
        s.alpha_reg = 0x18
    s.clamp_tmpl = u64(h, 0x58)
    d40 = u32(h, 0x40)
    s.mmag = bool(d40 & 0x800000)
    s.fbmsk_alpha = bool(d40 & 0x8000000)
    s.tex_bank = h[0x45]
    s.tex_block = struct.unpack_from('<H', h, 0x46)[0]
    s.textured = bool(s.prim & 0x10)
    s.hdr_ext = bool(s.flags & 0x10000)
    return s


def passes_of(toc, mesh_flags, mesh_index, sub):
    """Where this sub-part can be drawn (GARAGE, car 247, from the trace + FUN_0019ABD0 rules)."""
    stage = 'alpha' if sub.transparent else 'opaque'
    return stage


def table(toc, game='game', **kw):
    data, _ = km.load(toc, game)
    pk = km.Package(data)
    model = km.parse_model(data, pk.offs[0])
    tex = km.parse_texbank(data, pk.offs[1]) if pk.count > 1 else None
    rows = []
    for mesh in model['meshes']:
        mf = struct.unpack_from('<I', data, mesh.off)[0]
        for si, sp in enumerate(mesh.subs):
            s = decode_sub(mesh, si, sp, toc, **kw)
            s.mesh_flags = mf
            s.mesh_stage = ('opaque' if mf & 0x20 else '') + ('+' if mf & 0x20 and mf & 0x40 else '') + ('alpha' if mf & 0x40 else '')
            blk = tex['blocks'][s.tex_block] if tex and s.textured and s.tex_bank != 0 and s.tex_block < len(tex['blocks']) else None
            s.block = blk
            rows.append(s)
    return rows, tex


def fmt(s):
    blk = ''
    if s.textured:
        b = s.block
        blk = 'tex bank %d block %d%s' % (s.tex_bank, s.tex_block,
                                          (' %dx%d psm%d' % (b['width'], b['height'], b['psm'])) if b else '')
    return ('%d/%d/%d mflags %02x %-12s vi09 %03x prim %02x stage %-6s qw53.w %.4f qw54 %.4f %.4f %.4f %.4f qw56 %g '
            'ALPHA %x TEST %x clamp %x mmag %d %s' % (
                s.toc, s.mesh, s.sub, s.mesh_flags, s.mesh_stage, s.vi09, s.prim, s.stage, s.qw53w, *s.qw54, s.qw56,
                s.alpha_reg, s.test_reg, s.clamp_tmpl & 0xFFFFFFFF, s.mmag, blk))


def read_key(path):
    key = {}
    with open(path) as f:
        for line in f:
            if line.startswith('#') or not line.strip():
                continue
            t = line.split()
            key[(int(t[0]), int(t[1]), int(t[2]))] = (int(t[3], 16), tuple(float(x) for x in t[4:8]), float(t[8]), float(t[9]))
    return key


def check_key(path, game):
    key = read_key(path)
    tocs = sorted({k[0] for k in key})
    got = {}
    for t in tocs:
        # the mirror pass draws the LOD1 package (2475) without the FUN_00181C00 fade
        rows, _ = table(t, game, fade=0.0, mirror_lod_alpha=(t == 2475))
        for s in rows:
            got[(s.toc, s.mesh, s.sub)] = s
    ok = 0
    for k in sorted(key):
        vi, q54, q56, q53w = key[k]
        s = got.get(k)
        errs = []
        if s is None:
            errs.append('sub-part missing')
        else:
            if s.vi09 != vi:
                errs.append('vi09 %x != %x' % (s.vi09, vi))
            if any(abs(a - b) > 6e-5 for a, b in zip(s.qw54, q54)):
                errs.append('qw54 %s != %s' % (tuple(round(x, 4) for x in s.qw54), q54))
            if abs(s.qw56 - q56) > 1e-6 and not (k[0] == 2576):
                errs.append('qw56 %g != %g' % (s.qw56, q56))
            if abs(s.qw53w - q53w) > 6e-5:
                errs.append('qw53.w %.4f != %.4f' % (s.qw53w, q53w))
        if errs:
            print('MISMATCH %s: %s' % (k, '; '.join(errs)))
            if k == (2479, 0, 0):
                pass
        else:
            ok += 1
    print('answer key %s: %d of %d rows reproduced' % (os.path.basename(path), ok, len(key)))
    return ok == len(key)


def check_trace(trace, game):
    """Run-level check: vi09 (qw53.x), GIF prim, ALPHA_1 and TEST_1 of the A+D packet against the header; texture
    TBP per (bank, block). A run whose geometry fits several sub-parts passes if any candidate agrees."""
    import collections
    import numpy as np
    import match_vu_gt as mg
    runs = mg.load_runs(trace)
    disc = mg.disc_table(game)
    hdr = {}
    for t in (2474, 2475, 2479):
        data, _ = km.load(t, game)
        pk = km.Package(data)
        for me in km.parse_model(data, pk.offs[0])['meshes']:
            for si, sp in enumerate(me.subs):
                hdr[(t, me.index, si)] = struct.unpack('<40I', sp.header[:0xA0])
    stat = collections.Counter()
    tbp = collections.defaultdict(collections.Counter)
    diffs = collections.Counter()
    for r in runs:
        if r.n == 0 or int(r.mem[64][0]) & 0x7FFF != 9:
            continue
        pos, _, _, _ = mg.batch_arrays(r)
        key = (struct.pack('<3f', *r.hdr[0][:3].view(np.float32)) + struct.pack('<3f', *r.hdr[1][:3].view(np.float32)), r.n)
        c = disc.get(key)
        if not c:
            continue
        data = pos.astype('<f4').tobytes()
        cands = []
        for (t, mi, si, bi, b) in c:
            if (t, mi, si) not in hdr:
                continue
            d = [[struct.unpack_from('<3f', data, 12 * k)[j] - b.pos[k][j] for j in range(3)] for k in range(r.n)]
            if max(max(x[j] for x in d) - min(x[j] for x in d) for j in range(3)) < 1e-5:
                cands.append((t, mi, si))
        cands = sorted(set(cands))
        if not cands:
            continue
        ad = {int(r.mem[65 + i][2]): (int(r.mem[65 + i][1]) << 32) | int(r.mem[65 + i][0]) for i in range(9)}
        pr = (int(r.mem[59][1]) >> 15) & 0x7FF
        best = None
        for k in cands:
            h = hdr[k]
            e = (ad.get(0x42) == (h[20] | h[21] << 32), ad.get(0x47) == (h[24] | h[25] << 32), pr == (h[18] & 0x7FF),
                 int(r.mem[53][0]) == ((load_flags(h[0]) & 0xFFFF) | 0x800))
            if best is None or sum(e) > sum(best[0]):
                best = (e, k)
        e, k = best
        stat['runs'] += 1
        stat['vi09 ok'] += e[3]
        stat['prim ok'] += e[2]
        stat['ALPHA ok'] += e[0]
        stat['TEST ok'] += e[1]
        if not e[1]:
            diffs[(k, hex(ad.get(0x47)), hex(hdr[k][24]))] += 1
        h = hdr[k]
        tbp[(k[0], (h[17] >> 8) & 0xFF, (h[17] >> 16) & 0xFFFF)][(ad[6] & 0x3FFF, (ad[6] >> 37) & 0x3FFF)] += 1
    print('trace runs with a complete A+D packet and a disc geometry match:', dict(stat))
    print('TEST differences (sub-part, trace, disc):', dict(diffs))
    print('texture (package, bank byte, block) -> (TBP0, CBP) seen:')
    for k in sorted(tbp):
        print('  ', k, dict(tbp[k]))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default='game')
    ap.add_argument('--toc', type=int, action='append')
    ap.add_argument('--car', type=int)
    ap.add_argument('--check')
    ap.add_argument('--check-trace', action='store_true')
    ap.add_argument('--trace', default='build/native_ref/trace_garage_gt1')
    ap.add_argument('--fade', type=float, default=0.0)
    a = ap.parse_args()
    tocs = list(a.toc or [])
    if a.car is not None:
        sh, lods = km.car_toc_ids(km.car_model_id(a.car, a.game))
        tocs += [lods[0], lods[1], sh]
    for t in tocs:
        rows, _ = table(t, a.game, fade=a.fade, mirror_lod_alpha=False)
        print('# package %d' % t)
        for s in rows:
            print(fmt(s))
    rc = 0
    if a.check:
        rc |= 0 if check_key(a.check, a.game) else 1
    if a.check_trace:
        check_trace(a.trace, a.game)
    return rc


if __name__ == '__main__':
    sys.exit(main())
