#!/usr/bin/env python3
"""KAIDO3 HOME screen (screen 0x0D): fade-in / build and static HOME, reference compositor and scorer.

Same renderer, timing rule and metrics as compose_modesel.py (progressive candidates, deinterlace-aware scoring, --field-aware
legacy metric); the scene is home_scene.HomeScene (player values from the memory-card save, read-only).  Spec:
native/docs/scenes/home.md ("Python reference").

Usage:
  python -I native/tools/compose_home.py --oracle build/native_ref/frames_home --range 8810 9084 [--out-dir DIR]
  --first L        label of the first HOME draw (frames_home 8756, frames_home2 9416)
  --regions        print per-region squared-error shares (header, CP, car panel, plate, rows, art, icons, label, help, footer)
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402
import compose_modesel as CM  # noqa: E402
import home_scene as HS  # noqa: E402

REPO = C.REPO
ORACLE = os.path.join(REPO, 'build', 'native_ref', 'frames_home')

# full-resolution regions (y0, y1, x0, x1) for diagnosis (TRACED geometry of the static HOME)
REGIONS = {
    'header': (0, 100, 0, 330), 'cp': (0, 48, 330, 640), 'carpanel': (48, 120, 330, 640), 'plate': (120, 150, 240, 640),
    'rows+marks': (150, 260, 220, 640), 'art+arcs': (48, 300, 0, 330), 'label': (260, 300, 0, 330),
    'icons': (300, 390, 0, 640), 'help': (390, 448, 0, 640)}


class HomeRenderer(CM.Renderer):
    def __init__(self, game, script=None, oracle=ORACLE, mc=None):
        self.disc = C.Disc(game)
        self.scene = HS.HomeScene(self.disc, script or HS.HomeScript(), mc=mc)
        self.sc = self.scene.script
        self.oracle = oracle
        self._cache = {}

    def is_text(self, it):
        return self.scene.is_text_item(it)

    def text_labels_valid(self, V):
        return V + 1 >= self.sc.first

    def candidate(self, V, mode='prog'):
        key = (V, mode)
        if key in self._cache:
            return self._cache[key]
        if V + 1 < self.sc.first:
            img = np.zeros((448, 640, 3), np.uint8)
        elif mode == 'prog':
            img = self.render_label(V + 1, 'prog')
        else:
            img = self.weave_field(V)
        self._cache[key] = img
        if len(self._cache) > 96:
            self._cache.pop(next(iter(self._cache)))
        return img


def region_report(ref, cur, prev, F):
    """Per-region share of the squared error (deinterlace-aware sampling: oracle field row r vs candidate row 2r)."""
    o = ref.astype(np.float64)[:, :-1]
    pa = F & 1
    res = {}
    a, b = cur.astype(np.float64)[0::2, :-1], prev.astype(np.float64)[0::2, :-1]
    err = np.zeros((448, 639))
    err[pa::2] = ((a - o[pa::2]) ** 2).mean(axis=2)
    err[1 - pa::2] = ((b - o[1 - pa::2]) ** 2).mean(axis=2)
    tot = err.sum()
    for name, (y0, y1, x0, x1) in REGIONS.items():
        res[name] = (err[y0:y1, x0:min(x1, 639)].sum() / tot if tot else 0.0, err[y0:y1, x0:min(x1, 639)].mean())
    return res


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--oracle', default=ORACLE)
    ap.add_argument('--range', type=int, nargs=2, metavar=('A', 'B'), required=True)
    ap.add_argument('--first', type=int, default=8756)
    ap.add_argument('--cursor', type=int, default=0)
    ap.add_argument('--script', help="input script 'T:button,...' (native / oracle syntax): HOME cursor, OK-fade and GARAGE "
                                     "placeholder follow its presses (home.md section 10); default = static cursor")
    ap.add_argument('--blink0', type=int)
    ap.add_argument('--mc')
    ap.add_argument('--mode', choices=('prog', 'field'), default='prog', help='field = the oracle frame structure (diagnosis)')
    ap.add_argument('--field-aware', action='store_true')
    ap.add_argument('--regions', action='store_true')
    ap.add_argument('--text-mask', action='store_true',
                    help='acceptance rule: leave the text rectangles (the scene\'s own glyph / digit draws + margin) out of the score')
    ap.add_argument('--write-rects', metavar='FILE', help='write the per-frame text rectangles as JSON for compare_native.py --exclude-rects')
    ap.add_argument('--out-dir')
    ap.add_argument('--step', type=int, default=1)
    ap.add_argument('--quiet', action='store_true')
    a = ap.parse_args(argv)
    presses = HS.parse_script(a.script) if a.script else ()
    r = HomeRenderer(a.game, HS.HomeScript(first=a.first, cursor=a.cursor, blink0=a.blink0, presses=presses),
                     oracle=a.oracle, mc=a.mc)
    if a.out_dir:
        os.makedirs(a.out_dir, exist_ok=True)
    vals = []
    acc = {}
    rects = {}
    excl = []
    for F in range(a.range[0], a.range[1] + 1, a.step):
        (comb, pa, pb, plain), img = r.score(F, a.mode, a.field_aware, a.text_mask)
        vals.append((comb, F))
        if a.write_rects:
            rects[F] = r.text_rects(F)
        if a.text_mask:
            excl.append(r.last_excluded)
        if not a.quiet:
            print('frame %d score %.2f  fieldA %.2f  fieldB %.2f  plain %.2f%s' % (
                F, comb, pa, pb, plain, '  excluded %.2f %%' % (100 * r.last_excluded) if a.text_mask else ''), flush=True)
        if a.regions:
            ref = C.load_ppm(os.path.join(a.oracle, 'frame_%05d.ppm' % F))
            for k, v in region_report(ref, img, r.candidate(F + CM.V_OF_FRAME_B), F).items():
                acc.setdefault(k, []).append(v)
        if a.out_dir:
            CM.save_png(os.path.join(a.out_dir, 'home_%05d.png' % F), img)
    lo = min(vals)
    print('range %d-%d (%s): min %.2f (frame %d) mean %.2f over %d frames' % (
        a.range[0], a.range[1], 'field-aware' if a.field_aware else 'deinterlace-aware', lo[0], lo[1],
        sum(v for v, _ in vals) / len(vals), len(vals)))
    if excl:
        print('text mask: excluded %.2f %% of the pixels (mean), max %.2f %%' % (100 * sum(excl) / len(excl), 100 * max(excl)))
    if a.write_rects:
        import json
        with open(a.write_rects, 'w') as f:
            json.dump({str(k): v for k, v in rects.items()}, f)
    if acc:
        print('region          share of error   mean sq err/px (RGB mean)')
        for k, v in acc.items():
            print('  %-12s %6.1f %%      %8.2f' % (k, 100 * np.mean([x[0] for x in v]), np.mean([x[1] for x in v])))
    return 0


if __name__ == '__main__':
    sys.exit(main())
