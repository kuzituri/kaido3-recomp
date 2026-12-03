#!/usr/bin/env python3
"""Rebuild the boot screens B-F (640x448) from the decoded TIM2 pairs and compare with frame dumps.

Recipe (native/docs/FORMATS.md section 4a):
  * Screen = two 320x448 TIM2 pictures: TOC pair (L, R) drawn at x=0 and x=320, 1:1.
    Frame row r = picture row r.
  * Fade = GS MODULATE with a per-field colour factor M (RGBAQ/128 units). The two interlace
    fields (even rows / odd rows) get DIFFERENT M values on the same frame. Output per texel:
        out = min(255, (c * M) >> 7)
  * Levels: n in 0..30 (fade step), M = round(128 * n / 30). Static = n 30 (M 128).
  * Fade-in starting at frame S (d = f - S, Q1(d) = 2*floor(d/2)+1, Q0(d) = 2*ceil(d/2),
    both clamped to 30). The field whose row parity equals the parity of S gets Q1.
  * Fade-out starting at frame T (d = f - T, R0(d) = 30 - 2*ceil(d/2), R1(d) = 29 - 2*floor(d/2),
    clamped to 0..30). The field whose row parity differs from the parity of T gets R0.
  * Column x = 639 is unfaded (M = 128 on both fields) [fact, verified frames 370/380/520].
  * Screen A (frames 52-168) is NOT covered (PSMT4 atlas, not rebuilt here).

Usage:
  python -I native/tools/compose_boot.py --game game --frames <dir with frame_NNNNN.ppm> \
      [--out <dir>] [--frame N ...] [--table] [--all]

--table prints min/mean PSNR per screen over all frames of the screen windows.
--all prints one line per frame 0-991 (PSNR, screen, M_even, M_odd) and a summary.
"""
import argparse
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import kaido_extract as k  # noqa: E402

PAIRS = {'B': (1, 2), 'C': (3, 4), 'D': (5, 6), 'E': (7, 8), 'F': (9, 10)}
# Fade-in start S and fade-out start T per screen (frame index = presented frame index).
FADE_IN_START = {'B': 180, 'C': 272, 'D': 365, 'E': 518, 'F': 671}
FADE_OUT_START = {'B': 241, 'C': 333, 'D': 486, 'E': 639, 'F': 792}
# Last frame on which the screen is shown (fade-out ends at T + 30).
SCREEN_END = {s: FADE_OUT_START[s] + 31 for s in PAIRS}  # col 639 stays unfaded one frame longer
COL_LAST = {'B': 271, 'C': 363, 'D': 517, 'E': 670, 'F': 822}  # last frame with unfaded x=639
FRAME_LAST = 991
N_STEPS = 30


def load_ppm(path):
    raw = open(path, 'rb').read().split(b'\n', 3)
    w, h = map(int, raw[1].split())
    return np.frombuffer(raw[3], dtype=np.uint8).reshape(h, w, 3)


def psnr(a, b):
    mse = float(((a.astype(np.float64) - b.astype(np.float64)) ** 2).mean())
    return 99.0 if mse == 0 else round(10 * math.log10(255 * 255 / mse), 2)


def pictures(toc, dat, ti):
    data = k.read_entry(dat, toc, ti)
    pic = next(k.tim2_pictures(data))
    w, h, rgba = k.decode_tim2_picture(data, pic)
    return np.frombuffer(rgba, dtype=np.uint8).reshape(h, w, 4)[..., :3]


def screen_canvas(toc, dat, screen, cache):
    if screen not in cache:
        a, b = PAIRS[screen]
        c = np.zeros((448, 640, 3), dtype=np.uint8)
        c[:, :320] = pictures(toc, dat, a)
        c[:, 320:] = pictures(toc, dat, b)
        cache[screen] = c
    return cache[screen]


def screen_of(f):
    """Screen whose fade window contains frame f, or None (black / screen A / not covered)."""
    for s in reversed(list(PAIRS)):  # later screen wins where windows overlap (272: B end, C start)
        if FADE_IN_START[s] <= f <= SCREEN_END[s]:
            return s
    return None


