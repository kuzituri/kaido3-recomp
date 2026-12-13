#!/usr/bin/env python3
"""Score a course_render.py render (--raw PNG) against the oracle race frame (race_start.md 13).
  python -I native/tools/race_score.py RENDER.png [--ref build/native_ref/re/race/oracle_f4580.ppm] [--frame 4580]
Prints masked PSNR (plain and compare_native --deinterlace-aware, drop-last-col), per-region breakdown, and the display-filter variants."""
import argparse, os, sys
import numpy as np
from PIL import Image
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compare_native as cn   # noqa: E402

MASK = [(10, 10, 285, 62), (200, 222, 428, 402), (440, 245, 625, 425)]          # text, car, HUD gauges (x0, y0, x1, y1)
REGIONS = {'sky': [(290, 0, 640, 60)], 'far (mountains/gantry/hills)': [(0, 75, 420, 175)],
           'near road': [(240, 176, 420, 222), (0, 290, 200, 448)], 'left wall': [(62, 190, 215, 245)],
           'grandstand': [(400, 10, 640, 170)]}


def vfilter(img, kind):
    """Vertical display filters on a progressive render. 'garage' = even rows (7/32,1/2,9/32) | odd rows (15/32,1/2,1/32) each on the rows (y-1, y, y+1) of its own output row y (odd rows: weights shifted half a row);
    'sym' = (1/4,1/2,1/4); 'none'."""
    a = img.astype(np.float64)
    up = np.vstack([a[:1], a[:-1]]); dn = np.vstack([a[1:], a[-1:]]); dn2 = np.vstack([dn[1:], dn[-1:]])
    if kind == 'sym': return 0.25 * up + 0.5 * a + 0.25 * dn
    if kind == 'sym5':
        up2 = np.vstack([up[:1], up[:-1]]); return (up2 + 4 * up + 6 * a + 4 * dn + np.vstack([dn[1:], dn[-1:]])) / 16.0
    if kind == 'garage':
        out = a.copy()
        out[0::2] = (7 / 32) * up[0::2] + 0.5 * a[0::2] + (9 / 32) * dn[0::2]
        out[1::2] = (15 / 32) * up[1::2] + 0.5 * a[1::2] + (1 / 32) * dn[1::2]
        return out
    return a


def mask_of(rects, h=448, w=640):
    m = np.zeros((h, w), bool)
    for x0, y0, x1, y1 in rects: m[y0:y1, x0:x1] = True
    return m


def db(mse): return 99.0 if mse <= 1e-9 else 10 * np.log10(255.0 ** 2 / mse)


def plain(o, c, keep):          # drop last column like compare_native
    e = ((o - c) ** 2).mean(axis=2)[:, :-1]; k = keep[:, :-1]
    return db(e[k].mean())


SHADOW = (120, 330, 470, 448)   # car shadow / contact strip under the car (the native course pass draws it, the prototype does not)


def native_report(o, even, odd, frame):
    """Native captures (progressive, GARAGE method of compare_native --native-odd): `even` = capture with the even-field recipe (shader flag 64),
    `odd` = capture with --field-phase-odd (192). Even output rows of the oracle are scored against `even`, odd rows against `odd`
    (deinterlace_aware_psnr odd=...); `woven` = even rows of `even` + odd rows of `odd`, used for the per-region numbers."""
    for title, rects in (('text / car / HUD masked', MASK), ('+ shadow strip', MASK + [SHADOW])):
        ex = mask_of(rects); keep = ~ex
        d = cn.deinterlace_aware_psnr(frame, o, even, even, exclude=ex, odd=(odd, odd))
        d0 = cn.deinterlace_aware_psnr(frame, o, even, even, exclude=ex)
        print('native %-26s plain even-only %6.2f | GARAGE method (deint-aware, --native-odd) %6.2f (fieldA %.2f fieldB %.2f) | even-only deint %6.2f'
              % (title, plain(o, even, keep), d[0], d[1], d[2], d0[0]))
    ex = mask_of(MASK + [SHADOW]); keep = ~ex
    print('per region, native (text / car / HUD / shadow masked): plain even-only | GARAGE method (deint-aware with --native-odd) | even-only deint:')
    for name, rects in REGIONS.items():
        k = mask_of(rects) & keep
        d = cn.deinterlace_aware_psnr(frame, o, even, even, exclude=~k, odd=(odd, odd))[0]
        d0 = cn.deinterlace_aware_psnr(frame, o, even, even, exclude=~k)[0]
        print('  %-30s %6.2f | %6.2f | %6.2f   px %d  mean ref %s native %s' % (name, db(((o - even) ** 2).mean(axis=2)[k].mean()), d, d0, k.sum(),
              np.round(o[k].mean(0)).astype(int), np.round(even[k].mean(0)).astype(int)))


def main(a=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--native-odd', metavar='PPM', help='native capture with --field-phase-odd: report the native frame the GARAGE way (render = the even-recipe capture)')
    ap.add_argument('render'); ap.add_argument('--ref', default='build/native_ref/re/race/oracle_f4580.ppm'); ap.add_argument('--frame', type=int, default=4580)
    ns = ap.parse_args(a)
    o = np.asarray(Image.open(ns.ref).convert('RGB'), np.float64)
    r = np.asarray(Image.open(ns.render).convert('RGB'), np.float64)
    if ns.native_odd:
        native_report(o, r, np.asarray(Image.open(ns.native_odd).convert('RGB'), np.float64), ns.frame)
        return
    ex = mask_of(MASK); keep = ~ex
    print('%-34s %8s %8s %8s' % ('filter', 'plain', 'deint', 'ground'))
    for kind in ('none', 'sym', 'sym5', 'garage'):
        c = vfilter(r, kind)
        d = cn.deinterlace_aware_psnr(ns.frame, o, c, c, exclude=ex)[0]
        gk = keep.copy(); gk[:180] = False
        print('%-34s %8.2f %8.2f %8.2f' % (kind, plain(o, c, keep), d, plain(o, c, gk)))
    print('per region (plain, unfiltered | woven GARAGE field filter A even / B odd), dB, and mean abs error:')
    for name, rects in REGIONS.items():
        k = mask_of(rects) & keep
        e0 = ((o - r) ** 2).mean(axis=2)[k].mean(); g = vfilter(r, 'garage'); e1 = ((o - g) ** 2).mean(axis=2)[k].mean()
        print('  %-30s %6.2f | %6.2f   px %d  mean ref RGB %s render %s' % (name, db(e0), db(e1), k.sum(), np.round(o[k].mean(0)).astype(int), np.round(r[k].mean(0)).astype(int)))
    # high-frequency check: vertical vs horizontal gradient energy ratio in road / sky regions
    for name, rects in (('road (240,176,420,222)', [(240, 176, 420, 222)]), ('sky', REGIONS['sky'])):
        k = mask_of(rects)
        def ratio(im):
            gv = np.abs(np.diff(im.mean(axis=2), axis=0))[:-0 or None]; gh = np.abs(np.diff(im.mean(axis=2), axis=1))
            return (gv[k[:-1]].mean()) / (gh[k[:, :-1]].mean() + 1e-9)
        print('  vert/horiz gradient energy %-24s ref %.3f render %.3f render+garage %.3f' % (name, ratio(o), ratio(r), ratio(vfilter(r, 'garage'))))


if __name__ == '__main__':
    main()
