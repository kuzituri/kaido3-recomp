#!/usr/bin/env python3
"""Rebuild the KAIDO memory-card "LOAD SYSTEM DATA" screen (screen A, frames 52-168) and compare.

Recipe (native/docs/FORMATS.md section 4b):
  1. Upload: each host->local transfer (GS BITBLTBUF/TRXPOS/TRXREG + bytes) is written into a 4 MiB VRAM
     model with the GS page/block addressing. Bytes come from the disc: a chunk is (TOC index, offset) of the
     decompressed entry (kaido_extract.read_entry). Chunks with no disc source are read from a constant blob
     (open item, see 4b.6).
  2. CLUT: a TEX0/TEX2 write with CLD loads the 16/256-entry CT32 palette at write time (CLD semantics of
     GSGlBackend::MirrorLoadClut; cld 4/5 use the cbp latch).
  3. Draws: sprites (PRIM 6) and triangles (PRIM 4, one triangle per record) are rasterised in order into
     the CT32 frame buffers (FBP 0, 140, 210). Coverage, texel sampling, TFX, ALPHA blend and TEST follow
     gs_cpu_backend.cpp (the GL backend is integer-identical for these cases).
  4. Display: frame f = state after vsync f+11. Even rows = field fbp 210 (row y -> frame row 2y),
     odd rows = field fbp 140 (row y -> frame row 2y+1), both 224 rows x 640.
  5. Fades are black overlays (ALPHA 0x44, source (0,0,0,A)) inside the draw list (4b.4).

The draw list and the upload table are constants derived from the GS trace (build/native_ref/load/).
They are the only non-disc inputs besides the blob. See native/docs/FORMATS.md section 4b.

Usage:
  python -I native/tools/compose_load.py --game game --table
  python -I native/tools/compose_load.py --game game --out <dir> [--frame 52 100 ...]
"""
import argparse
import json
import math
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_extract as k  # noqa: E402

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
HDR = os.path.join(REPO, 'PS2Recomp', 'ps2xRuntime', 'include', 'runtime', 'gs')
LOAD_DIR = os.path.join(REPO, 'build', 'native_ref', 'load')
FRAME_FIRST, FRAME_LAST = 52, 168
FIELD_OFFSET = 11          # presented frame f shows the state after vsync f + 11
VRAM_BYTES = 4 << 20


# ---- GS addressing tables (parsed from the runtime headers, as build/native_ref/gs_decode.py) ----
def _table(path, name):
    src = open(os.path.join(HDR, path), encoding='utf-8').read()
    m = re.search(name + r'\s*\[\d+\]\[\d+\]\s*=\s*\{(.*?)\};', src, re.S)
    rows = re.findall(r'\{([^{}]*)\}', m.group(1))
    return np.array([[int(v) for v in r.split(',') if v.strip()] for r in rows], dtype=np.int64)


BT32 = _table('ps2_gs_psmct32.h', 'blockTable32')
CT32 = _table('ps2_gs_psmct32.h', 'columnTable32')
BT4 = _table('ps2_gs_psmt4.h', 'blockTable4')
CT4 = _table('ps2_gs_psmt4.h', 'columnTable4')
BT8 = _table('ps2_gs_psmt8.h', 'blockTable8')
CT8 = _table('ps2_gs_psmt8.h', 'columnTable8')
BT16 = np.array([[0, 2, 8, 10], [1, 3, 9, 11], [4, 6, 12, 14], [5, 7, 13, 15],
                 [16, 18, 24, 26], [17, 19, 25, 27], [20, 22, 28, 30], [21, 23, 29, 31]], dtype=np.int64)
CT16 = np.array([[0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27],
                 [4, 6, 12, 14, 20, 22, 28, 30, 5, 7, 13, 15, 21, 23, 29, 31]], dtype=np.int64)


def a_ct32(bp, bw, x, y):
    ppr = bw if bw else 1
    page = (bp >> 5) + (y >> 5) * ppr + (x >> 6)
    bid = (bp & 31) + BT32[(y >> 3) & 3, (x >> 3) & 7]
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + CT32[y & 7, x & 7] * 4