def field_steps(screen, f):
    """Return (n_even, n_odd) fade steps for frame f, both in 0..30."""
    s_in = FADE_IN_START[screen]
    t_out = FADE_OUT_START[screen]
    if f < s_in or f > SCREEN_END[screen]:
        return 0, 0
    if f < s_in + N_STEPS and f < t_out:
        d = f - s_in
        q1 = min(N_STEPS, 2 * (d // 2) + 1)
        q0 = min(N_STEPS, 2 * -(-d // 2))
        even_is_q1 = (s_in % 2 == 0)
        return (q1, q0) if even_is_q1 else (q0, q1)
    if f >= t_out:
        d = f - t_out
        r0 = max(0, 30 - 2 * -(-d // 2))
        r1 = max(0, 29 - 2 * (d // 2))
        even_is_r0 = (t_out % 2 == 1)
        return (r0, r1) if even_is_r0 else (r1, r0)
    return N_STEPS, N_STEPS


def field_m(n):
    """GS modulate factor for a fade step: round(128 * n / 30)."""
    return (256 * n + 30) // 60  # == round(128 * n / 30) for integer n in 0..30


def compose(canvas, screen, f):
    """Compose frame f of the given screen with the field factors. Returns uint8 (448, 640, 3)."""
    ne, no = field_steps(screen, f)
    me, mo = field_m(ne), field_m(no)
    out = np.zeros_like(canvas)
    out[0::2] = (canvas[0::2].astype(np.int32) * me) >> 7
    out[1::2] = (canvas[1::2].astype(np.int32) * mo) >> 7
    # The rightmost column (x = 639) is not faded: it is drawn at full colour (M = 128),
    # up to COL_LAST[screen] (one frame longer than the fade for D and E).
    out[:, 639] = canvas[:, 639] if f <= COL_LAST[screen] else 0
    return out.astype(np.uint8), me, mo


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', default='game')
    ap.add_argument('--frames', required=True, help='directory with frame_NNNNN.ppm')
    ap.add_argument('--out', help='write composed PNGs here')
    ap.add_argument('--frame', type=int, nargs='*', default=[])
    ap.add_argument('--table', action='store_true', help='print PSNR summary per screen')
    ap.add_argument('--all', action='store_true', help='PSNR for every frame 0-991')
    args = ap.parse_args()

    toc = k.Toc(os.path.join(args.game, 'BUILD.TOC'))
    dat = open(os.path.join(args.game, 'BUILD.DAT'), 'rb')
    cache = {}

    def frame_path(f):
        return os.path.join(args.frames, 'frame_%05d.ppm' % f)

    if args.all or args.table:
        results = {}
        for f in range(0, FRAME_LAST + 1):
            ref = load_ppm(frame_path(f))
            s = screen_of(f)
            if s is None:
                # black gap / power-on: prediction is zero; screen A (52-168) is not modelled.
                pred = np.zeros_like(ref)
                tag = 'A?' if 52 <= f <= 168 else 'black'
                me = mo = 0
            else:
                pred, me, mo = compose(screen_canvas(toc, dat, s, cache), s, f)
                tag = s
            results.setdefault(tag, []).append((f, psnr(pred, ref), me, mo))
        print('screen frames min_psnr mean_psnr  worst_frames(psnr)')
        for tag in ['black', 'A?'] + list(PAIRS):
            if tag not in results:
                continue
            rows = results[tag]
            vals = [r[1] for r in rows]
            worst = sorted(rows, key=lambda r: r[1])[:5]
            print('%-6s %4d-%-4d %6.2f %6.2f  %s' % (
                tag, rows[0][0], rows[-1][0], min(vals), sum(vals) / len(vals),
                ' '.join('%d(%.1f)' % (r[0], r[1]) for r in worst)))
        allv = [r[1] for rows in results.values() for r in rows]
        print('overall min %.2f over %d frames' % (min(allv), len(allv)))
        if args.all:
            for tag in results:
                for f, p, me, mo in results[tag]:
                    print('frame %4d %-5s psnr %6.2f  M_even %3d  M_odd %3d' % (f, tag, p, me, mo))

    if args.out:
        from PIL import Image
        os.makedirs(args.out, exist_ok=True)
        for f in args.frame:
            s = screen_of(f)
            if s is None:
                continue
            pred, _, _ = compose(screen_canvas(toc, dat, s, cache), s, f)
            Image.fromarray(pred).save(os.path.join(args.out, 'composed_%05d.png' % f))
    return 0


if __name__ == '__main__':
    sys.exit(main())
