#!/usr/bin/env python3
"""Scene model of the KAIDO3 HOME screen (screen id 0x0D): fade-in / build after CONTINUE, static HOME, idle blink.

Built like modesel_scene.py (object walk of UI packages + motion-bank sequences + game logic), with the player values read at
run time from the memory-card save (kaido_save.py, read-only).  Spec and traced facts: native/docs/scenes/home.md (sections 4, 8
and "Python reference").  Packages: 19329 (backdrop, info panels), 19673 (8-icon row) or 19328 (7-icon row), 19304 (car
panel group), 19301 (header strip), 19241 (help bar); fonts 19072 (Latin atlas), 19068 / 19069 (kana-kanji glyph fonts), 19067
(narrow 24x16 font of the car panel), width table 19073, messages 19075.  Nothing is taken from an oracle pixel; traced constants are
marked TRACED (draw order of the icon package and the CLUT bank / alpha values of the dynamic parts).

Timeline unit = GS trace label L (= vsync V + 1) like modesel_scene.  `first` = label of the first HOME draw (fade-in c = 1):
c_fade = L - first + 1, sequence counter c = L - first - 1 (sequences start one label after the first draw, home.md 8.6).
"""
import os
import struct
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_save as KS  # noqa: E402
import kaido_ui as U  # noqa: E402
import kaido_ui_scene as S  # noqa: E402
import modesel_scene as M  # noqa: E402

HOME_PKGS = (19329, 19673, 19328, 19304, 19301, 19241)
MOTION, MESSAGES, WIDTHS, SMALL_FONT = 19297, 19075, 19073, 19067
SEQ_BUILD, SEQ_IDLE, SEQ_ART = 55, 56, 903           # 19329: build (60 frames), idle streaks (loop, period 141), art cross-fade
SEQ_ICONS8, SEQ_ICONS7 = 773, 57                     # icon row build: 8-icon (19673, 45 frames) / 7-icon (19328, 41 frames)
FADE_LEN = 20                                        # HOME fade-in overlay A = int(128 (20 - c) / 20), c = 1..18
ART_FRAME8 = (2, 10, 4, 5, 6, 7, 9, 8)               # FUN_00245940: art frame of the cursor item (8 icons)
ART_FRAME7 = (2, 10, 4, 5, 6, 7, 8)
LABEL_MSG8 = (974, 980, 976, 977, 979, 997, 981, 982)    # item labels (table 0x3D87A0) message ids
LABEL_MSG7 = (974, 980, 976, 977, 979, 997, 982)
HELP_MSG8 = (0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F4, 0x9F8)
HELP_MSG7 = (0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F8)
DISABLED_ICON, DISABLED_ALPHA = 3, 0.3                # mask 0xF7 / 0x77: TIE-UP SPONSOR greyed
TEXT_DY = 1                                           # glyph cell top = text box y + 1 (as modesel_scene)
PITCH_SMALL = 10                                      # narrow font: fixed pitch 10 (TRACED, all glyph rows of the car panel)
KIND_LEFT, KIND_CENTRE, KIND_RIGHT = 17, 18, 20        # text helper alignment (node word +4)
HELP_X, HELP_Y = 24, 394                              # help line pen origin (TRACED: 23.5 / 196.75 field -> 24 / 394 full height)
ORDER_ICONS8 = ORDER_ICONS7 = None                    # generic order (parts in reverse) reproduces the traced order of the icon package

SPECIAL_CODES = [55, 52, 41, 39, 45, 37, 48]            # "SPECIAL" (TRACED text of the class row)
WEEKDAY_FRAME = (33, 37, 38, 36, 32, 34, 35)             # weekday index (n-1) % 7 (0 = Monday) -> 19301 picture
CAR_TURBO = {247: True}                               # TRACED for the reference car (database lookup FUN_00185C10 not implemented: GUESS default NA)
PAL_DASH = 22                                         # code of '-': unavailable performance numbers are shown as five dashes (TRACED)
COMMA, CP_CELL = 21, 33                               # Latin atlas cells of ',' and the "CP" ligature (bank 4: TRACED csa 4)
CP_BANK = 4