def a_t4(bp, bw, x, y):
    """Nibble index: byte = n >> 1, low nibble when n is even."""
    ppr = (bw >> 1) or 1
    page = (bp >> 5) + (y >> 7) * ppr + (x >> 7)
    bid = (bp & 31) + BT4[(y >> 4) & 7, (x >> 5) & 3]
    return (page << 14) + ((bid >> 5) << 14) + (bid & 31) * 512 + CT4[y & 15, x & 31]


def a_t8(bp, bw, x, y):
    ppr = (bw >> 1) or 1
    page = (bp >> 5) + (y >> 6) * ppr + (x >> 7)
    bid = (bp & 31) + BT8[(y >> 4) & 3, (x >> 4) & 7]
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + CT8[y & 15, x & 15]


def a_ct16(bp, bw, x, y):
    ppr = bw if bw else 1
    page = (bp >> 5) + (y >> 6) * ppr + (x >> 6)
    bid = (bp & 31) + BT16[(y >> 3) & 7, (x >> 4) & 3]
    return (page << 13) + ((bid >> 5) << 13) + (bid & 31) * 256 + ((y >> 1) & 3) * 64 + CT16[y & 1, x & 15] * 2


BYTES_PER_PIXEL = {0: 4, 2: 2, 19: 1, 20: 0.5}


