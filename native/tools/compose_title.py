#!/usr/bin/env python3
"""Rebuild the KAIDO title screen (game\\MOV\\MV0\\01_TITLE.PSS + logo overlay) and compare it with the oracle.

Spec: native/docs/scenes/title.md. Reuses compose_movie.py (PSS/FFmpeg decode, kernel, CSC, PSNR, oracle loader).

Model, per vsync f (oracle numbering, same as the opening movie):
  - f < 7574 or 9329 <= f < 9552: black (title is not shown; 00_OP restarts at 9552).
  - title picture i = (f - 7574) // 2 on EVEN output rows, picture j = (f - 7575) // 2 on ODD output rows
    (the odd rows lag one vsync: measured per row parity, not the movie's k / k+1 weave).
    Pictures beyond the file are clamped. Frame 9328 is a field transition: odd rows = picture 876, even rows black.
  - the 4x4 kernel and bias of compose_movie.py (same mechanism as the movie, measured, not derived).
  - logo overlay: out = m * (1 - s*alpha) + s*alpha*L, where (alpha, L) is a per-pixel layer fitted from oracle
    frames and s(f) is a per-frame strength (0 before 7598, linear-ish ramp 7658-7810, 1 to 9328).
    alpha and L are a data fit, not the game's own resource (see title.md, open items).
  - 00_OP restart: frame f >= 9552 uses the opening movie (compose_movie.compose_frame) with f - 8592.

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
from compose_movie import KERNEL, KERNEL_BIAS, KERNEL_TAPS, W, H  # noqa: E402

TITLE_PSS = 'game/MOV/MV0/01_TITLE.PSS'
MOVIE_PSS = 'game/MOV/MV0/00_OP.PSS'
TITLE_CACHE = 'build/native_ref/title/pics_rgb24.raw'
MOVIE_CACHE = 'build/native_ref/movie/pics_rgb24.raw'
OVERLAY_CACHE = 'build/native_ref/title/overlay.npz'

T0 = 7574                 # vsync of title picture 0 (even rows) and of the fade start
BLACK_FROM = 9329         # first black frame of the title cut (last full picture 876 at 9327)
HALF_FRAME = 9328         # field transition: odd rows = picture 876, even rows black (measured)
MOVIE_RESTART = 9552      # 00_OP picture 0 slot after the restart (frame f shows movie frame f - 8592)
MOVIE_SHIFT = MOVIE_RESTART - cm.FIRST_VSYNC
OVERLAY_FIT = (8000, 8400)  # frames used to fit alpha and L (even frames)
MAX_F = 10099


def compose_pair(pa, pb):
    """Kernel of compose_movie.compose_frame with picture pa for even output rows and pb for odd rows."""
    out = np.zeros((H, W, 3))
    even_rows = (np.arange(10, H - 10) % 2 == 0)[:, None]
    for c in range(3):
        a = pa[:, :, c].astype(np.float64)
        b = pb[:, :, c].astype(np.float64)
        acc = np.zeros((H - 20, W - 20))
        for ai, dy in enumerate(KERNEL_TAPS):
            for bi, dx in enumerate(KERNEL_TAPS):
                w = KERNEL[ai, bi]
                if w == 0.0:
                    continue
                ya = slice(10 + dy, H - 10 + dy)
                xa = slice(10 + dx, W - 10 + dx)
                acc += w * np.where(even_rows, a[ya, xa], b[ya, xa])
        out[10:H - 10, 10:W - 10, c] = acc + KERNEL_BIAS
    return np.clip(np.rint(out), 0, 255)


def title_base(pics, f):
    n = pics.shape[0]
    i = min((f - T0) // 2, n - 1)
    j = min(max((f - T0 - 1) // 2, 0), n - 1)
    return compose_pair(pics[i], pics[j])


def fit_overlay(pics, oracle_dir, lo=OVERLAY_FIT[0], hi=OVERLAY_FIT[1]):
    """Per-pixel blend fit: oracle = (1 - alpha) * base + alpha * L over the even frames lo..hi."""
    ys, ms = [], []
    for f in range(lo, hi, 2):
        ys.append(cm.load_oracle(oracle_dir, f).astype(np.float64))
        ms.append(title_base(pics, f))
    Y = np.stack(ys)
    M = np.stack(ms)
    mm, ym = M.mean(0), Y.mean(0)
    cov = ((M - mm) * (Y - ym)).mean(0)
    var = ((M - mm) ** 2).mean(0) + 1e-6
    A = cov / var
    B = ym - A * mm
    alpha = np.clip(1.0 - A, 0.0, 1.0)
    L = np.where(alpha > 0.02, B / np.maximum(alpha, 1e-6), 0.0)
    alpha[:10] = alpha[-10:] = 0.0
    alpha[:, :10] = alpha[:, -10:] = 0.0
    return alpha, L


def load_overlay(pics, oracle_dir):
    if os.path.exists(OVERLAY_CACHE):
        z = np.load(OVERLAY_CACHE)
        return z['alpha'], z['L']
    alpha, L = fit_overlay(pics, oracle_dir)
    os.makedirs(os.path.dirname(OVERLAY_CACHE), exist_ok=True)
    np.savez(OVERLAY_CACHE, alpha=alpha, L=L)
    return alpha, L


def overlay_strength(pics, oracle_dir, alpha, L, f):
    """Least-squares s(f) of the logo layer on oracle frame f (0 = absent, 1 = full)."""
    base = title_base(pics, f)
    ref = cm.load_oracle(oracle_dir, f).astype(np.float64)
    d = alpha * (L - base)
    r = ref - base
    den = (d * d).sum()
    if den <= 0:
        return 0.0
    return float((r * d).sum() / den)


def title_frame(pics, f, s, alpha, L, mv_pics=None):
    """Oracle output frame f as (H, W, 3) float (rounded, clipped)."""
    if f < T0 or BLACK_FROM <= f < MOVIE_RESTART:
        return np.zeros((H, W, 3))
    if f >= MOVIE_RESTART:
        if mv_pics is None:
            raise ValueError('movie pictures needed after 9552')
        return np.clip(np.rint(cm.compose_frame(mv_pics, f - MOVIE_SHIFT, cm.FIRST_VSYNC)), 0, 255)
    base = title_base(pics, f)
    if f == HALF_FRAME:
        base[0::2] = 0.0
        s = 0.0  # logo is not blended on this transition field (measured: 39 dB without it)
    if s == 0.0:
        return base
    return np.clip(np.rint(base * (1.0 - s * alpha) + s * alpha * L), 0, 255)


SECTIONS = [
    ('black 0-7573', 0, 7574),
    ('fade-in, picture 0-12 (near black)', 7574, 7598),
    ('picture ramp 7598-7657 (no logo)', 7598, 7658),
    ('logo fade-in 7658-7810', 7658, 7810),
    ('hold, title 7810-9327', 7810, 9328),
    ('cut 9328 (odd rows only), black 9329-9551', 9328, 9552),
    ('00_OP restart 9552-10099', 9552, 10100),
]


def table(pics, mv_pics, oracle_dir, alpha, L):
    res = {}
    for f in range(0, MAX_F + 1):
        if not os.path.exists(os.path.join(oracle_dir, 'frame_%05d.ppm' % f)):
            break
        if f < 7574:
            continue
        s = overlay_strength(pics, oracle_dir, alpha, L, f) if T0 <= f < BLACK_FROM else 0.0
        s = min(max(s, 0.0), 1.0)
        out = title_frame(pics, f, s, alpha, L, mv_pics)
        ref = cm.load_oracle(oracle_dir, f)
        res[f] = cm.psnr(out[10:H - 10, 10:W - 10], ref[10:H - 10, 10:W - 10])
    allv = np.array(list(res.values()))
    print('frames %d..%d n=%d  min=%.2f  mean=%.2f  <35 dB: %d' % (
        min(res), max(res), len(res), allv.min(), allv.mean(), int((allv < 35).sum())))
    for name, lo, hi in SECTIONS:
        vals = [v for f, v in res.items() if lo <= f < hi]
        if not vals:
            continue
        worst = min((v, f) for f, v in res.items() if lo <= f < hi)
        print('  %-36s n=%4d min=%6.2f (f=%d) mean=%6.2f' % (name, len(vals), worst[0], worst[1],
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
    alpha, L = load_overlay(pics, args.oracle)
    mv = None
    if args.table or (args.frames and args.frames[1] > MOVIE_RESTART):
        mv = cm.load_pictures(args.ffmpeg, MOVIE_PSS, MOVIE_CACHE)
    if args.table:
        return table(pics, mv, args.oracle, alpha, L)
    if args.frames:
        lo, hi = args.frames
        for f in range(lo, hi):
            s = overlay_strength(pics, args.oracle, alpha, L, f) if T0 <= f < BLACK_FROM else 0.0
            out = title_frame(pics, f, min(max(s, 0.0), 1.0), alpha, L, mv)
            ref = cm.load_oracle(args.oracle, f)
            print(f, 's=%.3f' % s, 'psnr=%.2f' % cm.psnr(out[10:H - 10, 10:W - 10], ref[10:H - 10, 10:W - 10]))
            if args.out:
                os.makedirs(args.out, exist_ok=True)
                with open(os.path.join(args.out, 'frame_%05d.ppm' % f), 'wb') as fh:
                    fh.write(b'P6\n640 448\n255\n' + out.astype(np.uint8).tobytes())
    return 0


if __name__ == '__main__':
    sys.exit(main())
