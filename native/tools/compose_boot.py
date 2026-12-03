#!/usr/bin/env python3
"""Rebuild the boot screens B-F (640x448) from the decoded TIM2 pairs and compare with frame dumps.

Recipe (from the GS trace, see native/docs/FORMATS.md section 5-6):
  * Screen = two 320x448 TIM2 pictures: TOC pair (L, R) drawn at x=0 and x=320, 1:1 (no scaling,
    no interleave): frame row r = picture row r.
  * Fade: every picture colour is scaled by k(f) = clamp((f - s) / P) for fade-in and
    clamp((e - f) / P) for fade-out, with P ~ 30 frames. s and e are fitted per screen from the
    frame dumps (least squares over the ramp frames); the GS implements this as a per-frame CLUT
    rewrite.
  * Screen A (frames 52-168) is NOT covered (PSMT4 atlas, not rebuilt here).

Usage:
  python -I native/tools/compose_boot.py --game game --frames <dir with frame_NNNNN.ppm> \
      [--out <dir>] [--frame N ...]

Without --out it prints the PSNR table. With --out it writes composed PNGs for the given frames.
"""
import argparse
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_extract as k  # noqa: E402

PAIRS = {'B': (1, 2), 'C': (3, 4), 'D': (5, 6), 'E': (7, 8), 'F': (9, 10)}
# Static frame ranges (inclusive) as seen in the frame dumps (static = no change between frames).
STATIC = {'B': (211, 240), 'C': (303, 332), 'D': (396, 485), 'E': (549, 638), 'F': (702, 791)}
# Fade windows (inclusive): fade-in ends where the static range starts, fade-out where it ends.
FADE_IN = {'B': (183, 210), 'C': (276, 303), 'D': (366, 396), 'E': (519, 549), 'F': (672, 702)}
FADE_OUT = {'B': (241, 270), 'C': (333, 362), 'D': (486, 515), 'E': (639, 669), 'F': (792, 822)}


def load_ppm(path):
    raw = open(path, 'rb').read().split(b'\n', 3)
    w, h = map(int, raw[1].split())
    return np.frombuffer(raw[3], dtype=np.uint8).reshape(h, w, 3).astype(np.float32)


def psnr(a, b):
    mse = float(((a - b) ** 2).mean())
    return 99.0 if mse == 0 else round(10 * math.log10(255 * 255 / mse), 2)


def pictures(toc, dat, ti):
    data = k.read_entry(dat, toc, ti)
    pic = next(k.tim2_pictures(data))
    w, h, rgba = k.decode_tim2_picture(data, pic)
    return np.frombuffer(rgba, dtype=np.uint8).reshape(h, w, 4)[..., :3].astype(np.float32)


def screen_canvas(toc, dat, screen, cache):
    if screen not in cache:
        a, b = PAIRS[screen]
        c = np.zeros((448, 640, 3), dtype=np.float32)
        c[:, :320] = pictures(toc, dat, a)
        c[:, 320:] = pictures(toc, dat, b)
        cache[screen] = c
    return cache[screen]


def fit_fade(toc, dat, frames_dir, screen, cache):
    """Least-squares fit k(f) = a*f + b over ramp frames (0.05 < k < 0.95), with k from the frame."""
    img = screen_canvas(toc, dat, screen, cache)
    xs, ks = [], []
    for lo, hi in (FADE_IN[screen], FADE_OUT[screen]):
        for f in range(lo, hi + 1):
            fr = load_ppm(os.path.join(frames_dir, 'frame_%05d.ppm' % f))
            kk = float((fr * img).sum() / max((img * img).sum(), 1e-6))
            if 0.05 < kk < 0.95:
                xs.append(f)
                ks.append(kk)
    fit_in = [(x, kk) for x, kk in zip(xs, ks)]
    return fit_in


def fade_factor(screen, f):
    lo, hi = FADE_IN[screen]
    if lo <= f <= hi:
        return min(1.0, max(0.0, (f - FADE_IN_START[screen]) / FADE_PERIOD))
    lo, hi = FADE_OUT[screen]
    if lo <= f <= hi:
        return min(1.0, max(0.0, (FADE_OUT_END[screen] - f) / FADE_PERIOD))
    if STATIC[screen][0] <= f <= STATIC[screen][1]:
        return 1.0
    return 0.0


# Fitted per screen (filled in by --fit; defaults from the first fit on the 1000-frame GS run).
FADE_PERIOD = 30.0
FADE_IN_START = {'B': 179.5, 'C': 271.5, 'D': 364.5, 'E': 517.5, 'F': 670.5}
FADE_OUT_END = {'B': 270.5, 'C': 362.5, 'D': 515.5, 'E': 668.5, 'F': 821.5}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default='game')
    ap.add_argument('--frames', required=True, help='directory with frame_NNNNN.ppm')
    ap.add_argument('--out', help='write composed PNGs here')
    ap.add_argument('--frame', type=int, nargs='*', default=[])
    ap.add_argument('--table', action='store_true', help='print PSNR table for all screens')
    args = ap.parse_args()

    toc = k.Toc(os.path.join(args.game, 'BUILD.TOC'))
    dat = open(os.path.join(args.game, 'BUILD.DAT'), 'rb')
    cache = {}

    frames = list(args.frame)
    if args.table or not frames:
        print('screen static_range static_psnr_min static_psnr_mean fade_range fade_psnr_min fade_psnr_mean')
        for screen in PAIRS:
            img = screen_canvas(toc, dat, screen, cache)
            sp, fp = [], []
            for f in range(STATIC[screen][0], STATIC[screen][1] + 1, 3):
                sp.append(psnr(img * fade_factor(screen, f), load_ppm(os.path.join(args.frames, 'frame_%05d.ppm' % f))))
            fade_frames = list(range(FADE_IN[screen][0], FADE_IN[screen][1] + 1)) + \
                list(range(FADE_OUT[screen][0], FADE_OUT[screen][1] + 1))
            for f in fade_frames:
                fp.append(psnr(img * fade_factor(screen, f), load_ppm(os.path.join(args.frames, 'frame_%05d.ppm' % f))))
            print(screen, '%d-%d' % STATIC[screen], min(sp), round(sum(sp) / len(sp), 2),
                  '%d-%d,%d-%d' % (FADE_IN[screen][0], FADE_IN[screen][1], FADE_OUT[screen][0], FADE_OUT[screen][1]),
                  min(fp), round(sum(fp) / len(fp), 2))
    if args.out:
        from PIL import Image
        os.makedirs(args.out, exist_ok=True)
        for f in frames:
            screen = next((s for s in PAIRS if FADE_IN[s][0] <= f <= FADE_OUT[s][1]), None)
            if screen is None:
                continue
            img = screen_canvas(toc, dat, screen, cache) * fade_factor(screen, f)
            Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(os.path.join(args.out, 'composed_%05d.png' % f))
    return 0


if __name__ == '__main__':
    sys.exit(main())
