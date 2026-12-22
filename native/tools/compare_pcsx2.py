#!/usr/bin/env python3
"""Score native captures against pictures of pcsx2_capture.py, field by field (native/docs/pcsx2_compare.md).
  python -I native/tools/compare_pcsx2.py --pcsx2 DIR --odd-rows NATIVE_DIR --even-rows NATIVE_DIR --offset 50 --newest-odd-rows odd
      [--swap-rows] [--exclude-rects FILE --rects-frame N] [--mask x0,y0,x1,y1 ...]
A picture p_<k> holds the field drawn at count k and the one drawn at k - 1. Native frame = drawn count - offset (one number per scene).
--newest-odd-rows: parity of the counts at which the odd rows (fbp 140) are the new ones. Both kinds of rows are compared with native
rows 2r: the --field-phase-odd picture is moved up by one line. --swap-rows: the field buffers belong to the other rows (LOAD SYSTEM DATA;
there native draws both fields itself, so native rows 2r + 1 are used for the odd rows)."""
import argparse, os, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compare_native as cn   # noqa: E402


def main():
    p = argparse.ArgumentParser(); p.add_argument('--pcsx2', required=True); p.add_argument('--odd-rows', required=True); p.add_argument('--even-rows', required=True)
    p.add_argument('--offset', type=int, required=True); p.add_argument('--newest-odd-rows', choices=('odd', 'even'), required=True)
    p.add_argument('--swap-rows', action='store_true'); p.add_argument('--exclude-rects'); p.add_argument('--rects-frame', type=int)
    p.add_argument('--mask', action='append', default=[], type=lambda s: [int(v) for v in s.split(',')]); a = p.parse_args()
    rects = list(a.mask) + (list(cn.load_rects(a.exclude_rects)(a.rects_frame)) if a.exclude_rects else [])
    keep = ~cn.rect_mask(rects)[:, :-1]; scores = []
    for name in sorted(f for f in os.listdir(a.pcsx2) if f.startswith('p_') and f.endswith('.ppm')):
        k = int(name[2:-4]); new = 1 if (k & 1) == (a.newest_odd_rows == 'odd') else 0
        files = {q: os.path.join(a.odd_rows if q else a.even_rows, 'frame_%06d.ppm' % (k - (q != new) - a.offset)) for q in (0, 1)}
        if not all(os.path.isfile(f) for f in files.values()): continue
        pic = cn.load_ppm(os.path.join(a.pcsx2, name)).astype(np.float64)[:, :-1]; db = {}; se = n = 0
        for q in (0, 1):
            nat = cn.load_ppm(files[q])[:, :-1]
            e = ((pic[(1 - q if a.swap_rows else q)::2] - nat[(q if a.swap_rows else 0)::2]) ** 2)[keep[(1 - q if a.swap_rows else q)::2]]; se += e.sum(); n += e.size
            db[q] = 10 * np.log10(65025 / max(e.mean(), 1e-9))
        scores.append(10 * np.log10(65025 / max(se / n, 1e-9)))
        print('count %d: %.2f dB (odd rows %.2f, even rows %.2f)' % (k, scores[-1], db[1], db[0]))
    if not scores: raise SystemExit('no common frames')
    print('%d frames, min %.2f, mean %.2f dB' % (len(scores), min(scores), sum(scores) / len(scores)))


if __name__ == '__main__': main()