class GlyphFont:
    """TOC 19068 / 19069 kana-kanji glyph font: cell index = message code; PSMT4 low nibble first, CLUT bank 0."""

    def __init__(self, data, gw, cw, ch, cell_bytes):
        self.d = bytes(data)
        self.gw, self.cw, self.ch, self.cb = gw, cw, ch, cell_bytes
        self.pal = np.frombuffer(self.d, dtype='<u4', count=16, offset=0x30).astype(np.int64)
        self._c = {}

    def cell(self, code):
        if code not in self._c:
            o = 0x1B0 + self.cb * code
            raw = np.frombuffer(self.d, dtype=np.uint8, count=self.cb, offset=o).reshape(self.ch, self.cw // 2)
            idx = np.empty((self.ch, self.cw), np.uint8)
            idx[:, 0::2] = raw & 15
            idx[:, 1::2] = raw >> 4
            self._c[code] = S.Tex(self.gw, self.ch, np.ascontiguousarray(idx[:, :self.gw]), self.pal)
        return self._c[code]


class SmallFont:
    """TOC 19067: 256 x 192 PSMT4 TIM2, 10 x 12 cells of 24 x 16 (cell = message code), 6 CLUT banks."""

    def __init__(self, data):
        self.d = bytes(data)
        self.pic = U.Picture(self.d, 0x10)
        p = self.pic
        raw = np.frombuffer(self.d, dtype=np.uint8, count=p.img_size, offset=p.img_off).reshape(p.height, p.width // 2)
        idx = np.empty((p.height, p.width), np.uint8)
        idx[:, 0::2] = raw & 15
        idx[:, 1::2] = raw >> 4
        self.idx = idx
        self._c = {}

    def cell(self, code, bank=0):
        if (code, bank) not in self._c:
            row, col = divmod(code, 10)
            pal = np.frombuffer(self.d, dtype='<u4', count=16, offset=self.pic.clut_off + 64 * bank).astype(np.int64)
            self._c[(code, bank)] = S.Tex(24, 16, np.ascontiguousarray(self.idx[row * 16:row * 16 + 16, col * 24:col * 24 + 24]), pal)
        return self._c[(code, bank)]


class HomeScript:
    """Timing of the HOME build.  first = label of the first HOME draw (frames_home: 8756; frames_home2: 9416).
    presses = [(V, cmd)] HOME button presses (parse_script); empty = static cursor (the no-input reference)."""

    def __init__(self, first=8756, cursor=0, blink0=None, presses=()):
        self.first = first
        self.cursor = cursor
        self.blink0 = blink0                          # label at which the highlight blink starts (None = default rule)
        self.presses = list(presses)


BUTTON_CMD = {'left': 'left', 'right': 'right', 'up': 'up', 'down': 'down', 'cross': 'ok', 'triangle': 'cancel'}


def parse_script(text):
    """Native / oracle input script 'T:button,...' (T in seconds, vsync V = 60 T) -> [(V, cmd)] for the HOME buttons.
    Other buttons (start) are ignored here; holds are not needed (edge presses)."""
    out = []
    for item in text.split(','):
        item = item.strip()
        if not item:
            continue
        t, name = item.split(':')
        if name in BUTTON_CMD:
            out.append((int(round(float(t) * 60)), BUTTON_CMD[name]))
    return out


class HomeTimeline:
    """Cursor, art cross-fade, blink phase and OK-fade of HOME as a function of the label L (home.md section 10).
    A press at vsync V has label Lp = V + 1 and changes the state from L = Lp on (c = L - Lp).  The rules are the ones of
    the C++ port (home_state.cpp), so both read the same timeline.  Only presses with Lp >= first + 62 (input open) count;
    after an accepted OK on GARAGE (cursor 0) the input is dead."""
    UNLOCK = 62            # input open from label first + 62 (home.md 3.1: unlock at c = 61)
    FADE_LEN = 40          # fade-out overlay A = floor(128 k / 40), k = L - Lp (k = 0..40)
    GARAGE_AT = 53         # GARAGE placeholder draws from label Lp + 53 (home.md 10.7: first 0x0A draw at V0 + 54)

    def __init__(self, first, n8, cursor0=0, presses=(), blink_origin=None):
        self.first = first
        self.size = 8 if n8 else 7
        self.cancel_to = 7 if n8 else 6
        self.cur0 = cursor0
        self.moves = []                                       # (Lp, from, to)
        self.origins = [blink_origin if blink_origin is not None else first + self.UNLOCK]
        self.fade = None                                      # Lp of the accepted OK on GARAGE
        for V, cmd in sorted(presses):
            self.press(V, cmd)

    def step(self, cur, d):
        """FUN_001ED560: next index in direction d (+1 / -1) whose bit is set in the item mask (0xF7 / 0x77), with wrap."""
        mask = 0xF7 if self.size == 8 else 0x77
        n = cur
        for _ in range(32):
            n = (n + d) % 32
            if (mask >> n) & 1:
                return n
        return cur

    def press(self, V, cmd):
        Lp = V + 1
        if Lp < self.first + self.UNLOCK or self.fade is not None:
            return
        cur = self.moves[-1][2] if self.moves else self.cur0
        if cmd in ('left', 'right'):
            new = self.step(cur, -1 if cmd == 'left' else 1)
        elif cmd == 'cancel':
            new = self.cancel_to
        elif cmd == 'ok':
            if cur == 0:
                self.fade = Lp                                # GARAGE: 40-frame fade, then the placeholder
            return
        else:
            return                                            # UP / DOWN: no-op (no cue, no change)
        if new != cur:
            self.moves.append((Lp, cur, new))
            self.origins.append(Lp)                           # blink restarts at c = 0 (home.md 10.4)

    def state(self, L):
        cur, art_from, art_Lp = self.cur0, None, None
        for Lp, a, b in self.moves:
            if Lp <= L:
                cur, art_from, art_Lp = b, a, Lp
        fade = self.fade
        Lb = min(L, fade - 1) if fade is not None else L      # blink not stepped from the OK label on (home.md 10.7)
        origins = [o for o in self.origins if o <= Lb]
        return dict(cur=cur,
                    art_from=art_from,                        # cursor before the last move (cross-fade old layer)
                    art_c=(L - art_Lp) if art_Lp is not None else None,
                    blink_origin=max(origins) if origins else None,
                    blink_L=Lb,
                    hl_visible=(fade is None or L < fade + 1),  # highlight hidden from Lp + 1 (home.md 10.7)
                    fade_k=(L - fade) if (fade is not None and L >= fade) else None,
                    garage=(fade is not None and L >= fade + self.GARAGE_AT))


class HomeScene:
    # fitted / traced timing constants (home.md "Python reference")
    SEQ_DELAY = 1            # sequences start this many labels after the first draw (c = L - first - SEQ_DELAY)
    BLINK_PERIOD = 31
    BLINK_LOW = 0.30         # blink low alpha (sequence 0 ends at 0.3; a 0.25 fit gave no PSNR gain)
    TEXT_C = 60              # c at which the dynamic texts (nickname, FAN, label, car panel) appear (draw count +88, home.md 8.6)
    BLINK_START = 61         # c at which the cursor highlight blink starts (select rule, FIT checked on frames)

    def __init__(self, disc, script=None, save=None, mc=None):
        self.disc = disc
        self.script = script or HomeScript()
        self.save = save or KS.Save(mc=mc)
        sv = self.save
        self.n8 = sv.eight_icons
        self.icons_pkg = 19673 if self.n8 else 19328
        self.pk = {t: U.Package(disc.entry(t)) for t in (19329, self.icons_pkg, 19304, 19301, 19241)}
        self.bank = U.MotionBank(disc.entry(MOTION))
        self.msgs = U.Messages(disc.entry(MESSAGES))
        self.msgs0 = U.Messages(disc.entry(19074))       # message ids < 709 (car names)
        w = disc.entry(WIDTHS)
        self.widths = struct.unpack_from('<%dH' % (len(w) // 2), w, 0)
        self.atlas = M.Atlas(disc.entry(M.FONT_ATLAS))
        self.f19068 = GlyphFont(disc.entry(19068), 22, 32, 22, 352)
        self.f19069 = GlyphFont(disc.entry(19069), 16, 16, 16, 128)
        self.small = SmallFont(disc.entry(SMALL_FONT))
        self.tex = {}
        self.cursor_art = ART_FRAME8 if self.n8 else ART_FRAME7
        self.tl = HomeTimeline(self.script.first, self.n8, self.script.cursor, self.script.presses,
                               blink_origin=self.script.blink0)
        self._st_cache = {}

    # ------------------------------------------------------------------ text-exclusion rule
    def is_text_item(self, it):
        """Source-based text test of a draw (DESIGN.md text-exclusion rule): glyph-font cell draws (fonts 19067 / 19068 / 19069 /
        19072: kind 'glyph') and the 19301 header digit pictures (days / month / week, digit_slot) and weekday picture (part 13).
        Icons, panels, the NIGHT/DAY word picture, the banner and the art stay scored."""
        if it['kind'] == 'glyph':
            return True
        if it['kind'] == 'spr' and it.get('pkid') == 19301:
            p = it.get('part')
            return p == 13 or self._digit_slot(p) is not None
        return False

    # ------------------------------------------------------------------ helpers
    def c_seq(self, L):
        return L - self.script.first - self.SEQ_DELAY

    def c_fade(self, L):
        return L - self.script.first + 1

    def adv(self, code):
        return self.widths[1 + code] if 1 + code < len(self.widths) else 22

    def msg(self, mid):
        """Message id (game numbering >= 709 = TOC 19075 entry id - 709) -> code list (control codes dropped)."""
        out = []
        m = self.msgs.msgs[mid - 709] if mid >= 709 else self.msgs0.msgs[mid]
        i = 0
        while i < len(m):
            c = m[i]
            i += 1
            if c == 0xFFFF:
                break
            if c in (0xFFFD, 0xFFFC):
                i += 1
            elif c >= 0xFFF0:
                continue
            else:
                out.append(c)
        return out

    @staticmethod
    def _default(node, prop):
        return M.ModeSelScene._default(node, prop)

    def _tex(self, pkid, pic_index, bank):
        k = (pkid, pic_index, bank)
        if k not in self.tex:
            pk = self.pk[pkid]
            pic = pk.pictures[pic_index]
            self.tex[k] = S.picture_tex(pk, pic, min(bank, pic.banks - 1))
        return self.tex[k]

    # ------------------------------------------------------------------ animation state
    def play(self, ov, pkg, seq_id, cc, loop=False):
        sq = self.bank.seq(seq_id)
        if loop:
            cc %= sq.length + 1
        for (obj, prop) in sq.tracks:
            cur = ov.get((pkg, obj), {}).get(prop, self._default(self._node(pkg, obj), prop))
            ov.setdefault((pkg, obj), {})[prop] = sq.value(obj, prop, cc, cur)

    def _node(self, pkg, obj):
        return self.pk[pkg].part(obj)[1]

    def state(self, L):
        if L not in self._st_cache:
            self._st_cache[L] = self.tl.state(L)
        return self._st_cache[L]

    def cursor_at(self, L):
        return self.state(L)['cur']

    def overrides(self, L):
        c = max(self.c_seq(L), 0)
        ov = {}
        ip = self.icons_pkg
        self.play(ov, 19329, SEQ_BUILD, c)
        self.play(ov, 19329, SEQ_IDLE, c, loop=True)
        self.play(ov, ip, SEQ_ICONS8 if self.n8 else SEQ_ICONS7, c)
        for obj in (43, 44):                            # FUN_002461C0: CLUT bank 1 of the two curtain sprites (cmd 0x2B / 0x2C)
            ov.setdefault((19329, obj), {})[M.PROP_BANK] = 1
        st = self.state(L)
        # art cross-fade (home.md 10.4): cmd 48 (old art) alpha from sequence 903 for c = L - Lp = 0..10 after a move
        if st['art_c'] is not None:
            self.play(ov, 19329, SEQ_ART, st['art_c'])
        # highlight blink: only the cursor icon highlight is shown (others alpha 0, as the select screen)
        cur = st['cur']
        n = 8 if self.n8 else 7
        base_obj = 10                                  # gold highlight sprites (group 2, picture 10); group 3 (picture 11) = frames
        for i in range(n):
            ov.setdefault((ip, base_obj + i), {})[M.PROP_ALPHA] = 0.0
        if st['blink_origin'] is not None and st['hl_visible']:
            k = (st['blink_L'] - st['blink_origin']) % self.BLINK_PERIOD   # phase reset at each move (period 31)
            v = self.bank.seq(M.SEQ_BLINK).value(0, M.PROP_ALPHA, k, 1.0)
            ov[(ip, base_obj + cur)][M.PROP_ALPHA] = 1.0 - (1.0 - v) * (1.0 - self.BLINK_LOW) / 0.7   # FIT: low point 0.25 instead of the sequence's 0.3
        elif not st['hl_visible']:
            for i in range(n):
                ov[(ip, base_obj + i)][M.PROP_ALPHA] = 0.0
        # greyed icon: TIE-UP SPONSOR (icon picture part 2 + index)
        ov.setdefault((ip, 2 + DISABLED_ICON), {})[M.PROP_ALPHA] = DISABLED_ALPHA * ov.get((ip, 2 + DISABLED_ICON), {}).get(M.PROP_ALPHA, 1.0)
        return ov

    # ------------------------------------------------------------------ items
    def items(self, L):
        st = self.state(L)
        if st['fade_k'] is not None and st['fade_k'] > HomeTimeline.FADE_LEN:
            return []                                  # after the OK-fade: black (GARAGE placeholder, home.md 10.7)
        ov = self.overrides(L)
        self._cur_L = L
        out = []
        sv = self.save
        cur = self.cursor_at(L)
        # header digits / night panel (19301)
        hov = self._header_overrides()
        # 19329: backdrop and panels, then its text helpers (nickname, FAN)
        self._walk(19329, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, None)
        show = self.c_seq(L) >= self.TEXT_C
        if show:
            self._texts_19329(out, ov)
        # art override: handled through frame overrides in _sprite
        ip = self.icons_pkg
        self._walk(ip, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, ORDER_ICONS8 if self.n8 else ORDER_ICONS7)
        if show:
            self._texts_icons(out, ov, cur)
        if show:
            self._walk(19304, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, None, texts=False)
        if show:
            self._car_text(out)
        self._walk(19301, -1, 0.0, 0.0, 1.0, 1.0, 1.0, dict(ov, **hov), out, None, texts=False)
        self._help_panel(out)
        self._walk(19241, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, None, texts=False, shapes=False)
        self._help_text(out, cur)
        self._cp_text(out)
        return out

    # frame / bank overrides (sprite -> picture frame index) used by _sprite
    def _digit_slot(self, p):
        """19301 digit sprites -> (value, k) with k = decimal place of the digit this slot shows (0 = ones)."""
        hs = self.save.header_strip()
        if 0 <= p <= 3:
            return hs['days'], p                              # days: ones = part 0 (x 30), hundreds = part 2 (x 10)
        if 4 <= p <= 6:
            return hs['month'], p - 4                         # month: ones = part 4 (x 20)
        if 7 <= p <= 9:
            return hs['week'], 9 - p                          # week: ones = part 9 (x 20)
        return None

    def _frame_of(self, pkid, p, o, L):
        if pkid == 19329 and p in (48, 49):
            st = self.state(L)
            if p == 48 and st['art_from'] is not None:
                return self.cursor_art[st['art_from']]   # old layer keeps the previous picture (cross-fade)
            return self.cursor_art[st['cur']]
        if pkid == 19301:
            if p == 12:
                return 18 + (1 if self.save.night else 0)    # NIGHT / DAY panel: frame 0x12 + n
            if p == 13:
                return WEEKDAY_FRAME[self.save.header_strip()['weekday']]   # FRI MON SAT SUN THU TUE WED pictures 32..38
            if p == 20:
                return 22 + (1 if self.save.night else 0)    # banner: weather picture 22 (day, clear) / 23 (night, clear)
            ds = self._digit_slot(p)
            if ds:
                return 8 + (ds[0] // 10 ** ds[1]) % 10        # digit pictures 8..17
        if pkid == 19304 and p == 1:
            return 7 if CAR_TURBO.get(self.save.car_model, False) else 6   # NA / TURBO badge
        if pkid == self.icons_pkg and p == 6:
            return 5 if not self.save.night else 9            # GO DAY TIME: arrow + sun at night, arrow + moon by day
        return o.id

    def _digit_visible(self, pkid, p):
        if pkid != 19301:
            return True
        ds = self._digit_slot(p)
        return ds is None or ds[1] == 0 or ds[0] >= 10 ** ds[1]

    def _header_overrides(self):
        ov = {}
        return ov

    # ------------------------------------------------------------------ object walk
    def _walk(self, pkid, gid, gx, gy, gsx, gsy, galpha, ov, out, order, texts=True, shapes=True):
        pk = self.pk[pkid]
        parts = pk.group_parts(gid)
        if order is not None and gid == -1:
            byp = {p: (p, t, o) for p, t, o in parts}
            seq = [byp[p] for p in order if p in byp]
            parts = seq
        else:
            parts = list(reversed(parts))
        for p, t, o in parts:
            P = ov.get((pkid, p), {})
            x, y = P.get(M.PROP_X, self._default(o, M.PROP_X)), P.get(M.PROP_Y, self._default(o, M.PROP_Y))
            sx, sy = P.get(M.PROP_SX, self._default(o, M.PROP_SX)), P.get(M.PROP_SY, self._default(o, M.PROP_SY))
            al = P.get(M.PROP_ALPHA, self._default(o, M.PROP_ALPHA))
            if t == 1:
                self._walk(pkid, o.id, gx + gsx * x, gy + gsy * y, gsx * sx, gsy * sy, galpha * al, ov, out, order, texts, shapes)
            elif t == 0:
                if self._digit_visible(pkid, p) and self._sprite_visible(pkid, p):
                    self._sprite(pkid, p, o, P, x, y, sx, sy, galpha * al, gx, gy, gsx, gsy, out)
            elif t == 2 and shapes:
                M.ModeSelScene._shape(self, pkid, o, galpha * al, gx, gy, gsx, gsy, out)

    def _sprite_visible(self, pkid, p):
        if pkid == 19329 and p == 28:                    # marker sprite cmd 0x1C: shown only for flagged saves (not for the reference)
            return False
        return True

    def _sprite(self, pkid, p, o, P, x, y, sx, sy, alpha, gx, gy, gsx, gsy, out):
        if M.a128(alpha) <= 0:
            return
        pk = self.pk[pkid]
        fidx = self._frame_of(pkid, p, o, self._cur_L)
        fr = pk.frames[fidx]
        bank = int(P.get(M.PROP_BANK, o.clut_sel) + 0.5)
        if pkid == 19301 and p == 18:
            bank = 1 if self.save.night else 0
        tex = self._tex(pkid, fr.image, bank)
        tw, th = (o.tw or o.w), (o.th or o.h)
        left = gx + gsx * (x + o.anchor_x * sx)
        top = gy + gsy * (y + o.anchor_y * sy)
        w, h = tw * sx * gsx, th * sy * gsy
        if w <= 0 or h <= 0:
            return
        u0, v0, u1, v1 = fr.u0 * tex.w, fr.v0 * tex.h, fr.u1 * tex.w, fr.v1 * tex.h
        out.append(dict(stage='fb0' if o.i40 >= M.LAYER_FB0_MIN else 'field', kind='spr', tex=tex, x0=left, y0=top,
                        x1=left + w, y1=top + h, uv=(u0, v0, u1, v1),
                        rgba=(o.color & 0xFF, (o.color >> 8) & 0xFF, (o.color >> 16) & 0xFF, M.a128(alpha)),
                        pkid=pkid, part=p))

    # ------------------------------------------------------------------ texts
    @staticmethod
    def _box(pk, p):
        o = pk.part(p)[1]
        x, y = (int(f) for f in struct.unpack_from('<2f', o.raw, 8))
        w = struct.unpack_from('<I', o.raw, 0x20)[0]
        kind = struct.unpack_from('<I', o.raw, 4)[0]
        return x, y, w, kind

    def _put(self, out, tex, x, y, w, h, alpha=128, pkid=0, part=0):
        out.append(dict(stage='field', kind='glyph', tex=tex, x0=float(x), y0=float(y), x1=float(x + w), y1=float(y + h),
                        rgba=(128, 128, 128, alpha), uv=(0, 0, tex.w, tex.h), pkid=pkid, part=part))

    def _line(self, out, codes, advs, x, y, w, kind, cellfn, cw, ch, pkid, part, ydy=TEXT_DY):
        total = sum(advs)
        if kind == KIND_CENTRE:
            pen = x + (w - total) // 2
        elif kind == KIND_RIGHT:
            pen = x + w - total
        else:
            pen = x
        for code, a in zip(codes, advs):
            self._put(out, cellfn(code), pen, y + ydy, cw, ch, 128, pkid, part)
            pen += a

    def _texts_19329(self, out, ov):
        pk = self.pk[19329]
        sv = self.save
        # nickname plate (cmd 29): two words, glyph font 19069 (16 px, full-width advance 16); FAN number (cmd 30), advance 8
        al = ov.get((19329, 29), {}).get(M.PROP_ALPHA)
        codes = self.msg(0x650 + sv.nick[0]) + self.msg(0x688 + sv.nick[1])
        x, y, w, kind = self._box(pk, 29)
        self._line(out, codes, [16] * len(codes), x, y, w, kind, self.f19069.cell, 16, 16, 19329, 29)
        digits = [1 + int(ch) for ch in str(sv.fan)]
        x, y, w, kind = self._box(pk, 30)
        self._line(out, digits, [8] * len(digits), x, y, w, kind, self.f19069.cell, 16, 16, 19329, 30)

    def _texts_icons(self, out, ov, cur):
        """Item label (message of the cursor item) in the Latin atlas 19072, left aligned in the label box."""
        pk = self.pk[self.icons_pkg]
        a = ov.get((self.icons_pkg, 27), {}).get(M.PROP_ALPHA, 1.0)
        box = 27
        mid = (LABEL_MSG8 if self.n8 else LABEL_MSG7)[cur]
        codes = self.msg(mid)
        x, y, w, kind = self._box(pk, box)
        self._line(out, codes, [self.adv(c) for c in codes], x, y, w, kind, self.atlas.cell, 32, 16, self.icons_pkg, box)

    def _small_row(self, out, part, codes, bank):
        x, y, w, kind = self._box(self.pk[19304], part)
        advs = [PITCH_SMALL if c < 100 else 24 for c in codes]
        self._line(out, codes, advs, x, y, w, kind, lambda c, b=bank: self.small.cell(c, b), 24, 16, 19304, part, ydy=0)

    def _car_text(self, out):
        """Car panel texts (19304 text helpers, narrow font 19067).  Name rows from the save's car model id; the performance
        numbers are five dashes (TRACED for car 247: the database has no figures; other cars: GUESS, not implemented)."""
        mid = self.save.car_model
        self._small_row(out, 2, SPECIAL_CODES, 0)             # class row (TRACED text)
        self._small_row(out, 3, self.msg(0x16 + mid), 0)      # full name  (RIVAL CAR 322)
        self._small_row(out, 4, self.msg(0x142 + mid), CP_BANK)   # short name (RIV322), right aligned
        for part in (6, 7, 8, 9, 10, 11):
            self._small_row(out, part, [PAL_DASH] * 5, 3)
        for part, codes in ((12, [104]), (13, [102]), (14, [103, 24]), (15, [108, 24]), (16, [107]), (17, [107])):
            self._small_row(out, part, codes, CP_BANK)        # unit labels kg / cc / PS / kg-m / rpm (TRACED cells)

    def _help_panel(self, out):
        """HOME help panel (TRACED draws 304-311, replaces the three shapes of 19241): shadow gradient above, grey panel, blue tab, line."""
        def quad(x0, y0, x1, y1, ctop, cbot):
            out.append(dict(stage='field', kind='shp', pkid=19241, verts=[(x1, y0, ctop), (x1, y1, cbot), (x0, y0, ctop), (x0, y1, cbot)]))
        quad(0, 376, 640, 392, (0, 0, 0, 0), (0, 0, 0, 38))
        quad(0, 392, 640, 448, (192, 192, 192, 128), (192, 192, 192, 128))
        quad(16, 393, 24, 414, (48, 69, 126, 128), (48, 69, 126, 128))
        quad(0, 390, 640, 392, (11, 23, 94, 128), (11, 23, 94, 128))

    def _help_text(self, out, cur):
        mid = (HELP_MSG8 if self.n8 else HELP_MSG7)[cur]
        pen = HELP_X
        for code in self.msg(mid):
            adv = 11 if code < 130 else 22
            self._put(out, self.f19068.cell(code), pen, HELP_Y + TEXT_DY - 1, 22, 22, 128, 19241, 0)
            pen += adv

    def _cp_text(self, out):
        cp = "{:,}".format(self.save.cp_k) + ",000"
        codes = []
        for ch in cp:
            codes.append(COMMA if ch == ',' else 1 + int(ch))
        cells = [(c, 0) for c in codes] + [(CP_CELL, CP_BANK)]
        advs = [self.adv(c) for c, _ in cells]
        pk = self.pk[19301]
        x, y, w, kind = self._box(pk, 11)
        total = sum(advs)
        pen = x + w - total if kind == KIND_RIGHT else x
        for (code, bank), a in zip(cells, advs):
            self._put(out, self.atlas.cell(code, bank), pen, y + TEXT_DY, 32, 16, 128, 19301, 11)
            pen += a

    # ------------------------------------------------------------------ fade-in overlay
    def overlay_alpha(self, L):
        st = self.state(L)
        if st['fade_k'] is not None:
            k = st['fade_k']
            return 0 if k <= 0 else min(128, 128 * k // HomeTimeline.FADE_LEN)   # OK-fade A = floor(128 k / 40)
        c = self.c_fade(L)
        if c < 1 or c >= FADE_LEN - 1:
            return 0
        return int(128 * (FADE_LEN - c) / float(FADE_LEN))
