#!/usr/bin/env python3
"""CONQUEST MODE sub menu of the KAIDO3 game-mode select screen (state 1 of the select screen, instance TOC 19300).

Extends modesel_scene.ModeSelScene without touching it.  Spec: native/docs/scenes/conquest_submenu.md (timeline, objects,
facts vs guesses) and native/docs/scenes/home.md section 2 (static code analysis).  Data used (all from the game files):
UI package TOC 19300 (grey row bars, gold highlight bars, three text boxes), motion bank 19297 sequences 5 (open), 6
(close), 7 (icon bar pop-out), messages 2595-2597 (CONTINUE / NEW GAME / ADVANCE NEW GAME), font atlas 19072, glyph
widths 19073.  Nothing is taken from an oracle pixel.

Timeline unit = GS trace label L (= vsync V + 1) like modesel_scene.  The pad script uses script frame numbers (a press
at script frame F is read at V = F + 16, effective at label F + 17).

Menu state machine (home.md 2.1 / 2.3, FUN_0023DD80 / FUN_0020B820):
  state 0 (icon row)  --OK on CONQUEST-->  out animation of state 0 (sequence 7 of 19299, 17 steps)  -->  state 1 enter
                                            hook: sequence 5 of 19300 (open, 18 steps), texts + highlight after the open
  state 1             --UP / DOWN-->  cursor prev / next over the enabled items (wraps: GUESS)
  state 1             --CANCEL-->  out animation sequence 6 (14 steps), then state 0 re-enters (sequence 4 of 19299 replays)
  state 1             --OK-->  target request: 40-frame fade-out overlay A = floor(128 k / 40) (FUN_0020C230), then black
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_ui as U  # noqa: E402
import modesel_scene as M  # noqa: E402

MENU_PKG = 19300
SEQ_OPEN, SEQ_CLOSE, SEQ_POP = 5, 6, 7            # 19300 open / close, 19299 icon bar pop-out (home.md 2.2)
OPEN_LEN, CLOSE_LEN, POP_LEN = 18, 14, 17         # motion bank sequence lengths
GOLD_PART0 = 12                                    # 19300 parts 12 / 13 / 14 = gold highlight of row 0 / 1 / 2 (group 4 -> 1 / 2 / 3)
TEXT_PART0 = 0                                     # 19300 parts 0 / 1 / 2 = text boxes of row 0 / 1 / 2
ITEM_MSG0 = 2595 - 709                             # message index (19075) of CONTINUE
FADE_LEN = 40                                      # mgr+0x4C = 0x28 (home.md 3.1)
DISABLED_ALPHA = 0.3                               # FUN_002217C0: items whose enable bit is clear (as the VS icon)


class SubScript(M.Script):
    """Pad script of the sub menu run: events = [(script frame, kind)], kind in X (OK), U, D (UP / DOWN), C (CANCEL)."""

    def __init__(self, start=7904, events=None, advance_new_game=True, enabled_mask=0x7):
        M.Script.__init__(self, start, presses=[])
        self.events = list(events if events is not None else [(8384, 'X'), (8684, 'X')])
        self.advance = advance_new_game          # scr+0x1F8 == 1: third row ADVANCE NEW GAME exists (parameter, not fitted)
        self.mask = enabled_mask                 # scr+0xD4 bits 0..2 = CONTINUE / NEW GAME / ADVANCE NEW GAME enabled
        self.n_items = 3 if advance_new_game else 2


class SubmenuScene(M.ModeSelScene):
    # ---- timing relative to the OK press label Lx = (script frame + 17); every value is in labels
    OUT_DELAY = 1           # sequence 7 starts this many labels after Lx (the press is read at label Lx)
    HL_HIDE = 1             # the select highlight disappears this many labels after Lx
    OPEN_GAP = 1            # steps between the end of the out animation (c = POP_LEN) and sequence 5, c = 0
    TEXT_DELAY = 1          # texts and highlight appear this many labels after sequence 5 ended (c = OPEN_LEN)
    SEL_HIDE = 1            # the gold highlight disappears this many labels after the OK press that selects an item
    ITEM_TEXT_DY = 1        # glyph cell top = text box y + 1 (as the select label, M.TEXT_DY)
    ITEM_TEXT_DX = 0        # pen start offset in pixels (centring is integer: (box w - sum of advances) // 2)
    ITEM_ROW_DY = (0, 0, 0) # extra per-row glyph offset in pixels

    def __init__(self, disc, script=None):
        script = script or SubScript()
        M.ModeSelScene.__init__(self, disc, script)
        self.pk[MENU_PKG] = U.Package(disc.entry(MENU_PKG))
        self.timeline = self._build_timeline()

    # ------------------------------------------------------------------ state machine
    def _build_timeline(self):
        """List of dict(kind, L, ...) in order; evaluates the script against the lock windows."""
        sc = self.script
        tl = []
        state, lock_until, cur = 0, 0, 0
        for f, k in sorted(sc.events):
            L = f + 17                                       # press read at V = f + 16 -> effective label V + 1
            if L < lock_until:
                continue                                     # input locked while an animation runs
            if state == 0 and k == 'X':
                out0 = L + self.OUT_DELAY
                open0 = out0 + POP_LEN + self.OPEN_GAP
                tl.append(dict(kind='open', L=L, out0=out0, open0=open0, ready=open0 + OPEN_LEN + self.TEXT_DELAY))
                state, lock_until, cur = 1, open0 + OPEN_LEN + 1, 0
            elif state == 1 and k in 'UD':
                cur = self._step(cur, 1 if k == 'D' else -1)
                tl.append(dict(kind='move', L=L, cursor=cur))
            elif state == 1 and k == 'C':
                reenter = L + CLOSE_LEN + self.OPEN_GAP
                tl.append(dict(kind='close', L=L, close0=L, reenter=reenter))
                state, lock_until = 0, reenter + 37
            elif state == 1 and k == 'X':
                tl.append(dict(kind='select', L=L, item=cur))
                state, lock_until = 2, 1 << 30
        return tl

    def _enabled(self, i):
        sc = self.script
        return i < sc.n_items and bool(sc.mask >> i & 1)

    def _step(self, cur, d):
        """Prev / next over the enabled items with wrap-around (FUN_00216270 / FUN_00216370; wrap is a GUESS)."""
        n = self.script.n_items
        for _ in range(n):
            cur = (cur + d) % n
            if self._enabled(cur):
                return cur
        return cur

    def _ev(self, L, kind):
        out = None
        for e in self.timeline:
            if e['kind'] == kind and L >= e['L']:
                out = e
        return out

    def phase(self, L):
        op, mv, cl = self._ev(L, 'open'), self._ev(L, 'move'), self._ev(L, 'close')
        if op is None:
            return dict(state=0)
        if cl is not None and cl['L'] > op['L']:
            if L < cl['reenter']:
                return dict(state=1, c_open=OPEN_LEN + 1, c_close=L - cl['close0'], cursor=0, blink0=None, text=False, op=op)
            return dict(state=0, reenter=cl['reenter'])   # state 0 re-entered: the icon row plays sequence 4 again
        cursor, blink0 = 0, op['ready']
        if mv is not None and mv['L'] > op['L']:
            cursor, blink0 = mv['cursor'], mv['L']
        return dict(state=1, c_open=L - op['open0'], c_close=None, cursor=cursor, blink0=blink0, text=(L >= op['ready']),
                    op=op)

    # ------------------------------------------------------------------ overrides
    def overrides(self, L):
        ov = M.ModeSelScene.overrides(self, L)
        ph = self.phase(L)
        if ph['state'] == 0:
            if 'reenter' in ph:                              # sequence 4 replay (icon pop-in) after the close: GUESS timing
                c = L - ph['reenter']
                self._play(ov, 19299, M.SEQ_ICONS, c)
                n4 = self.bank.seq(M.SEQ_ICONS).length
                cur = self.cursor_at(L)                      # select highlight re-arms after the pop-in (GUESS)
                if c <= n4:
                    ov[(19299, M.HIGHLIGHT_OBJ0 + cur)][M.PROP_ALPHA] = 0.0
                else:
                    k = (c - n4 - 1) % M.BLINK_PERIOD
                    ov[(19299, M.HIGHLIGHT_OBJ0 + cur)][M.PROP_ALPHA] = self.bank.seq(M.SEQ_BLINK).value(0, M.PROP_ALPHA, k, 1.0)
            return ov
        op = ph['op']
        if ph['c_open'] >= 0:                                # CANCEL help is active from the state 1 enter hook (sequence 5 c = 0) on
            ov.setdefault((19241, 2), {})[M.PROP_BANK] = 0
        for i in range(6):                                   # the select highlight is hidden from the press on
            if L >= op['L'] + self.HL_HIDE:
                ov.setdefault((19299, M.HIGHLIGHT_OBJ0 + i), {})[M.PROP_ALPHA] = 0.0
        self._play(ov, 19299, SEQ_POP, POP_LEN + 1 if ph['c_close'] is not None else L - op['out0'])
        if ph['c_open'] >= 0:
            self._play(ov, MENU_PKG, SEQ_OPEN, ph['c_open'])
        if ph['c_close'] is not None:
            self._play(ov, MENU_PKG, SEQ_CLOSE, ph['c_close'])
        # gold highlight: only the cursor row, blink = sequence 0 alpha (restarts at every move, like the select screen)
        for r in range(3):
            ov.setdefault((MENU_PKG, GOLD_PART0 + r), {})[M.PROP_ALPHA] = 0.0
        sel = self._ev(L, 'select')
        hidden = ph['c_close'] is not None or (sel is not None and L >= sel['L'] + self.SEL_HIDE)
        if ph['blink0'] is not None and L >= ph['blink0'] and not hidden:
            k = (L - ph['blink0']) % M.BLINK_PERIOD
            ov[(MENU_PKG, GOLD_PART0 + ph['cursor'])][M.PROP_ALPHA] = self.bank.seq(M.SEQ_BLINK).value(0, M.PROP_ALPHA, k, 1.0)
        return ov

    def _play(self, ov, pkg, seq_id, cc):
        sq = self.bank.seq(seq_id)
        for (obj, prop) in sq.tracks:
            cur = ov.get((pkg, obj), {}).get(prop, self._default(self._node(pkg, obj), prop))
            ov.setdefault((pkg, obj), {})[prop] = sq.value(obj, prop, cc, cur)

    # ------------------------------------------------------------------ items
    def items(self, L):
        ph = self.phase(L)
        if ph['state'] == 0:
            return M.ModeSelScene.items(self, L)
        ov = self.overrides(L)
        out = []
        front, back = self.art_pics(L)
        for pkid in M.PACKAGES:
            self._walk(pkid, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, front, back, L)
        if ph['c_open'] >= 0 or ph['c_close'] is not None:
            self._walk(MENU_PKG, -1, 0.0, 0.0, 1.0, 1.0, 1.0, ov, out, front, back, L)
        return out

    def _walk(self, pkid, gid, gx, gy, gsx, gsy, galpha, ov, out, front, back, L):
        if pkid != MENU_PKG:
            return M.ModeSelScene._walk(self, pkid, gid, gx, gy, gsx, gsy, galpha, ov, out, front, back, L)
        pk = self.pk[pkid]
        ph = self.phase(L)
        for p, t, o in reversed(pk.group_parts(gid)):
            P = ov.get((pkid, p), {})
            x, y = P.get(M.PROP_X, self._default(o, M.PROP_X)), P.get(M.PROP_Y, self._default(o, M.PROP_Y))
            sx, sy = P.get(M.PROP_SX, self._default(o, M.PROP_SX)), P.get(M.PROP_SY, self._default(o, M.PROP_SY))
            al = P.get(M.PROP_ALPHA, self._default(o, M.PROP_ALPHA))
            if t == 1:
                self._walk(pkid, o.id, gx + gsx * x, gy + gsy * y, gsx * sx, gsy * sy, galpha * al, ov, out, front, back, L)
            elif t == 0:
                self._sprite(pkid, p, o, P, x, y, sx, sy, galpha * al, gx, gy, gsx, gsy, out, front, back)
            elif t == 3 and ph['text']:
                self._item_text(p, o, galpha * al, gx, gy, out)

    def _item_text(self, p, box, alpha, gx, gy, out):
        row = p - TEXT_PART0
        if row >= self.script.n_items:
            return
        if not self._enabled(row):
            alpha *= DISABLED_ALPHA
        if M.a128(alpha) <= 0:
            return
        codes = []
        for code in self.msgs.msgs[ITEM_MSG0 + row]:
            if code == 0xFFFF:
                break
            codes.append(code)
        adv = [self.widths[1 + c] if 1 + c < len(self.widths) else 22 for c in codes]
        bx, by = (int(f) for f in struct.unpack_from('<2f', box.raw, 8))
        bw = struct.unpack_from('<I', box.raw, 0x20)[0]
        kind = struct.unpack_from('<I', box.raw, 4)[0]
        pen = int(gx) + bx + self.ITEM_TEXT_DX
        if kind == 0x12:                                     # centred text box (0x11 = left aligned, as the select label)
            pen += (bw - sum(adv)) // 2
        y0 = int(gy) + by + self.ITEM_TEXT_DY + self.ITEM_ROW_DY[row]
        for code, a in zip(codes, adv):
            out.append(dict(stage='field', kind='glyph', tex=self.atlas.cell(code), x0=float(pen), y0=float(y0),
                            x1=float(pen + 32), y1=float(y0 + 16), rgba=(128, 128, 128, M.a128(alpha)),
                            uv=(0, 0, 32, 16), pkid=MENU_PKG, part=p))
            pen += a

    # ------------------------------------------------------------------ fade-out after the target request
    def overlay_alpha(self, L):
        sel = self._ev(L, 'select')
        if sel is not None:
            k = L - sel['L']
            return 128 * k // FADE_LEN if 0 <= k < FADE_LEN else 128
        return M.ModeSelScene.overlay_alpha(self, L)

    def black_from(self):
        """First label from which the frame is black (target screen loading), or None."""
        sel = self._ev(1 << 30, 'select')
        return None if sel is None else sel['L'] + FADE_LEN
