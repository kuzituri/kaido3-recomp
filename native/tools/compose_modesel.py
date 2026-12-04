#!/usr/bin/env python3
"""KAIDO3 game-mode select screen (screen id 15) and the Start fade-out: reference compositor.

Spec of the native port (PROGRESSIVE 640x448 frames, one animation state per frame), built on the load-screen UI
pipeline: the scene (object walk, motion-bank sequences, game logic) is modesel_scene.py, the renderer is
kaido_ui_scene.UiComposer (GS rasteriser model of compose_load.py, textures bound directly).  Spec: native/docs/scenes/
mode_select.md (sections 13-16), engine: native/docs/ui_engine.md.

Candidate frames are indexed by the GAME VSYNC V (candidate(V) = state of GS trace label V + 1).  The oracle frames
(build/native_ref/frames_modesel, F = oracle frame index) are interlaced: rows of parity (F & 1) show V = F + 10, the other
rows V = F + 9 (mode_select.md 15.1).  Scoring uses compare_native.deinterlace_aware_psnr (interlace-aware metric, --field-aware = the legacy same-parity
metric): field A = the oracle rows of parity (F & 1) vs candidate(F + 10), field B = the other rows vs candidate(F + 9),
every oracle field row r against candidate row 2r (parity independent); x = 639 is dropped.

Modes (--mode):
  prog   (default) progressive candidates: every item drawn at full height into one 640x448 buffer, no field copy.
  field  diagnosis: the oracle's own GS frame structure (full-resolution backdrop, field buffers, field copy), woven by
         the same timing rule; shows how far the item list / parameters are from the oracle independent of the
         progressive simplification.

Usage:
  python -I native/tools/compose_modesel.py --oracle build/native_ref/frames_modesel --range 8100 8500 [--out-dir DIR]
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compare_native as CN  # noqa: E402
import compose_load as C  # noqa: E402
import compose_load2 as L2  # noqa: E402
import kaido_ui_scene as S  # noqa: E402
import modesel_scene as M  # noqa: E402

REPO = C.REPO
ORACLE = os.path.join(REPO, 'build', 'native_ref', 'frames_modesel')
TITLE_DIR = os.path.join(REPO, 'build', 'native_ref', 'frames_title')   # un-faded title under the Start fade-out quad
TEXT_MARGIN_X, TEXT_MARGIN_Y = 2, 2                                     # text-exclusion rects: margin around a text draw (px / rows)
FADE_OUT_LEN = 30                                                       # steps of the movie-scene fade-out
V_OF_FRAME_A, V_OF_FRAME_B = 10, 9                                      # oracle frame F: V = F + 10 (parity F & 1), F + 9


# ---------------------------------------------------------------- items -> GS events
def field_fbp(L):
    return 210 if L % 2 == 0 else 140


def _fclear(F):
    return [L2.base(fbp=F, scissor=[32 * i, 32 * i + 31, 0, 224], verts=[
        [L2.OFX + L2.STRIP * i, L2.OFY_FIELD, 0, 0, 0, 0, 0, 0],
        [L2.OFX + L2.STRIP * (i + 1), L2.OFY_FIELD + 3584, 0, 0, 0, 0, 0, 0]]) for i in range(20)]


def _glow(L, F):
    """Field copy of the backdrop buffer (2-row box filter): two taps, ALPHA Cs*FIX/128 then Cs*FIX/128 + Cd."""
    par = L & 1
    out = []
    for tap, alpha in ((0, L2.ALPHA_HALF), (1, L2.ALPHA_ADD)):
        v0 = (9 if par == 0 else 1) + 16 * tap
        for i in range(20):
            out.append(L2.base(tme=1, abe=1, fst=1, alpha=alpha, test=L2.TEST_TEX, fbp=F, scissor=[32 * i, 32 * i + 31, 0, 224],
                               verts=[[L2.OFX - 8 + L2.STRIP * i, L2.OFY_FIELD, L2.STRIP * i, v0, 128, 128, 128, 128],
                                      [L2.OFX - 8 + L2.STRIP * (i + 1), L2.OFY_FIELD + 3584, L2.STRIP * (i + 1), v0 + 7168,
                                       128, 128, 128, 128]]))
    return out


def _fade_strips(F, a):
    return [L2.base(abe=1, alpha=L2.ALPHA_BLEND, fbp=F, scissor=[32 * i, 32 * i + 31, 0, 224],
                    verts=[[L2.OFX + L2.STRIP * i, L2.OFY_FIELD, 0, 0, 0, 0, 0, a],
                           [L2.OFX + L2.STRIP * (i + 1), L2.OFY_FIELD + 3584, 0, 0, 0, 0, 0, a]]) for i in range(20)]


class Geom:
    """Stage geometry: fb0 = full resolution (x - 0.5, y - 0.5); field = half height (x - 0.5, y / 2 - 0.25)."""

    def __init__(self, stage, L, F, prog=False):
        """prog False = the oracle's two-stage structure; True = progressive full-height draw, parity independent:
        backdrop-stage items at y - 0.5 (fb0 geometry), field-stage items at y - 1 (a field row r point-samples the
        scene at full-height row 2r, mode_select.md section 17)."""
        self.field = stage == 'field' and not prog
        self.dy = -1.0 if (prog and stage == 'field') else -0.5
        self.ofy = S.OFY_FIELD if self.field else S.OFY_FB0
        self.fbp = F if self.field else 0
        self.sc = [0, 639, 0, 223] if self.field else [0, 639, 0, 447]
        self.par = 8 if L % 2 == 0 else 0

    def x(self, v):
        return v - 0.5

    def y(self, v):
        return v / 2 - 0.25 if self.field else v + self.dy


def item_events(it, g):
    if it['kind'] == 'spr':
        return S.quad_events(g.ofy, g.par, g.fbp, g.sc, it['tex'], g.x(it['x0']), g.y(it['y0']), g.x(it['x1']), g.y(it['y1']),
                             it['uv'], it['rgba'])
    if it['kind'] == 'glyph':
        tex = it['tex']
        vx0, vx1 = S.OFX + S.q16(g.x(it['x0'])), S.OFX + S.q16(g.x(it['x1']))
        vy0, vy1 = g.ofy + S.q16(g.y(it['y0'])), g.ofy + S.q16(g.y(it['y1']))
        r, gg, b, a = it['rgba']
        return [S.base(prim=6, tme=1, abe=1, fbp=g.fbp, scissor=g.sc, ofy=g.ofy + g.par, test=0x3000D,
                       clamp=S.clamp_reg(tex.w, tex.h), tex=tex,
                       verts=[[vx0, vy0, 0, 0, r, gg, b, a], [vx1, vy1, tex.w * 16, tex.h * 16, r, gg, b, a]])]
    if it['kind'] == 'shp':
        vs = [[S.OFX + S.q16(g.x(x)), g.ofy + S.q16(g.y(y)), 0, 0] + list(col) for x, y, col in it['verts']]
        return [S.base(prim=4, tme=0, abe=1, iip=1, fbp=g.fbp, scissor=g.sc, ofy=g.ofy + g.par, verts=[list(v) for v in vs[i:i + 3]])
                for i in range(len(vs) - 2)]
    raise ValueError(it['kind'])


def label_events(scene, L, mode):
    """GS event list of label L.  mode 'field': the oracle's frame structure (the field of label L);
    mode 'prog': one progressive full-height frame."""
    F = field_fbp(L)
    items = scene.items(L)
    ev = list(L2.gen_clear0())
    ov = scene.overlay_alpha(L)
    if mode == 'field':
        for it in items:
            if it['stage'] == 'fb0':
                ev += item_events(it, Geom('fb0', L, F))
        ev += _fclear(F) + _glow(L, F)
        for it in items:
            if it['stage'] == 'field':
                ev += item_events(it, Geom('field', L, F))
        if ov > 0:
            ev += _fade_strips(F, ov)
    else:
        for it in items:
            g = Geom(it['stage'], L, F, True)
            g.par = 0
            ev += item_events(it, g)
        if ov > 0:
            ev.append(S.base(prim=6, tme=0, abe=1, fbp=0, scissor=[0, 639, 0, 447], ofy=S.OFY_FB0, test=L2.TEST_FLAT,
                             verts=[[S.OFX - 8, S.OFY_FB0 - 8, 0, 0, 0, 0, 0, ov],
                                    [S.OFX + 640 * 16 - 8, S.OFY_FB0 + 448 * 16 - 8, 0, 0, 0, 0, 0, ov]]))
    return [dict(e, t='draw', vs=L) for e in ev]


def fb0_rgb(vram):
    ys, xs = np.divmod(np.arange(448 * 640), 640)
    v = vram.read_ct32(0, 10, xs, ys)
    return np.stack([v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF], axis=-1).astype(np.uint8).reshape(448, 640, 3)


class Renderer:
    def __init__(self, game, script=None, oracle=ORACLE, title=TITLE_DIR):
        self.disc = C.Disc(game)
        self.scene = M.ModeSelScene(self.disc, script)
        self.sc = self.scene.script
        self.oracle, self.title = oracle, title
        self._cache = {}
        self._title = {}

    def title_frame(self, i):
        if i not in self._title:
            self._title[i] = C.load_ppm(os.path.join(self.title, 'frame_%05d.ppm' % i))
        return self._title[i]

    def render_label(self, L, mode):
        comp = S.UiComposer({'events': label_events(self.scene, L, mode)}, b'', self.disc)
        res = {}

        def on_end(v, c):
            res['img'] = fb0_rgb(c.vram) if mode == 'prog' else C.field_rows(c.vram, field_fbp(L))

        comp.run(L, on_end)
        return res['img']

    def fade_out(self, V):
        """Fade-out of the title movie: black quad over the un-faded title frame V - 10 (one alpha for all rows)."""
        k = V - self.sc.P
        a = 0 if k <= 0 else min(128, int(128.0 * k / FADE_OUT_LEN + 0.5))
        t = self.title_frame(V - V_OF_FRAME_A).astype(np.int64)
        return ((t * (128 - a) + 64) >> 7).astype(np.uint8)

    def candidate(self, V, mode='prog'):
        """Progressive candidate frame of game vsync V (uint8 448x640x3)."""
        key = (V, mode)
        if key in self._cache:
            return self._cache[key]
        if V < self.sc.P:
            img = self.title_frame(V - V_OF_FRAME_A)
        elif V <= self.sc.P + FADE_OUT_LEN:
            img = self.fade_out(V)
        elif V < self.sc.C:
            img = np.zeros((448, 640, 3), np.uint8)
        elif mode == 'prog':
            img = self.render_label(V + 1, 'prog')
        else:
            img = self.weave_field(V)
        self._cache[key] = img
        if len(self._cache) > 96:
            self._cache.pop(next(iter(self._cache)))
        return img

    def weave_field(self, V):
        """mode 'field': the frame of vsync V assembled from its own field and the previous label's field."""
        out = np.empty((448, 640, 3), np.uint8)
        for L in (V, V + 1):
            p = (L - 1) % 2                         # label L fills the rows of parity (L - 1) & 1
            out[p::2] = self.render_label(L, 'field')
        return out

    # ---- text-exclusion rule (DESIGN.md "Acceptance rule for text-heavy screens") ----
    def is_text(self, it):
        """True for a draw whose SOURCE is text: a glyph-font cell draw (kind 'glyph').  Decided by the draw's kind only."""
        return it['kind'] == 'glyph'

    def text_labels_valid(self, V):
        """Does the scene draw (its own items) in the frame of game vsync V?  (movie / title-fade frames: no.)"""
        return V >= self.sc.C

    def text_rects(self, F):
        """Text rectangles of oracle frame F: union of the screen-space bounding boxes of the scene's text draws
        (is_text) of both candidates the frame is woven from (V = F + 10 and F + 9), each grown by TEXT_MARGIN_X columns
        and TEXT_MARGIN_Y rows on every side (covers the edge sampling of the point-sampled field rows).  Prog geometry:
        x - 0.5, y - 1 (field stage) / y - 0.5 (fb0 stage).  Half-open pixel rects [x0, y0, x1, y1]; nothing is read from an
        oracle frame."""
        out = set()
        for V in (F + V_OF_FRAME_A, F + V_OF_FRAME_B):
            if not self.text_labels_valid(V):
                continue
            for it in self.scene.items(V + 1):
                if not self.is_text(it):
                    continue
                dy = -1.0 if it['stage'] == 'field' else -0.5
                x0 = int(np.floor(it['x0'] - 0.5)) - TEXT_MARGIN_X
                x1 = int(np.ceil(it['x1'] - 0.5)) + TEXT_MARGIN_X
                y0 = int(np.floor(it['y0'] + dy)) - TEXT_MARGIN_Y
                y1 = int(np.ceil(it['y1'] + dy)) + TEXT_MARGIN_Y
                out.add((max(0, x0), max(0, y0), min(640, x1), min(448, y1)))
        return sorted(out)

    def score(self, F, mode='prog', field_aware=False, text_mask=False):
        ref = C.load_ppm(os.path.join(self.oracle, 'frame_%05d.ppm' % F))
        cur = self.candidate(F + V_OF_FRAME_A, mode)
        prev = self.candidate(F + V_OF_FRAME_B, mode)
        metric = CN.deinterlace_aware_psnr if (mode == 'prog' and not field_aware) else CN.field_aware_psnr
        mask = None
        self.last_excluded = 0.0
        if text_mask:
            mask = CN.rect_mask(self.text_rects(F))
            self.last_excluded = float(mask[:, :-1].mean())
        return metric(F, ref, cur, prev, exclude=mask), cur