class Vram:
    def __init__(self):
        self.m = np.zeros(VRAM_BYTES, dtype=np.uint8)

    def read_ct32(self, bp, bw, x, y):
        a = a_ct32(bp, bw, x, y)
        m = self.m
        return (m[a].astype(np.int64) | (m[a + 1].astype(np.int64) << 8) |
                (m[a + 2].astype(np.int64) << 16) | (m[a + 3].astype(np.int64) << 24))

    def write_ct32(self, bp, bw, x, y, val):
        a = a_ct32(bp, bw, x, y)
        m = self.m
        for k in range(4):
            m[a + k] = (val >> (8 * k)) & 0xFF

    def read_t4(self, bp, bw, x, y):
        n = a_t4(bp, bw, x, y)
        return (self.m[n >> 1].astype(np.int64) >> ((n & 1) * 4)) & 0xF

    def read_t8(self, bp, bw, x, y):
        return self.m[a_t8(bp, bw, x, y)].astype(np.int64)

    def host_write(self, dbp, dbw, dpsm, dsax, dsay, rrw, rrh, data):
        n = rrw * rrh
        ys, xs = np.divmod(np.arange(n), rrw)
        X, Y = xs + dsax, ys + dsay
        if dpsm == 0:
            vals = np.frombuffer(data[:n * 4], dtype='<u4').astype(np.int64)
            self.write_ct32(dbp, dbw, X, Y, vals)
        elif dpsm == 20:
            raw = np.frombuffer(data, dtype=np.uint8)
            vals = np.zeros(n, dtype=np.uint8)
            vals[0::2] = raw[: (n + 1) // 2] & 0xF
            vals[1::2] = (raw[: n // 2] >> 4) & 0xF
            nib = a_t4(dbp, dbw, X, Y)
            byte = nib >> 1
            odd = (nib & 1).astype(bool)
            m0 = ~odd
            self.m[byte[m0]] = (self.m[byte[m0]] & 0xF0) | vals[m0]
            m1 = odd
            self.m[byte[m1]] = (self.m[byte[m1]] & 0x0F) | (vals[m1] << 4)
        elif dpsm == 19:
            self.m[a_t8(dbp, dbw, X, Y)] = np.frombuffer(data[:n], dtype=np.uint8)
        elif dpsm == 2:
            vals = np.frombuffer(data[:n * 2], dtype='<u2').astype(np.int64)
            a = a_ct16(dbp, dbw, X, Y)
            self.m[a] = (vals & 0xFF).astype(np.uint8)
            self.m[a + 1] = (vals >> 8).astype(np.uint8)
        else:
            raise ValueError('unsupported host format %d' % dpsm)


class Clut:
    """CLUT cache (CT32 palette, 256 entries) plus the CLD cbp latches of the GL/CPU backends."""

    def __init__(self):
        self.entries = np.zeros(256, dtype=np.int64)
        self.latch = [None, None]

    def load(self, vram, cbp, csm, csa, psm):
        four = psm in (20, 36, 44)
        base = (csa & 0xF) << 4
        # LoadClutUnlocked: CT32 CSM1 8-bit loads entries base..255 only (loadCsm1Suffix).
        first = base if (csm == 0 and not four) else 0
        for e in range(first, 16 if four else 256):
            if csm == 0:
                s = (e & ~0x18) | ((e & 0x08) << 1) | ((e & 0x10) >> 1)
                x, y = s & 0xF, s >> 4
            else:
                x, y = e, 0
            v = vram.read_ct32(cbp, 1, np.array([x]), np.array([y]))[0]
            if csm == 0 and not four:
                dest = e
            else:
                dest = base + e
            self.entries[dest & 0xFF] = v

    def write_event(self, vram, ev):
        """Apply CLD semantics of one TEX0/TEX2 write (GSGlBackend::MirrorLoadClut)."""
        if ev['psm'] not in (19, 20, 36, 44, 27) or ev['cpsm'] != 0:
            return
        cld, cbp = ev['cld'], ev['cbp']
        if cld in (0, 6, 7):
            return
        if cld == 4:
            if self.latch[0] == cbp:
                return
            self.latch[0] = cbp
        elif cld == 5:
            if self.latch[1] == cbp:
                return
            self.latch[1] = cbp
        elif cld == 2:
            self.latch[0] = cbp
        elif cld == 3:
            self.latch[1] = cbp
        self.load(vram, cbp, ev['csm'], ev['csa'], ev['psm'])


def wrap(c, size, mode, rmin, rmax):
    if mode == 0:
        return c & (size - 1)
    if mode == 1:
        return np.clip(c, 0, size - 1)
    if mode == 2:
        return np.minimum(np.maximum(c, rmin), rmax)
    if mode == 3:
        return (c & rmin) | rmax
    return c


def combine(tcc, tfx, vr, vg, vb, va, tr, tg, tb, ta):
    has_a = tcc != 0
    if tfx == 0:
        r = np.clip((tr * vr) >> 7, 0, 255)
        g = np.clip((tg * vg) >> 7, 0, 255)
        b = np.clip((tb * vb) >> 7, 0, 255)
        a = np.where(has_a, np.clip((ta * va) >> 7, 0, 255), va)
    elif tfx == 1:
        r, g, b = tr, tg, tb
        a = np.where(has_a, ta, va)
    elif tfx in (2, 3):
        r = np.clip(((tr * vr) >> 7) + va, 0, 255)
        g = np.clip(((tg * vg) >> 7) + va, 0, 255)
        b = np.clip(((tb * vb) >> 7) + va, 0, 255)
        a = np.where(has_a, np.clip(ta + va, 0, 255), va) if tfx == 2 else np.where(has_a, ta, va)
    else:
        r, g, b = tr, tg, tb
        a = np.where(has_a, ta, va)
    return r, g, b, a


def passes_alpha(test, alpha):
    if not (test & 1):
        return np.ones_like(alpha, dtype=bool)
    atst = (test >> 1) & 7
    aref = (test >> 4) & 0xFF
    al = alpha.astype(np.int64)
    ops = {0: np.zeros_like(al, dtype=bool), 1: np.ones_like(al, dtype=bool), 2: al < aref,
           3: al <= aref, 4: al == aref, 5: al >= aref, 6: al > aref, 7: al != aref}
    return ops[atst]


class Disc:
    """Decompressed TOC entries, cached."""

    def __init__(self, game):
        self.toc = k.Toc(os.path.join(game, 'BUILD.TOC'))
        self.dat = open(os.path.join(game, 'BUILD.DAT'), 'rb')
        self.cache = {}

    def entry(self, idx):
        if idx not in self.cache:
            self.cache[idx] = k.read_entry(self.dat, self.toc, idx)
        return self.cache[idx]


class Composer:
    def __init__(self, table, blob, disc):
        self.events = table['events']
        self.blob = blob
        self.disc = disc
        self.vram = Vram()
        self.clut = Clut()
        self.stats = dict(uploads=0, disc_chunks=0, blob_chunks=0, draws=0, skipped=0)

    def _transfer(self, ev):
        parts = []
        for ch in ev['chunks']:
            if 'src' in ch:
                toc_idx, start = ch['src']
                parts.append(self.disc.entry(toc_idx)[start:start + ch['size']])
                self.stats['disc_chunks'] += 1
            else:
                off, size = ch['blob']
                parts.append(self.blob[off:off + size])
                self.stats['blob_chunks'] += 1
        data = b''.join(bytes(p) for p in parts)
        self.vram.host_write(ev['dbp'], ev['dbw'], ev['dpsm'], ev['dsax'], ev['dsay'], ev['rrw'], ev['rrh'], data)
        self.stats['uploads'] += 1

    def _texel(self, d, tu, tv):
        tw, th = 1 << d['tw'], 1 << d['th']
        clamp = d['clamp']
        tu = wrap(tu, tw, clamp & 3, (clamp >> 4) & 0x3FF, (clamp >> 14) & 0x3FF)
        tv = wrap(tv, th, (clamp >> 2) & 3, (clamp >> 24) & 0x3FF, (clamp >> 34) & 0x3FF)
        tbp, tbw, psm = d['tbp0'], d['tbw'], d['tpsm']
        if psm == 20:
            idx = self.vram.read_t4(tbp, tbw, tu, tv)
            base = (d['csa'] & 0xF) << 4
            raw = self.clut.entries[(base + idx) & 0xFF]
        elif psm == 19:
            idx = self.vram.read_t8(tbp, tbw, tu, tv)
            base = (d['csa'] & 0xF) << 4
            if d['csm'] == 0:
                ci = np.minimum((idx & 0xF0) + base, 240) + (idx & 0x0F)
            else:
                ci = (base + idx) & 0xFF
            raw = self.clut.entries[ci & 0xFF]
        else:
            raw = self.vram.read_ct32(tbp, tbw, tu, tv)
        return raw & 0xFF, (raw >> 8) & 0xFF, (raw >> 16) & 0xFF, (raw >> 24) & 0xFF

    def _texel_linear(self, d, fu, fv):
        su = fu / 16.0 - 0.5
        sv = fv / 16.0 - 0.5
        u0 = np.floor(su).astype(np.int64)
        v0 = np.floor(sv).astype(np.int64)
        wx = np.clip(np.floor((su - u0) * 256.0 + 0.5).astype(np.int64), 0, 256)
        wy = np.clip(np.floor((sv - v0) * 256.0 + 0.5).astype(np.int64), 0, 256)
        c = [self._texel(d, u0, v0), self._texel(d, u0 + 1, v0),
             self._texel(d, u0, v0 + 1), self._texel(d, u0 + 1, v0 + 1)]
        w = [(256 - wx) * (256 - wy), wx * (256 - wy), (256 - wx) * wy, wx * wy]
        return tuple((sum(c[i][ch] * w[i] for i in range(4)) + 32768) >> 16 for ch in range(4))

    def _write(self, d, test, alpha, X, Y, r, g, b, a):
        """WritePixel for CT32 frame buffers: alpha test with AFAIL, ALPHA blend, no Z, no DATE, FBMSK 0."""
        fbp_blk = d['fbp'] * 32
        fbw = max(d['fbw'], 1)
        pa = passes_alpha(test, a)
        afail = (test >> 12) & 3
        write_rgb = pa.copy()
        write_a = pa.copy()
        if afail == 1:
            write_rgb |= ~pa
            write_a |= ~pa
        elif afail == 3:
            write_rgb |= ~pa
        sel = write_rgb
        if not sel.any():
            return
        X, Y, r, g, b, a, wa = X[sel], Y[sel], r[sel], g[sel], b[sel], a[sel], write_a[sel]
        dst = self.vram.read_ct32(fbp_blk, fbw, X, Y)
        dr, dg, db, da = dst & 0xFF, (dst >> 8) & 0xFF, (dst >> 16) & 0xFF, (dst >> 24) & 0xFF
        if d['abe']:
            asel, bsel, csel, dsel = alpha & 3, (alpha >> 2) & 3, (alpha >> 4) & 3, (alpha >> 6) & 3
            fix = (alpha >> 32) & 0xFF
            cA = np.where(csel == 0, a, np.where(csel == 1, da, fix))

            def pick(s, cs, cd):
                return np.where(s == 0, cs, np.where(s == 1, cd, 0))

            def blend(cs, cd):
                return np.clip((((pick(asel, cs, cd) - pick(bsel, cs, cd)) * cA) >> 7) + pick(dsel, cs, cd), 0, 255)
            r, g, b = blend(r, dr), blend(g, dg), blend(b, db)
        na = np.where(wa, a, da)
        out = (r & 0xFF) | ((g & 0xFF) << 8) | ((b & 0xFF) << 16) | ((na & 0xFF) << 24)
        self.vram.write_ct32(fbp_blk, fbw, X, Y, out)

    def _sprite(self, d):
        v0, v1 = d['verts'][0], d['verts'][1]
        ofx, ofy = d['ofx'] / 16.0, d['ofy'] / 16.0
        ax, bx = v0[0] / 16.0 - ofx, v1[0] / 16.0 - ofx
        ay, by = v0[1] / 16.0 - ofy, v1[1] / 16.0 - ofy
        u0, u1 = v0[2] / 16.0, v1[2] / 16.0
        w0, w1 = v0[3] / 16.0, v1[3] / 16.0
        if ax > bx:
            ax, bx, u0, u1 = bx, ax, u1, u0
        if ay > by:
            ay, by, w0, w1 = by, ay, w1, w0
        X0, X1 = math.ceil(ax), math.ceil(bx) - 1
        Y0, Y1 = math.ceil(ay), math.ceil(by) - 1
        sx0, sx1, sy0, sy1 = d['scissor']
        if X1 < X0 or Y1 < Y0 or X1 < sx0 or X0 > sx1 or Y1 < sy0 or Y0 > sy1:
            return
        xs = np.arange(max(X0, sx0), min(X1, sx1) + 1)
        ys = np.arange(max(Y0, sy0), min(Y1, sy1) + 1)
        X, Y = np.meshgrid(xs, ys)
        col = v1[4:8]
        cr = np.full(X.shape, col[0], dtype=np.int64)
        cg = np.full(X.shape, col[1], dtype=np.int64)
        cb = np.full(X.shape, col[2], dtype=np.int64)
        ca = np.full(X.shape, col[3], dtype=np.int64)
        if d['tme']:
            spanx = max(bx - ax, 1.0 / 16.0)
            spany = max(by - ay, 1.0 / 16.0)
            tu = u0 + (X - ax) * ((u1 - u0) / spanx)
            tv = w0 + (Y - ay) * ((w1 - w0) / spany)
            fu = np.clip(np.floor(tu * 16.0 + 0.5).astype(np.int64), 0, 0xFFFF)
            fv = np.clip(np.floor(tv * 16.0 + 0.5).astype(np.int64), 0, 0xFFFF)
            if d['lin']:
                tr, tg, tb, ta = self._texel_linear(d, fu, fv)
            else:
                tr, tg, tb, ta = self._texel(d, fu >> 4, fv >> 4)
            cr, cg, cb, ca = combine(d['tcc'], d['tfx'], cr, cg, cb, ca, tr, tg, tb, ta)
        self._write(d, d['test'], d['alpha'], X.ravel(), Y.ravel(), cr.ravel(), cg.ravel(), cb.ravel(), ca.ravel())

    def _triangle(self, d):
        V = d['verts'][:3]
        ofx, ofy = d['ofx'] >> 4, d['ofy'] >> 4
        fx = [v[0] / 16.0 - ofx for v in V]
        fy = [v[1] / 16.0 - ofy for v in V]
        denom = (fy[1] - fy[2]) * (fx[0] - fx[2]) + (fx[2] - fx[1]) * (fy[0] - fy[2])
        if abs(denom) < 0.001:
            return
        sx0, sx1, sy0, sy1 = d['scissor']
        minX, maxX = max(math.floor(min(fx)), sx0), min(math.ceil(max(fx)), sx1)
        minY, maxY = max(math.floor(min(fy)), sy0), min(math.ceil(max(fy)), sy1)
        if maxX < minX or maxY < minY:
            return
        dw = -1.0 if denom < 0 else 1.0
        dx0, dx1, dx2 = fx
        dy0, dy1, dy2 = fy
        eA0, eB0 = (dy1 - dy2) * dw, (dx2 - dx1) * dw
        eA1, eB1 = (dy2 - dy0) * dw, (dx0 - dx2) * dw
        eA2, eB2 = (dy0 - dy1) * dw, (dx1 - dx0) * dw
        tl0 = eA0 > 0.0 or (eA0 == 0.0 and eB0 > 0.0)
        tl1 = eA1 > 0.0 or (eA1 == 0.0 and eB1 > 0.0)
        tl2 = eA2 > 0.0 or (eA2 == 0.0 and eB2 > 0.0)
        xs = np.arange(minX, maxX + 1)
        ys = np.arange(minY, maxY + 1)
        X, Y = np.meshgrid(xs, ys)
        px, py = X + 0.5, Y + 0.5
        e0 = eA0 * (px - dx2) + eB0 * (py - dy2)
        e1 = eA1 * (px - dx2) + eB1 * (py - dy2)
        e2 = eA2 * (px - dx0) + eB2 * (py - dy0)
        m = ((e0 > 0.0) | ((e0 == 0.0) & tl0)) & ((e1 > 0.0) | ((e1 == 0.0) & tl1)) & \
            ((e2 > 0.0) | ((e2 == 0.0) & tl2))
        if not m.any():
            return
        X, Y, e0, e1 = X[m], Y[m], e0[m], e1[m]
        inv = 1.0 / abs(denom)
        w0 = e0 * inv
        w1 = e1 * inv
        w2 = 1.0 - w0 - w1
        if d['iip']:
            def interp(c):
                return np.clip(np.floor(V[0][4 + c] * w0 + V[1][4 + c] * w1 + V[2][4 + c] * w2), 0, 255).astype(np.int64)
            cr, cg, cb, ca = interp(0), interp(1), interp(2), interp(3)
        else:
            shape = X.shape
            cr, cg, cb, ca = [np.full(shape, V[2][4 + c], dtype=np.int64) for c in range(4)]
        if d['tme']:
            iu = np.floor(V[0][2] * w0 + V[1][2] * w1 + V[2][2] * w2).astype(np.int64)
            iv = np.floor(V[0][3] * w0 + V[1][3] * w1 + V[2][3] * w2).astype(np.int64)
            if d['lin']:
                tr, tg, tb, ta = self._texel_linear(d, iu, iv)
            else:
                tr, tg, tb, ta = self._texel(d, iu >> 4, iv >> 4)
            cr, cg, cb, ca = combine(d['tcc'], d['tfx'], cr, cg, cb, ca, tr, tg, tb, ta)
        self._write(d, d['test'], d['alpha'], X, Y, cr, cg, cb, ca)

    def _draw(self, d):
        if d['prim'] not in (4, 6):
            self.stats['skipped'] += 1
            return
        if d['tme'] and d['tpsm'] not in (19, 20, 0):
            self.stats['skipped'] += 1
            return
        self.stats['draws'] += 1
        if d['prim'] == 6:
            self._sprite(d)
        else:
            self._triangle(d)

    def run(self, last_vsync, on_vsync_end):
        cur = None
        for ev in self.events:
            vs = ev['vs']
            if cur is not None and vs != cur:
                on_vsync_end(cur, self)
            if vs > last_vsync:
                break
            cur = vs
            t = ev['t']
            if t == 'tran':
                self._transfer(ev)
            elif t == 'tex0':
                self.clut.write_event(self.vram, ev)
            else:
                self._draw(ev)
        if cur is not None:
            on_vsync_end(cur, self)


def field_rows(vram, fbp, rows=224, fbw=10):
    ys, xs = np.divmod(np.arange(rows * 640), 640)
    v = vram.read_ct32(fbp * 32, fbw, xs, ys)
    rgb = np.stack([v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF], axis=-1).astype(np.uint8)
    return rgb.reshape(rows, 640, 3)


def compose_frame(vram):
    """Presented frame: even rows from field fbp 210, odd rows from field fbp 140."""
    out = np.empty((448, 640, 3), dtype=np.uint8)
    out[0::2] = field_rows(vram, 210)
    out[1::2] = field_rows(vram, 140)
    return out


def load_ppm(path):
    raw = open(path, 'rb').read().split(b'\n', 3)
    w, h = map(int, raw[1].split())
    return np.frombuffer(raw[3], dtype=np.uint8).reshape(h, w, 3)


def psnr(a, b):
    mse = float(((a.astype(np.float64) - b.astype(np.float64)) ** 2).mean())
    return 99.0 if mse == 0 else round(10 * math.log10(255 * 255 / mse), 2)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--load', default=LOAD_DIR, help='directory with table.json and blob.bin')
    ap.add_argument('--frames', default=os.path.join(REPO, 'build', 'native_ref', 'frames_boot'),
                    help='directory with oracle frame_NNNNN.ppm (for --table)')
    ap.add_argument('--table', action='store_true', help='print PSNR per frame, min and mean')
    ap.add_argument('--out', help='write composed PPMs here')
    ap.add_argument('--frame', type=int, nargs='*', default=[], help='frames to write with --out')
    args = ap.parse_args(argv)

    table = json.load(open(os.path.join(args.load, 'table.json')))
    blob = open(os.path.join(args.load, 'blob.bin'), 'rb').read()
    comp = Composer(table, blob, Disc(args.game))
    want = set(args.frame)
    results = {}

    def on_end(vs, c):
        f = vs - FIELD_OFFSET
        if FRAME_FIRST <= f <= FRAME_LAST and (args.table or f in want):
            frame = compose_frame(c.vram)
            if args.table:
                ref = load_ppm(os.path.join(args.frames, 'frame_%05d.ppm' % f))
                results[f] = psnr(frame, ref)
            if f in want and args.out:
                os.makedirs(args.out, exist_ok=True)
                with open(os.path.join(args.out, 'composed_%05d.ppm' % f), 'wb') as fh:
                    fh.write(b'P6\n640 448\n255\n' + frame.tobytes())

    comp.run(FRAME_LAST + FIELD_OFFSET, on_end)
    if args.table:
        print('frame  psnr_db')
        for f in sorted(results):
            print('%5d  %6.2f' % (f, results[f]))
        vals = [results[f] for f in sorted(results)]
        worst = sorted(results, key=lambda f: results[f])[:5]
        print('frames %d-%d: min %.2f mean %.2f; worst %s' % (
            min(results), max(results), min(vals), sum(vals) / len(vals),
            ' '.join('%d(%.1f)' % (f, results[f]) for f in worst)))
    print('stats', comp.stats, 'clut latches', comp.clut.latch)
    return 0


if __name__ == '__main__':
    sys.exit(main())
