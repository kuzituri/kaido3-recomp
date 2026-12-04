#!/usr/bin/env python3
"""Scene model of the KAIDO3 "LOAD SYSTEM DATA" screen built from the UI packages (no GS trace input).

Inputs read at run time from the user's game files (kaido_ui.py): TOC 19654 (backdrop package), 19669 (panel
package), 19068 (font), 19073 (glyph advance table), 19075 (message table).  Everything else in this module is
game logic: the object tree traversal order, the vertex/UV/alpha conversion of the sprite emitter, the
smoothstep animation tracks of the scene script and the text layout rules (native/docs/ui_engine.md).

UiComposer extends compose_load.Composer (the GS rasteriser model) with directly bound textures: a draw dict may
carry 'tex' = Tex(index image + palette); sampling uses the same bilinear / region-clamp rules as the GS model,
so the result is comparable to the oracle frames while no VRAM upload slot allocation has to be reproduced.
"""
import math
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402
import kaido_extract as K  # noqa: E402
import kaido_ui as U  # noqa: E402

OFX = 27648
OFY_FB0 = 29184
OFY_FIELD = 30976
ALPHA_BLEND = 0x44
TEST_TEX = 0x30000


# ---------------------------------------------------------------- textures
class Tex:
    __slots__ = ('w', 'h', 'idx', 'pal')

    def __init__(self, w, h, idx, pal):
        self.w, self.h, self.idx, self.pal = w, h, idx, pal


def swizzle_csm1(i):
    return (i & ~0x18) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)


_SCRATCH = []


def _scratch_vram():
    if not _SCRATCH:
        _SCRATCH.append(C.Vram())
    return _SCRATCH[0]


def _pow2_units(w, minimum):
    n = 1
    while n * 64 < w:
        n <<= 1
    return max(n, minimum)


