#!/usr/bin/env python3
"""Rebuild the KAIDO title screen (game\\MOV\\MV0\\01_TITLE.PSS) and compare it with the oracle.

Spec: native/docs/scenes/title.md. Reuses compose_movie.py (PSS/FFmpeg decode, CSC, PSNR, oracle loader).

The title has NO overlay layer: the logo, the "PRESS START BUTTON" box, the copyright line and the logo fade-in
are all part of the movie pictures of 01_TITLE.PSS (the GS trace shows only movie draws, see title.md section 4).
What earlier versions fitted as an "overlay" was the error of the fitted 4x4 kernel on sharp edges.

Exact GS model (verified bit-exact against the oracle, 99 dB, except output row 0), per vsync f (oracle numbering):
  fb0       = picture (RGB, 640x448, black outside), drawn 1:1 by the game from the IPU output tiles
  field     = two alpha passes, (Cs * 0x40 >> 7) then (Cs * 0x40 >> 7) + Cd, each pass a bilinear read of fb0
              at 2:1 minification: rows r -> fb0 y = 2r + 1.0625 / 2r + 2.0625 (+8/16 on even vsyncs) with
              4-bit bilinear weights, columns x -> fb0 x + 1 (the -0.5 vertex offset puts the sample on a texel edge,
              nearest). In output-row terms (y = 2r + parity):
                pass(y, fr) = (T[y+d] * (16 - fr) + T[y+d+1] * fr + 8) >> 4   with d = 0 (pass 1) / 1 (pass 2)
                out(y)      = (pass1 >> 1) + (pass2 >> 1)
              fr = 9 for even output rows (field of an odd vsync), fr = 1 for odd output rows (field of an even
              vsync); T = picture shifted left by one column; x = 639 reads the cleared column and is black.
  title picture i = (f - 7574) // 2 on EVEN output rows, picture j = (f - 7575) // 2 on ODD output rows
    (measured per row parity). Pictures beyond the file are clamped. Frame 9328 is a half-field transition:
    odd rows = picture 876, even rows black.
  f < 7574 or 9329 <= f < 9552: black. 00_OP restarts at 9552: movie frame m = f - 9552, picture k = m // 2 on even
    rows, on odd rows k (even m) or k + 1 (odd m) (the movie rule).

Usage:
  python -I native/tools/compose_title.py --ffmpeg <ffmpeg.exe> --table
  python -I native/tools/compose_title.py --ffmpeg <ffmpeg.exe> --frames 7600 7610 --out <dir>
"""
import argparse
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_movie as cm  # noqa: E402
from compose_movie import W, H  # noqa: E402

TITLE_PSS = 'game/MOV/MV0/01_TITLE.PSS'
MOVIE_PSS = 'game/MOV/MV0/00_OP.PSS'
TITLE_CACHE = 'build/native_ref/title/pics_rgb24.raw'
MOVIE_CACHE = 'build/native_ref/movie/pics_rgb24.raw'

T0 = 7574                 # vsync of title picture 0 (even rows)
BLACK_FROM = 9329         # first black frame of the title cut (last full picture 876 at 9327)
HALF_FRAME = 9328         # field transition: odd rows = picture 876, even rows black (measured)
MOVIE_RESTART = 9552      # 00_OP picture 0 slot after the restart
MAX_F = 10099
FR_EVEN, FR_ODD = 9, 1    # 4-bit bilinear row fractions of the even / odd output rows (GS trace: v = 9/25 and 1/17)


def field_rows(pic):
    """Two-pass field filter applied to every output row with the fraction of ITS parity (see module doc);
    returns (even_rows_image, odd_rows_image), both full height; callers pick the rows they need."""
    p = np.zeros((H + 3, W, 3), np.int64)
    p[:H, :W - 1] = pic[:, 1:]        # x + 1; column 639 and rows >= 448 read black

    def one(fr):
        acc = 0
        for d in (0, 1):
            v = (p[d:d + H] * (16 - fr) + p[d + 1:d + 1 + H] * fr + 8) >> 4
            acc = acc + (v >> 1)
        return acc
    return one(FR_EVEN), one(FR_ODD)


