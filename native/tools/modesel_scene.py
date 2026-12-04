#!/usr/bin/env python3
"""Scene model of the KAIDO3 game-mode select screen (screen id 15), built on the load-screen UI pipeline.

Everything here is derived from the game's data (UI packages TOC 19298 / 19299 / 19241, motion bank 19297, font
atlas TIM2 19072, glyph width table 19073, message table 19075) and from game logic that was TRACED on the oracle
(native/docs/scenes/mode_select.md sections 4-7 and 15).  No oracle pixel is used and nothing is fitted.

Timeline unit = GS trace label L (= game vsync V + 1).  The select-screen constructor runs at V = C; the label of the
sequence counter c = 0 is L0 = C + 1 and c = L - L0 for every sequence started at the constructor.

Draw order of the engine: packages 19298 -> 19299 -> 19241, depth first, parts in reverse order.  Objects whose draw
layer (node word +0x40) is >= 0xC are drawn into the full-resolution backdrop buffer ("fb0" stage), all others into the
half-height field buffer ("field" stage); the load screen uses the same two stages (ui_engine.md).
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402
import compose_load2 as L2  # noqa: E402
import kaido_ui as U  # noqa: E402
import kaido_ui_scene as S  # noqa: E402

PACKAGES = (19298, 19299, 19241)
MOTION, FONT_ATLAS, WIDTHS, MESSAGES = 19297, 19072, 19073, 19075
LAYER_FB0_MIN = 0xC            # node word +0x40 >= 0xC -> full-resolution backdrop stage (traced: 0xC/0xD/0xE)

# property ids of the node setter table: 2 x, 3 y, 12/13 scale, 15 alpha, 23 = sprite word +0x5C (CLUT bank select)
PROP_X, PROP_Y, PROP_SX, PROP_SY, PROP_ALPHA, PROP_BANK = 2, 3, 12, 13, 15, 23
PROP_WIPE = 7          # obj 18, sequence 3: 448 -> 0, the old art stays visible above this screen y (traced from the oracle wipe)

# select screen specifics (traced, mode_select.md section 15)
SEQ_BACKDROP, SEQ_SHINE, SEQ_CARFADE = 1, 2, 3        # instance 19298 (slots 0, 1, 0xD)
SEQ_ICONS, SEQ_LABEL, SEQ_BLINK = 4, 12, 0            # instance 19299
APPEAR = 61                                           # c at which highlight blink, label text and front car art start
BLINK_PERIOD = 31                                     # sequence 0 length 30 + 1 (loop restart step)
ENABLED_ICONS = (0, 1, 2, 4, 5)                       # enable mask 0x37: icon 3 (VS) is skipped
VS_ICON, VS_ALPHA = 3, 0.3
HIGHLIGHT_OBJ0 = 8                                    # highlight sprites 8..13 of 19299 (icon i = 8 + i)
ART_FRONT, ART_BACK = 19, 18                          # car art sprites of 19298 (front = new, back = old, fading)
ART_PIC0 = 12                                         # car art of icon i = picture 12 + i of 19298
LABEL_MSG0 = 1880                                     # message index (19075) of the label of icon 0 (id 2589 - 709)
FADE_IN_LEN = 20                                      # select fade-in overlay A = int(128 * (20 - c) / 20), c < 19
HELP_BANKS = {0: 1, 2: 1}                             # help bar sprites of 19241 drawn with CLUT bank 1 (traced csa 2 / 6): SELECT, CANCEL
TEXT_DY = 1                                           # glyph cell top = text box y + 1 (traced draw: 234 for box y 233)


def a128(alpha):
    return int(alpha * 128.0 + 0.5)


class Script:
    """Pad script of the reference run in ORACLE frame numbers (build/native_ref/modesel_run.stderr.log).  A press at
    script frame F is read by the game at V = F + 16 (P = 7920 for the Start press at 7904)."""

    def __init__(self, start=7904, presses=None):
        self.start = start
        self.P = start + 16                           # game vsync of the Start press
        self.C = self.P + 91                          # constructor vsync (title run: P + 91)
        self.L0 = self.C + 1                          # label of c = 0
        self.presses = presses if presses is not None else [
            (8504, 'R'), (8684, 'R'), (8864, 'R'), (9044, 'R'), (9224, 'R'), (9404, 'R'),
            (9584, 'L'), (9764, 'L'), (9944, 'U')]
        self.moves = self._moves()

    def _moves(self):
        """[(label of the press, old cursor, new cursor)]; the select screen ignores the pad for 62 vsync after C."""
        out, cur = [], 0
        for f, k in self.presses:
            v = f + 16
            if v < self.C + 62 or k == 'U':
                continue
            i = ENABLED_ICONS.index(cur)
            new = ENABLED_ICONS[(i + (1 if k == 'R' else -1)) % len(ENABLED_ICONS)]
            out.append((v + 1, cur, new))
            cur = new
        return out


class Atlas:
    """Font atlas TIM2 (TOC 19072): 512x128 PSMT4, 16 x 8 cells of 32 x 16, 7 CLUT banks of 16 colours."""

    def __init__(self, d):
        self.data = bytes(d)
        self.pic = U.Picture(self.data, 0x10)
        p = self.pic
        raw = np.frombuffer(self.data, dtype=np.uint8, count=p.img_size, offset=p.img_off).reshape(p.height, p.width // 2)
        idx = np.empty((p.height, p.width), np.uint8)
        idx[:, 0::2] = raw & 15
        idx[:, 1::2] = raw >> 4
        self.idx = idx
        self._c = {}

    def cell(self, code, bank=0):
        if (code, bank) not in self._c:
            cy, cx = divmod(code, 16)
            pal = np.frombuffer(self.data, dtype='<u4', count=16, offset=self.pic.clut_off + 64 * bank).astype(np.int64)
            self._c[(code, bank)] = S.Tex(32, 16, np.ascontiguousarray(
                self.idx[cy * 16:(cy + 1) * 16, cx * 32:(cx + 1) * 32]), pal)
        return self._c[(code, bank)]


class ModeSelScene:
    def __init__(self, disc, script=None):
        self.disc = disc
        self.script = script or Script()
        self.pk = {t: U.Package(disc.entry(t)) for t in PACKAGES}
        self.bank = U.MotionBank(disc.entry(MOTION))
        self.msgs = U.Messages(disc.entry(MESSAGES))
        w = disc.entry(WIDTHS)
        self.widths = struct.unpack_from('<%dH' % (len(w) // 2), w, 0)
        self.atlas = Atlas(disc.entry(FONT_ATLAS))
        self.tex = {}

    # ------------------------------------------------------------------ game logic state
    def c_of(self, L):
        return L - self.script.L0

    def cursor_at(self, L):
        cur = 0
        for lp, old, new in self.script.moves:
            if L >= lp:
                cur = new
        return cur

    def last_move(self, L):
        mv = None
        for m in self.script.moves:
            if L >= m[0]:
                mv = m
        return mv

    def _node(self, pkg, obj):
        return self.pk[pkg].part(obj)[1]

    @staticmethod
    def _default(node, prop):
        if isinstance(node, U.Shape):                      # shapes: node alpha at +0x3C, position at +8 / +12
            x, y, al = struct.unpack_from('<2f', node.raw, 8) + struct.unpack_from('<f', node.raw, 0x3C)
            return {PROP_X: x, PROP_Y: y, PROP_ALPHA: al}.get(prop, 0.0)
        return {PROP_X: getattr(node, 'x', 0.0), PROP_Y: getattr(node, 'y', 0.0), PROP_SX: getattr(node, 'sx', 1.0),
                PROP_SY: getattr(node, 'sy', 1.0), PROP_ALPHA: getattr(node, 'alpha', 1.0),
                PROP_BANK: getattr(node, 'clut_sel', 0)}.get(prop, 0.0)

    def overrides(self, L):
        """{(pkg, cmd index): {prop: value}}: every animated or logic-driven node property at label L."""
        sc = self.script
        c = self.c_of(L)
        ov = {}

        def play(pkg, seq_id, cc, loop=False, obj_map=None):
            sq = self.bank.seq(seq_id)
            if loop:
                cc %= sq.length + 1                    # the counter restarts one step after the last (length + 1)
            for (obj, prop) in sq.tracks:
                o = obj_map(obj) if obj_map else obj
                cur = ov.get((pkg, o), {}).get(prop, self._default(self._node(pkg, o), prop))
                ov.setdefault((pkg, o), {})[prop] = sq.value(obj, prop, cc, cur)

        if c >= 0:
            play(19298, SEQ_BACKDROP, c)
            play(19298, SEQ_SHINE, c, loop=True)
            play(19299, SEQ_ICONS, c)
            play(19299, SEQ_LABEL, c)
        cursor = self.cursor_at(L)
        mv = self.last_move(L)
        # car art: front sprite shows the art of the cursor from c = APPEAR on, the back sprite shows the previous
        # art and fades out with sequence 3 started at the press (obj 18: alpha 1 -> 0, c = 5..20)
        if c >= APPEAR:
            ov.setdefault((19298, ART_FRONT), {})[PROP_ALPHA] = 1.0
        if mv:
            sq = self.bank.seq(SEQ_CARFADE)
            ov.setdefault((19298, ART_BACK), {})[PROP_ALPHA] = sq.value(ART_BACK, PROP_ALPHA, L - mv[0], 1.0)
            ov[(19298, ART_BACK)][PROP_WIPE] = sq.value(ART_BACK, PROP_WIPE, L - mv[0], 448.0)
        # highlight blink: sequence 0 started on the highlight sprite of the cursor icon (c = APPEAR, re-armed at a press)
        for i in range(6):
            ov.setdefault((19299, HIGHLIGHT_OBJ0 + i), {})[PROP_ALPHA] = 0.0
        start = mv[0] if mv else sc.L0 + APPEAR
        if L >= start:
            k = (L - start) % BLINK_PERIOD
            ov[(19299, HIGHLIGHT_OBJ0 + cursor)][PROP_ALPHA] = self.bank.seq(SEQ_BLINK).value(0, PROP_ALPHA, k, 1.0)
        for obj, bank in HELP_BANKS.items():
            ov.setdefault((19241, obj), {})[PROP_BANK] = bank
        # VS icon greyed (FUN_002217C0 mask 0x37): alpha 0.3 on the icon picture of icon 3
        ov.setdefault((19299, 2 + VS_ICON), {})[PROP_ALPHA] = VS_ALPHA
        return ov

    def art_pics(self, L):
        """(front picture, back picture) of the car art at label L."""
        mv = self.last_move(L)
        front = ART_PIC0 + self.cursor_at(L)
        back = ART_PIC0 + (mv[1] if mv else 0)
        return front, back

    # ------------------------------------------------------------------ textures
    def _tex(self, pkid, pic_index, bank):
        k = (pkid, pic_index, bank)
        if k not in self.tex:
            pk = self.pk[pkid]
            pic = pk.pictures[pic_index]
            self.tex[k] = S.picture_tex(pk, pic, min(bank, pic.banks - 1))
        return self.tex[k]

    # ------------------------------------------------------------------ object walk -> items
    def items(self, L):
        """Draw items of label L in engine order.  Each item: dict(stage, kind, ...) in full-resolution pixels."""
        ov = self.overrides(L)
        out = []
        front, back = self.art_pics(L)
        for pkid in PACKAGES:
            self._walk(pkid, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, front, back, L)
        return out

    def _walk(self, pkid, gid, gx, gy, gsx, gsy, galpha, ov, out, front, back, L):
        pk = self.pk[pkid]
        for p, t, o in reversed(pk.group_parts(gid)):
            P = ov.get((pkid, p), {})
            x, y = P.get(PROP_X, self._default(o, PROP_X)), P.get(PROP_Y, self._default(o, PROP_Y))
            sx, sy = P.get(PROP_SX, self._default(o, PROP_SX)), P.get(PROP_SY, self._default(o, PROP_SY))
            al = P.get(PROP_ALPHA, self._default(o, PROP_ALPHA))
            if t == 1:
                self._walk(pkid, o.id, gx + gsx * x, gy + gsy * y, gsx * sx, gsy * sy, galpha * al, ov, out, front, back, L)
            elif t == 0:
                self._sprite(pkid, p, o, P, x, y, sx, sy, galpha * al, gx, gy, gsx, gsy, out, front, back)
            elif t == 2:
                self._shape(pkid, o, galpha * al, gx, gy, gsx, gsy, out)
            elif t == 3 and pkid == 19299 and p == 20:
                self._text(o, galpha * al, L, out)

    def _sprite(self, pkid, p, o, P, x, y, sx, sy, alpha, gx, gy, gsx, gsy, out, front, back):
        if a128(alpha) <= 0:
            return
        fr = self.pk[pkid].frames[o.id]
        pic_index = fr.image
        if pkid == 19298 and p == ART_FRONT:
            pic_index = front
        elif pkid == 19298 and p == ART_BACK:
            pic_index = back
        bank = int(P.get(PROP_BANK, o.clut_sel) + 0.5)
        tex = self._tex(pkid, pic_index, bank)
        tw, th = (o.tw or o.w), (o.th or o.h)
        left = gx + gsx * (x + o.anchor_x * sx)
        top = gy + gsy * (y + o.anchor_y * sy)
        w, h = tw * sx * gsx, th * sy * gsy
        if w <= 0 or h <= 0:
            return
        u0, v0, u1, v1 = fr.u0 * tex.w, fr.v0 * tex.h, fr.u1 * tex.w, fr.v1 * tex.h
        if PROP_WIPE in P and top + h > P[PROP_WIPE]:
            ycut = max(top, P[PROP_WIPE])
            if ycut <= top:
                return
            v1 = v0 + (v1 - v0) * (ycut - top) / h
            h = ycut - top
        out.append(dict(stage='fb0' if o.i40 >= LAYER_FB0_MIN else 'field', kind='spr', tex=tex, x0=left, y0=top,
                        x1=left + w, y1=top + h, uv=(u0, v0, u1, v1),
                        rgba=(o.color & 0xFF, (o.color >> 8) & 0xFF, (o.color >> 16) & 0xFF, a128(alpha)),
                        pkid=pkid, part=p))

    def _shape(self, pkid, o, alpha, gx, gy, gsx, gsy, out):
        d = self.pk[pkid].data
        nverts = struct.unpack_from('<I', d, o.off)[0]          # +0x00: number of strip vertices (6 / 4 / 8)
        layer = struct.unpack_from('<I', d, o.off + 0x40)[0]
        nx, ny = struct.unpack_from('<2f', d, o.off + 8)
        verts = []
        for i in range(nverts):
            px, py, col = struct.unpack_from('<2fI', d, o.off + 0x4C + 12 * i)
            a8 = (col >> 24) & 0xFF
            verts.append((gx + gsx * (nx + px), gy + gsy * (ny + py),
                          ((col >> 16) & 0xFF, (col >> 8) & 0xFF, col & 0xFF, int(((a8 + 1) >> 1) * alpha + 0.5))))
        out.append(dict(stage='fb0' if layer >= LAYER_FB0_MIN else 'field', kind='shp', verts=verts, pkid=pkid))

    def _text(self, box, alpha, L, out):
        if self.c_of(L) < APPEAR or a128(alpha) <= 0:
            return
        msg = self.msgs.msgs[LABEL_MSG0 + self.cursor_at(L)]
        bx, by = (int(f) for f in struct.unpack_from('<2f', box.raw, 8))
        pen = bx
        for code in msg:
            if code == 0xFFFF:
                break
            out.append(dict(stage='field', kind='glyph', tex=self.atlas.cell(code), x0=float(pen), y0=float(by + TEXT_DY),
                            x1=float(pen + 32), y1=float(by + TEXT_DY + 16), rgba=(128, 128, 128, a128(alpha)),
                            uv=(0, 0, 32, 16), pkid=19299, part=20))
            pen += self.widths[1 + code] if 1 + code < len(self.widths) else 22

    # ------------------------------------------------------------------ select fade-in overlay
    def overlay_alpha(self, L):
        c = self.c_of(L)
        if c < 0 or c >= FADE_IN_LEN - 1:
            return 0
        return int(128 * (FADE_IN_LEN - c) / float(FADE_IN_LEN))