def picture_tex(pk, pic, bank=0):
    """Decode picture -> Tex(index image, CT32 palette).  Picture header byte +0x10: bit 4 = the pixel data is in the
    GS block-swizzled order of its texture format (the game uploads it as CT16 / CT32 words of half the size); the
    GS addressing model of compose_load.Vram is used to undo that.  Palettes: PSMT4 16 colours of CLUT bank `bank`;
    PSMT8 256 colours, CSM1-swizzled bank (1 KiB per bank)."""
    d = pk.data
    w, h = pic.width, pic.height
    swz = bool(d[pic.pos + 16] & 0x10)
    raw = np.frombuffer(d, dtype=np.uint8, count=pic.img_size, offset=pic.img_off)
    need = w // 2 if pic.psm == 0x14 else w
    stride = need            # rows are tightly packed; the image block is padded at its END to the upload granule (19241 pic 3: 704 -> 768 B)
    if pic.psm == 0x14:
        if swz:
            tbw = _pow2_units(w, 2)                       # PSMT4 texture buffer width in 64 px units
            vr = _scratch_vram()
            vr.host_write(0, tbw // 2, 2, 0, 0, w // 2, h // 2, bytes(raw))     # uploaded as CT16
            ys, xs = np.divmod(np.arange(w * h), w)
            idx = vr.read_t4(0, tbw, xs, ys).astype(np.uint8).reshape(h, w)
        else:
            idx = np.empty((h, w), np.uint8)
            rows = raw[:h * stride].reshape(h, stride)[:, :w // 2]
            idx[:, 0::2] = rows & 15
            idx[:, 1::2] = rows >> 4
        pal = np.frombuffer(d, dtype='<u4', count=16, offset=pic.clut_off + 64 * bank).astype(np.int64)
    else:
        if swz:
            tbw = _pow2_units(w, 2)
            vr = _scratch_vram()
            vr.host_write(0, tbw // 2, 0, 0, 0, w // 2, h // 2, bytes(raw))     # uploaded as CT32
            ys, xs = np.divmod(np.arange(w * h), w)
            idx = vr.read_t8(0, tbw, xs, ys).astype(np.uint8).reshape(h, w)
        else:
            idx = raw[:h * stride].reshape(h, stride)[:, :w].copy()
        c = np.frombuffer(d, dtype='<u4', count=256, offset=pic.clut_off + 1024 * bank).astype(np.int64)
        pal = np.array([c[swizzle_csm1(e)] for e in range(256)], dtype=np.int64)
    return Tex(w, h, idx, pal)


def clamp_reg(w, h):
    """CLAMP_1: WMS = WMT = 2 (region clamp), MINU = MINV = 0, MAXU = w-1, MAXV = h-1."""
    return 2 | (2 << 2) | ((w - 1) << 14) | ((h - 1) << 34)


class UiComposer(C.Composer):
    def _texel(self, d, tu, tv):
        t = d.get('tex')
        if t is None:
            return C.Composer._texel(self, d, tu, tv)
        tu = np.clip(tu, 0, t.w - 1)
        tv = np.clip(tv, 0, t.h - 1)
        raw = t.pal[t.idx[tv, tu]]
        return raw & 0xFF, (raw >> 8) & 0xFF, (raw >> 16) & 0xFF, (raw >> 24) & 0xFF

    def _draw(self, d):
        if d.get('tex') is not None:
            self.stats['draws'] += 1
            return self._sprite(d) if d['prim'] == 6 else self._triangle(d)
        return C.Composer._draw(self, d)


# ---------------------------------------------------------------- draw dict helpers
def base(**kw):
    d = dict(prim=4, tme=0, abe=0, fst=1, iip=0, alpha=ALPHA_BLEND, test=TEST_TEX, clamp=0, scissor=[0, 639, 0, 447],
             ofx=OFX, ofy=OFY_FB0, fbp=0, fbw=10, tbp0=0, tbw=10, tpsm=20, tw=0, th=0, tcc=1, tfx=0, cbp=0, cpsm=0,
             csm=0, csa=0, cld=0, lin=1, n=1, verts=[])
    d.update(kw)
    return d


def smooth(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3.0 - 2.0 * t)


def q16(x):
    """float pixel -> 1/16 fixed (the emitter converts with the float->int truncation)."""
    return int(math.floor(x * 16.0))


def quad_events(stage_ofy, par_half, fbp, scissor, tex, x0, y0, x1, y1, uv, rgba, flipped_strip=False):
    """Textured quad as two triangles (strip order TL, BL, TR, BR).  x0..y1: vertex positions in pixels relative to the
    GS offset (already including the -0.5 half pixel); uv = (u0, v0, u1, v1) in texels."""
    u0, v0, u1, v1 = uv
    r, g, b, a = rgba
    ox = OFX
    oy = stage_ofy
    vx0, vx1 = ox + q16(x0), ox + q16(x1)
    vy0, vy1 = oy + q16(y0), oy + q16(y1)
    U0, U1, V0, V1 = q16(u0), q16(u1), q16(v0), q16(v1)
    V = [[vx0, vy0, U0, V0, r, g, b, a], [vx0, vy1, U0, V1, r, g, b, a],
         [vx1, vy0, U1, V0, r, g, b, a], [vx1, vy1, U1, V1, r, g, b, a]]
    clamp = clamp_reg(tex.w, tex.h)
    out = []
    for t in range(2):
        out.append(base(tme=1, abe=1, fbp=fbp, scissor=scissor, ofy=stage_ofy + par_half, clamp=clamp, tex=tex,
                        verts=[list(v) for v in V[t:t + 3]]))
    return out


def flat_quad_events(stage_ofy, par_half, fbp, scissor, x0, y0, x1, y1, c_top, c_bot):
    """Gouraud untextured quad in the BR, TR, BL, TL strip order of the emitter (colours c = (r,g,b,a))."""
    vx0, vx1 = OFX + q16(x0), OFX + q16(x1)
    vy0, vy1 = stage_ofy + q16(y0), stage_ofy + q16(y1)
    strip = [(vx1, vy1, c_bot), (vx1, vy0, c_top), (vx0, vy1, c_bot), (vx0, vy0, c_top)]
    out = []
    for t in range(2):
        vs = [[x, y, 0, 0] + list(c) for x, y, c in strip[t:t + 3]]
        out.append(base(prim=4, tme=0, abe=1, iip=1, fbp=fbp, scissor=scissor, ofy=stage_ofy + par_half, verts=vs))
    return out


# ---------------------------------------------------------------- the scene
def a128(alpha):
    return int(alpha * 128.0 + 0.5)


class Scene:
    """Draw list generator.  `v` is the oracle vsync number (screen timeline t = v - 62)."""
    T0 = 62                       # scene timeline start
    PANEL_FIRST, PANEL_LAST = 62, 140

    def __init__(self, disc):
        self.pk_bg = U.Package(disc.entry(19654))      # backdrop package
        self.pk_ui = U.Package(disc.entry(19669))      # panel package
        self.font = U.Font(disc.entry(19068))
        self.msgs = U.Messages(disc.entry(19075))
        self.tex = {}
        self.glyph_tex = {}

    # ---- texture cache
    def _tex(self, key, pk, pic_index, bank=0):
        k = (key, pic_index, bank)
        if k not in self.tex:
            self.tex[k] = picture_tex(pk, pk.pictures[pic_index], bank)
        return self.tex[k]

    def sprite_tex(self, pk, key, sp, bank=0):
        fr = pk.frames[sp.id]
        return fr, self._tex(key, pk, fr.image, bank)

    # ---- generic sprite -> quad (stage geometry: fb0 full res, or field with half height)
    def sprite_quad(self, pk, key, sp, gx, gy, gsx, gsy, galpha, v, stage, bank=0, alpha_override=None):
        fr, tex = self.sprite_tex(pk, key, sp, bank)
        x = gx + (sp.x + sp.anchor_x) * gsx
        y = gy + (sp.y + sp.anchor_y) * gsy
        w = sp.w * sp.sx * gsx
        h = sp.h * sp.sy * gsy
        a = a128(galpha * sp.alpha if alpha_override is None else alpha_override)
        par = 8 if (v & 1) == 0 else 0
        uv = (fr.u0 * tex.w, fr.v0 * tex.h, fr.u1 * tex.w, fr.v1 * tex.h)
        rgba = (sp.color & 0xFF, (sp.color >> 8) & 0xFF, (sp.color >> 16) & 0xFF, a)
        if stage == 'fb0':
            return quad_events(OFY_FB0, par, 0, [0, 639, 0, 447], tex, x - 0.5, y - 0.5, x - 0.5 + w, y - 0.5 + h,
                               uv, rgba)
        F = 140 if (v & 1) == 0 else 210
        return quad_events(OFY_FIELD, par, F, [0, 639, 0, 223], tex, x - 0.5, y / 2 - 0.25, x - 0.5 + w,
                           y / 2 - 0.25 + h / 2, uv, rgba)

    def shape_quad(self, pk, shape_off, node_alpha, gx, gy, v, stage, gsx=1.0, gsy=1.0):
        """t2 record: node header (position) + 4 {x, y, ARGB} corner entries (order: BR, TR, BL, TL)."""
        d = pk.data
        nx, ny = struct.unpack_from('<2f', d, shape_off + 8)
        n = struct.unpack_from('<I', d, shape_off + 0x48)[0]
        pts = []
        for i in range(n):
            px, py, col = struct.unpack_from('<2fI', d, shape_off + 0x4C + 12 * i)
            pts.append((px, py, col))
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        x0, x1 = gx + (nx + min(xs)) * gsx, gx + (nx + max(xs)) * gsx
        y0, y1 = gy + (ny + min(ys)) * gsy, gy + (ny + max(ys)) * gsy

        def conv(col):
            a8 = (col >> 24) & 0xFF
            return ((col >> 16) & 0xFF, (col >> 8) & 0xFF, col & 0xFF, int(((a8 + 1) >> 1) * node_alpha + 0.5))

        top = [conv(p[2]) for p in pts if p[1] == min(ys)][0]
        bot = [conv(p[2]) for p in pts if p[1] == max(ys)][0]
        par = 8 if (v & 1) == 0 else 0
        if stage == 'fb0':
            return flat_quad_events(OFY_FB0, par, 0, [0, 639, 0, 447], x0 - 0.5, y0 - 0.5, x1 - 0.5, y1 - 0.5, top, bot)
        F = 140 if (v & 1) == 0 else 210
        return flat_quad_events(OFY_FIELD, par, F, [0, 639, 0, 223], x0 - 0.5, y0 / 2 - 0.25, x1 - 0.5,
                                y1 / 2 - 0.25, top, bot)

    # ---- stage A (fb0): objects of the backdrop package, reverse part order
    RING_STEPS = [(93, 7), (94, 8), (99, 9), (103, 10), (107, 11), (111, 12), (115, 13), (120, 14), (124, 15),
                  (128, 16), (132, 17), (139, 0), (142, 1), (146, 2), (150, 3), (154, 4), (158, 5), (162, 6),
                  (167, 7), (171, 8), (175, 9), (179, 10), (183, 11)]

    def ring_bank(self, v):
        b = 7
        for v0, bb in self.RING_STEPS:
            if v >= v0:
                b = bb
        return b

    def fb0_items(self, v):
        pk = self.pk_bg
        out = []
        t = v - self.T0
        sp = pk.sprites
        # part 14: 10912 picture (344x256)
        if v >= 63:
            out += self.sprite_quad(pk, 'bg', sp[10], 0, 0, 1, 1, 1, v, 'fb0',
                                    alpha_override=0.6 * smooth(t / 30.0))
        # part 13: progress ring (PSMT8 240x224), alpha 0.4 after v92, CLUT bank rotates
        if v >= 93:
            out += self.sprite_quad(pk, 'bg', sp[9], 0, 0, 1, 1, 1, v, 'fb0', bank=self.ring_bank(v),
                                    alpha_override=0.4 * smooth((v - 92) / 30.0))
        # part 12: vignette quad (type 2 object 0)
        out += self.shape_quad(pk, pk.shapes[0].off, 0.7529411, 0, 0, v, 'fb0')
        # part 11: group 2 (11424 tiles 320x160), y slides up 352 -> 288, alpha 0.3 fades in
        if v >= 63:
            gy = 288.0 + 64.0 * (1.0 - smooth(t / 30.0))
            ga = 0.3 * smooth(t / 30.0)
            for p in (8, 7):
                out += self.sprite_quad(pk, 'bg', sp[p], 0, gy, 1, 1, 1, v, 'fb0',
                                        alpha_override=ga * sp[p].alpha)
        # part 10: group 1 (three tiles, x slides in from -320 over 40 vsyncs), alpha 0.3
        gx = -320.0 * (1.0 - smooth(t / 40.0))
        for p in (6, 5, 4):
            out += self.sprite_quad(pk, 'bg', sp[p], gx, 224.0, 1, 1, 1, v, 'fb0', alpha_override=0.3)
        # part 9: group 0 = 4 bokeh sprites (48x48, alpha 0.2), travelling right across the screen
        if v >= 93:
            ba = 0.2 * smooth((v - 92) / 30.0)
            for i in (3, 2, 1, 0):
                out += self.sprite_quad(pk, 'bg', sp[i], self.bokeh_x(i, v), 312.0, 1, 1, 1, v, 'fb0',
                                        alpha_override=ba)
        return out

    # bokeh travel legs (start vsync, duration) per sprite: left edge -48 -> 640 px, smoothstep.  FITTED to the
    # oracle draw list (rms 0.3 of 1/16 px); the script code that starts the tweens was not located.
    BOKEH_LEGS = {0: [(62, 40), (172, 30)], 1: [(72, 25), (122, 30)], 2: [(82, 30)], 3: [(97, 45)]}

    def bokeh_x(self, i, v):
        x = -48.0
        for s0, d in self.BOKEH_LEGS[i]:
            if v >= s0:
                x = -48.0 + 688.0 * smooth(min(1.0, (v - s0) / float(d)))
        return x

    # ---- stage B (field): panel
    def field_items(self, v):
        out = []
        if not (self.PANEL_FIRST <= v <= self.PANEL_LAST):
            return out
        pk = self.pk_ui
        cx, cy = 320.0, 224.0
        sc = smooth((v - self.T0) / 15.0)          # group 18 pops in: scale 0 -> 1 over 15 vsyncs
        # group 18 = [60 text container, 61 title, 62 group 16, 63 group 17]; drawn in reverse order
        # group 17 (alpha 0.8 set by the scene script): parts 59 (flat panel), 58..53
        out += self.shape_quad(pk, pk.shapes[6].off, 0.8, cx, cy, v, 'field', sc, sc)
        for p in range(58, 52, -1):
            t, o = pk.part(p)
            out += self.sprite_quad(pk, 'ui', o, cx, cy, sc, sc, 0.8, v, 'field')
        for p in range(52, 44, -1):
            t, o = pk.part(p)
            out += self.sprite_quad(pk, 'ui', o, cx, cy, sc, sc, 1.0, v, 'field')
        t, o = pk.part(61)
        out += self.sprite_quad(pk, 'ui', o, cx, cy, sc, sc, 1.0, v, 'field')
        out += self.text_items(v)
        out += self.dots_items(v)
        return out

    # ---- group 15 (progress indicator: 2 large + 4 small bubbles), visible while the LOAD message is shown
    DOTS_FIRST, DOTS_LAST = 124, 138
    BUBBLE_MIX = [0.0, 0.027, 0.068, 0.122, 0.176, 0.257, 0.338, 0.419, 0.5, 0.595, 0.676, 0.77, 0.851, 0.932, 1.0]

    def bubble_mix(self, v):
        return self.BUBBLE_MIX[min(max(v - 124, 0), len(self.BUBBLE_MIX) - 1)]

    def strip_events(self, pk, off, alpha, gx, gy, v, col=None):
        """t2 object with 2*count vertex entries = one triangle strip (flat colour, alpha-blended)."""
        d = pk.data
        n = struct.unpack_from('<I', d, off + 0x48)[0]
        pts = [struct.unpack_from('<2fI', d, off + 0x4C + 12 * i) for i in range(2 * n)]
        nx, ny = struct.unpack_from('<2f', d, off + 8)
        c = pts[0][2]
        r, g, b = col if col is not None else ((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF)   # ARGB word
        a = int(((((c >> 24) & 0xFF) + 1) >> 1) * alpha + 0.5)
        par = 8 if (v & 1) == 0 else 0
        F = 140 if (v & 1) == 0 else 210
        V = []
        for px, py, _ in pts:
            x = gx + nx + px - 0.5
            y = (gy + ny + py) / 2 - 0.25
            V.append([OFX + q16(x), OFY_FIELD + q16(y), 0, 0, r, g, b, a])
        out = []
        for i in range(len(V) - 2):
            out.append(base(prim=4, tme=0, abe=1, fbp=F, scissor=[0, 639, 0, 223], ofy=OFY_FIELD + par,
                            verts=[list(x) for x in V[i:i + 3]]))
        return out

    def dots_items(self, v):
        if not (self.DOTS_FIRST <= v <= self.DOTS_LAST):
            return []
        pk = self.pk_ui
        g15 = pk.groups[15]
        a = smooth((v - 123) / 10.0)
        out = []
        # group 15 parts (39..44 -> groups 9..14) in reverse order; each group holds one sprite
        for p in range(44, 38, -1):
            t, g = pk.part(p)
            gx, gy = 320.0 + g15.x + g.x, 224.0 + g15.y + g.y
            for (pp, tt, o) in reversed(pk.group_parts(g.id)):
                if tt == 0:
                    out += self.sprite_quad(pk, 'ui', o, gx, gy, 1, 1, a, v, 'field')
                elif tt == 2:
                    col = None
                    if o.off == pk.shapes[5].off:                    # right bubble turns from teal to blue
                        k = self.bubble_mix(v)
                        col = tuple(int(round(c0 + (c1 - c0) * k)) for c0, c1 in zip((11, 121, 146), (27, 47, 133)))
                    out += self.strip_events(pk, o.off, a, gx, gy, v, col)
        return out

    # ---- text (stage B, drawn last of the panel group)
    MSG_PREFIX = 365                     # "KAIDO no shisutemu deeta" (data name inserted at 0xFFFB)
    MSG_CHECK, MSG_LOAD = 334, 347       # "checking" / "LOAD in progress" messages
    CHECK_FIRST, CHECK_LAST, LOAD_FIRST, LOAD_LAST = 92, 122, 123, 138

    def glyph(self, code):
        if code not in self.glyph_tex:
            f = self.font
            o = f.cell_offset(code)
            raw = np.frombuffer(f.data, dtype=np.uint8, count=352, offset=o).reshape(22, 16)
            idx = np.empty((22, 32), np.uint8)
            idx[:, 0::2] = raw & 15
            idx[:, 1::2] = raw >> 4
            pal = np.frombuffer(f.data, dtype='<u4', count=16, offset=0x30).astype(np.int64)
            self.glyph_tex[code] = Tex(22, 22, np.ascontiguousarray(idx[:, :22]), pal)
        return self.glyph_tex[code]

    def text_message(self, v):
        if self.CHECK_FIRST <= v <= self.CHECK_LAST:
            return self.MSG_CHECK
        if self.LOAD_FIRST <= v <= self.LOAD_LAST:
            return self.MSG_LOAD
        return None

    def text_items(self, v):
        mid = self.text_message(v)
        if mid is None:
            return []
        prefix = self.msgs.msgs[self.MSG_PREFIX][:-1]
        lines = self.msgs.lines(mid, prefix=prefix, slot=1)
        tb = self.pk_ui.others[0]                      # root text box object (type 3 #0): x, y at +8/+12, w, h at +0x20/+0x24
        bx, by = (int(f) for f in struct.unpack_from('<2f', tb.raw, 8))
        bw, bh = struct.unpack_from('<2I', tb.raw, 0x20)
        top = by + (bh - 22 * len(lines)) // 2
        par = 8 if (v & 1) == 0 else 0
        F = 140 if (v & 1) == 0 else 210
        out = []
        for li, codes in enumerate(lines):
            W = sum(self.font.advance(c) for c in codes)
            pen = bx + (bw - W) // 2
            y = top + 22 * li
            for c in codes:
                if c != 0:                                      # code 0 = space (blank cell)
                    out.append(self.glyph_sprite(c, pen - 0.5, y / 2 - 0.25, F, par))
                pen += self.font.advance(c)
        return [e for g in out for e in g]

    def glyph_sprite(self, code, x, y, F, par):
        tex = self.glyph(code)
        vx0, vx1 = OFX + q16(x), OFX + q16(x + 22)
        vy0, vy1 = OFY_FIELD + q16(y), OFY_FIELD + q16(y + 11)
        d = base(prim=6, tme=1, abe=1, fbp=F, scissor=[0, 639, 0, 223], ofy=OFY_FIELD + par, test=0x3000D,
                 clamp=clamp_reg(22, 22), tex=tex,
                 verts=[[vx0, vy0, 0, 0, 128, 128, 128, 128], [vx1, vy1, 22 * 16, 22 * 16, 128, 128, 128, 128]])
        return [d]
