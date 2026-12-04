#!/usr/bin/env python3
"""CONQUEST MODE sub menu run (select -> OK on CONQUEST -> sub menu -> OK -> 40-frame fade-out): reference compositor.

Same renderer, timing rule and metrics as compose_modesel.py (progressive candidates, deinterlace-aware scoring, or
--field-aware); the scene is modesel_submenu.SubmenuScene.  Spec: native/docs/scenes/conquest_submenu.md.

Usage:
  python -I native/tools/compose_submenu.py --oracle build/native_ref/frames_home --range 8380 8440 [--out-dir DIR]
  --events 8384:X,8684:X          pad script (script frame:kind; X OK, U / D UP / DOWN, C CANCEL)
  --no-advance                    the save has no ADVANCE NEW GAME row (scr+0x1F8 != 1)
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402
import compose_modesel as CM  # noqa: E402
import modesel_submenu as SM  # noqa: E402

REPO = C.REPO
ORACLE = os.path.join(REPO, 'build', 'native_ref', 'frames_home')


class SubRenderer(CM.Renderer):
    def __init__(self, game, script=None, oracle=ORACLE, title=CM.TITLE_DIR):
        CM.Renderer.__init__(self, game, script, oracle, title)
        self.scene = SM.SubmenuScene(self.disc, script or SM.SubScript())
        self.sc = self.scene.script


def parse_events(s):
    out = []
    for tok in s.split(','):
        f, k = tok.split(':')
        out.append((int(f), k.upper()))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--oracle', default=ORACLE)
    ap.add_argument('--range', type=int, nargs=2, metavar=('A', 'B'), required=True)
    ap.add_argument('--events', default='8384:X,8684:X')
    ap.add_argument('--no-advance', action='store_true')
    ap.add_argument('--field-aware', action='store_true')
    ap.add_argument('--out-dir')
    ap.add_argument('--step', type=int, default=1)
    ap.add_argument('--quiet', action='store_true')
    a = ap.parse_args(argv)
    script = SM.SubScript(events=parse_events(a.events), advance_new_game=not a.no_advance)
    r = SubRenderer(a.game, script, oracle=a.oracle)
    if a.out_dir:
        os.makedirs(a.out_dir, exist_ok=True)
    vals = []
    for F in range(a.range[0], a.range[1] + 1, a.step):
        (comb, pa, pb, plain), img = r.score(F, 'prog', a.field_aware)
        vals.append((comb, F))
        if not a.quiet:
            print('frame %d score %.2f  fieldA %.2f  fieldB %.2f  plain %.2f' % (F, comb, pa, pb, plain), flush=True)
        if a.out_dir:
            CM.save_png(os.path.join(a.out_dir, 'submenu_%05d.png' % F), img)
    lo = min(vals)
    print('range %d-%d (%s): min %.2f (frame %d) mean %.2f over %d frames' % (
        a.range[0], a.range[1], 'field-aware' if a.field_aware else 'deinterlace-aware', lo[0], lo[1],
        sum(v for v, _ in vals) / len(vals), len(vals)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