def save_png(path, img):
    from PIL import Image
    Image.fromarray(img).save(path)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--oracle', default=ORACLE, help='directory with the oracle frames (frame_NNNNN.ppm)')
    ap.add_argument('--title', default=TITLE_DIR, help='un-faded title frames (fade-out underlay)')
    ap.add_argument('--range', type=int, nargs=2, metavar=('A', 'B'), required=True, help='oracle frames A..B')
    ap.add_argument('--mode', choices=('prog', 'field'), default='prog')
    ap.add_argument('--field-aware', action='store_true', help='legacy row-by-row field-aware metric (prog mode)')
    ap.add_argument('--out-dir', help='write the candidate frames (PNG) here')
    ap.add_argument('--step', type=int, default=1, help='score every Nth frame')
    a = ap.parse_args(argv)
    r = Renderer(a.game, oracle=a.oracle, title=a.title)
    if a.out_dir:
        os.makedirs(a.out_dir, exist_ok=True)
    vals = []
    for F in range(a.range[0], a.range[1] + 1, a.step):
        (comb, pa, pb, plain), img = r.score(F, a.mode, a.field_aware)
        vals.append((comb, F))
        print('frame %d score %.2f  fieldA %.2f  fieldB %.2f  plain %.2f' % (F, comb, pa, pb, plain), flush=True)
        if a.out_dir:
            save_png(os.path.join(a.out_dir, 'modesel_%05d.png' % F), img)
    lo = min(vals)
    print('range %d-%d (%s): min %.2f (frame %d) mean %.2f over %d frames' % (
        a.range[0], a.range[1], a.mode, lo[0], lo[1], sum(v for v, _ in vals) / len(vals), len(vals)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