def weave(pa, pb):
    """Output frame: even rows from picture pa, odd rows from picture pb (None = black rows)."""
    out = np.zeros((H, W, 3), np.int64)
    if pa is not None:
        out[0::2] = field_rows(pa)[0][0::2]
    if pb is not None:
        out[1::2] = field_rows(pb)[1][1::2]
    return np.clip(out, 0, 255).astype(np.float64)


def title_frame(pics, f, mv_pics=None):
    """Oracle output frame f as (H, W, 3) float (integers 0-255)."""
    if f < T0 or BLACK_FROM <= f < MOVIE_RESTART:
        return np.zeros((H, W, 3))
    if f >= MOVIE_RESTART:
        if mv_pics is None:
            raise ValueError('movie pictures needed after 9552')
        m = f - MOVIE_RESTART
        k = min(m // 2, mv_pics.shape[0] - 1)
        kb = min(k + 1, mv_pics.shape[0] - 1) if m % 2 else k
        return weave(mv_pics[k], mv_pics[kb])
    n = pics.shape[0]
    i = min((f - T0) // 2, n - 1)
    j = min(max((f - T0 - 1) // 2, 0), n - 1)
    if f == HALF_FRAME:
        return weave(None, pics[j])
    return weave(pics[i], pics[j])


SECTIONS = [
    ('fade-in, picture 0-12 (near black)', 7574, 7598),
    ('picture ramp 7598-7657', 7598, 7658),
    ('logo fade-in (in the video) 7658-7809', 7658, 7810),
    ('hold, title 7810-9327', 7810, 9328),
    ('cut 9328 (odd rows only), black 9329-9551', 9328, 9552),
    ('00_OP restart 9552-10099', 9552, 10100),
]


def frame_psnr(out, ref):
    """Full frame excluding the oracle's black column x = 639 (it is also black here, kept out of the figure)."""
    return cm.psnr(out[:, :W - 1], ref[:, :W - 1])


def table(pics, mv_pics, oracle_dir):
    res = {}
    for f in range(T0, MAX_F + 1):
        if not os.path.exists(os.path.join(oracle_dir, 'frame_%05d.ppm' % f)):
            break
        res[f] = frame_psnr(title_frame(pics, f, mv_pics), cm.load_oracle(oracle_dir, f))
    allv = np.array(list(res.values()))
    print('frames %d..%d n=%d  min=%.2f  mean=%.2f  <35 dB: %d  bit-exact (>=99): %d' % (
        min(res), max(res), len(res), allv.min(), allv.mean(), int((allv < 35).sum()), int((allv >= 99).sum())))
    for name, lo, hi in SECTIONS:
        vals = [v for f, v in res.items() if lo <= f < hi]
        if not vals:
            continue
        worst = min((v, f) for f, v in res.items() if lo <= f < hi)
        print('  %-42s n=%4d min=%6.2f (f=%d) mean=%6.2f' % (name, len(vals), worst[0], worst[1],
                                                       float(np.mean(vals))))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--ffmpeg', required=True)
    ap.add_argument('--oracle', default='build/native_ref/frames_title')
    ap.add_argument('--table', action='store_true')
    ap.add_argument('--frames', nargs=2, type=int, metavar=('FROM', 'TO'))
    ap.add_argument('--out')
    args = ap.parse_args(argv)

    pics = cm.load_pictures(args.ffmpeg, TITLE_PSS, TITLE_CACHE)
    mv = None
    if args.table or (args.frames and args.frames[1] > MOVIE_RESTART):
        mv = cm.load_pictures(args.ffmpeg, MOVIE_PSS, MOVIE_CACHE)
    if args.table:
        return table(pics, mv, args.oracle)
    if args.frames:
        lo, hi = args.frames
        for f in range(lo, hi):
            out = title_frame(pics, f, mv)
            ref = cm.load_oracle(args.oracle, f)
            print(f, 'psnr=%.2f' % frame_psnr(out, ref))
            if args.out:
                os.makedirs(args.out, exist_ok=True)
                with open(os.path.join(args.out, 'frame_%05d.ppm' % f), 'wb') as fh:
                    fh.write(b'P6\n640 448\n255\n' + out.astype(np.uint8).tobytes())
    return 0


if __name__ == '__main__':
    sys.exit(main())
