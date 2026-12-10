#!/usr/bin/env python3
"""Compare native boot-scene frame captures with the oracle frame dumps (PSNR per frame).

Usage:
  python -I native/tools/compare_native.py --native <dir with frame_NNNNNN.ppm> \
      --oracle build/native_ref/frames_boot build/native_ref/frames_movie [--from 0 --to 7600] \
      [--offset 0] [--crop 10 | --drop-last-col] [--csv <file>]

--oracle takes one or more directories; frame N is looked up in them in order (boot frames 0-959 in
frames_boot, movie frames in frames_movie). --crop N compares only the interior, N pixels in from each
edge (10 matches compose_movie.py's table). --drop-last-col leaves out only column x=639: the oracle
(recomp GS emulation) draws that column black in every movie frame (a sprite-coverage edge artefact of
the emulated GS), while the native port draws the picture there, so full-frame movie numbers should
be taken with this option (movie 960-7356: min 36.8 dB, 0 frames below 35 dB).

Frame N of the native capture is compared with oracle frame N + offset (offset 0 by default; the
native capture of --fixed-step runs is aligned so that frame N shows oracle frame N). PSNR is over
all 640x448x3 samples. Identical frames report 99 dB (cap), as in compose_boot.py.

Timeline: the screen frame ranges of native/docs/FORMATS.md section 5. Each frame is labelled
black, screen A/B/C/D/E/F and phase static / fade-in / fade-out (or gap).
"""
import argparse
import csv
import math
import os
import sys

import numpy as np

# (first, last, static_lo, static_hi) per screen, from FORMATS.md section 4a (S, T, T+31 windows).
# Fade-in is [first, static_lo - 1], fade-out is [static_hi + 1, last].
TIMELINE = {
    'A': (52, 168, 83, 111),
    'B': (180, 272, 210, 240),
    'C': (272, 364, 302, 332),
    'D': (365, 517, 395, 485),
    'E': (518, 670, 548, 638),
    'F': (671, 823, 701, 791),
}
SCREEN_ORDER = ['A', 'B', 'C', 'D', 'E', 'F']
MOVIE_LIKE = ['MOVIE', 'TRANS', 'TITLE', 'TTRANS', 'RESTART', 'RTRANS']
# Printed names: screen A is the "LOAD SYSTEM DATA" memory-card screen.
SCREEN_NAME = {'A': 'LOAD'}
PSNR_CAP = 99.0


# Attract cycle (native/docs/scenes/opening_movie.md, title.md, native MovieScene): offset o = (f - 960) mod 8592.
# o 0-6396 00_OP (cycle 0: MOVIE, later cycles: RESTART), o 6397 the 00_OP half-field transition (TRANS / RTRANS),
# o 6614-8367 01_TITLE (TITLE), o 8368 the title's half-field transition (TTRANS), other o black.
MOVIE_FIRST = 960
CYCLE = 8592


def label(frame):
    """(screen, phase) of a frame. screen: 'black', 'A'..'F' (boot), 'MOVIE', 'TRANS', 'TITLE', 'TTRANS', 'RESTART'
    (00_OP after the title), 'RTRANS'."""
    if frame >= MOVIE_FIRST:
        cycle, o = divmod(frame - MOVIE_FIRST, CYCLE)
        if o <= 6396:
            return ('MOVIE' if cycle == 0 else 'RESTART'), ('weave' if frame % 2 else 'even')
        if o == 6397:
            return ('TRANS' if cycle == 0 else 'RTRANS'), 'transition'
        if 6614 <= o <= 8367:
            return 'TITLE', ('weave' if frame % 2 else 'even')
        if o == 8368:
            return 'TTRANS', 'transition'
        return 'black', 'black'
    for s in reversed(SCREEN_ORDER):  # later screen wins where windows touch (272: B end, C start)
        first, last, lo, hi = TIMELINE[s]
        if first <= frame <= last:
            if lo <= frame <= hi:
                return s, 'static'
            return s, 'fade-in' if frame < lo else 'fade-out'
    return 'black', 'black'


def load_ppm(path):
    """Reads a binary P6 PPM. Returns an (h, w, 3) float32 array."""
    with open(path, 'rb') as f:
        data = f.read()
    # Header: magic, width, height, maxval, separated by whitespace; then one whitespace byte.
    fields = []
    pos = 0
    while len(fields) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        start = pos
        while not data[pos:pos + 1].isspace():
            pos += 1
        fields.append(data[start:pos])
    pos += 1
    if fields[0] != b'P6' or fields[3] != b'255':
        raise ValueError('%s: not a binary 8-bit P6 PPM' % path)
    w, h = int(fields[1]), int(fields[2])
    pixels = np.frombuffer(data, dtype=np.uint8, count=w * h * 3, offset=pos)
    if pixels.size != w * h * 3:
        raise ValueError('%s: truncated pixel data' % path)
    return pixels.reshape(h, w, 3).astype(np.float32)


def psnr(a, b):
    mse = float(((a - b) ** 2).mean())
    if mse == 0.0:
        return PSNR_CAP
    return min(PSNR_CAP, round(10.0 * math.log10(255.0 * 255.0 / mse), 2))


def rect_mask(rects, h=448, w=640):
    """Boolean (h, w) mask of the full-frame pixels inside any rect [x0, y0, x1, y1] (half-open pixel coordinates)."""
    m = np.zeros((h, w), bool)
    for x0, y0, x1, y1 in rects or ():
        m[max(0, int(y0)):max(0, int(y1)), max(0, int(x0)):max(0, int(x1))] = True
    return m


def load_rects(path):
    """--exclude-rects file: JSON {frame: [[x0, y0, x1, y1], ...]} (keys = oracle frame numbers) or a single list of
    rects valid for every frame.  Returns a function frame -> list of rects."""
    import json
    with open(path, encoding='utf-8') as f:
        d = json.load(f)
    if isinstance(d, list):
        return lambda frame: d
    return lambda frame: d.get(str(frame), [])


def _db(mse):
    return PSNR_CAP if mse == 0.0 else min(PSNR_CAP, round(10.0 * math.log10(255.0 * 255.0 / mse), 2))


def _masked_mean(err, keep):
    """Mean of err (rows, w, 3) over the kept pixels (keep (rows, w) bool); an empty selection counts as 0 error."""
    n = int(keep.sum())
    return float(err[keep].sum()) / (3.0 * n) if n else 0.0


def field_aware_psnr(f, oracle, cand, cand_prev, drop_last_col=True, exclude=None):
    """Interlace-aware comparison of a PROGRESSIVE candidate with an interlaced oracle frame (opt-in, --field-aware).

    The oracle frame f is two fields woven by row parity.  Field timing rule (native/docs/scenes/mode_select.md
    section 15): the rows of parity (f & 1) show the game state of candidate frame f, the other parity the state of
    candidate frame f - 1 (one vsync older).  `cand` is candidate frame f, `cand_prev` candidate frame f - 1 (all uint8 or
    float arrays, (h, w, 3)).  Returns (combined_db, field_a_db, field_b_db, plain_db): combined = sum of squared errors of
    both fields over all pixels, field_a = parity (f & 1) vs cand, field_b = the other parity vs cand_prev,
    plain = classic full-frame PSNR of cand vs oracle.  Column x = 639 is dropped when drop_last_col.
    exclude = optional (h, w) bool mask (rect_mask) of oracle pixels left out of every sum (text regions, DESIGN.md)."""
    o = oracle.astype(np.float64)
    a = cand.astype(np.float64)
    b = cand_prev.astype(np.float64)
    if drop_last_col:
        o, a, b = o[:, :-1], a[:, :-1], b[:, :-1]
    keep = np.ones(o.shape[:2], bool) if exclude is None else ~exclude[:, :o.shape[1]]
    pa = f & 1
    ea = ((a[pa::2] - o[pa::2]) ** 2)
    eb = ((b[1 - pa::2] - o[1 - pa::2]) ** 2)
    ka, kb = keep[pa::2], keep[1 - pa::2]
    n = int(keep.sum())
    comb = (float(ea[ka].sum()) + float(eb[kb].sum())) / (3.0 * n) if n else 0.0
    return _db(comb), _db(_masked_mean(ea, ka)), _db(_masked_mean(eb, kb)), _db(_masked_mean((a - o) ** 2, keep))


def field_rows_of(cand):
    """The progressive rows a field row stands for: field row r <-> full-height row 2r (top row of the pair 2r, 2r + 1),
    float64, shape (h / 2, w, 3).  Both oracle fields hold the SAME half-height image (their draw offsets differ by one
    full-height row exactly as their rows do, mode_select.md section 17), and that image is a nearest-texel (point)
    sample of the scene at the pair's top row, so the matching progressive sample is row 2r - the same for both parities.
    (A two-row mean was tried: it scores 10 dB lower because it cannot reproduce the oracle's point sampling of
    minified textures.)"""
    return cand.astype(np.float64)[0::2]


def deinterlace_aware_psnr(f, oracle, cand, cand_prev, drop_last_col=True, exclude=None, odd=None):
    """Interlace-aware comparison of a PROGRESSIVE candidate with an interlaced oracle frame (--deinterlace-aware).

    Same timing rule as field_aware_psnr (rows of parity f & 1 show candidate f, the other rows candidate f - 1), but the
    candidate is resampled to the field's sampling instead of being compared row by row with the same-parity rows: each
    oracle field row r (either parity) is compared with candidate row 2r (field_rows_of).  Nothing depends on the parity,
    so a candidate cannot gain by drifting vertically from frame to frame; only rows 2r of the candidate are scored.  Returns (combined_db, field_a_db, field_b_db, plain_db) like
    field_aware_psnr (combined = both fields' squared error over the whole frame; plain = full-frame PSNR of cand).
    exclude = optional (h, w) bool mask of ORACLE full-frame pixels (rows of both fields) left out of every sum: the text
    regions of the text-exclusion acceptance rule (DESIGN.md, rect_mask); the candidate row 2r an excluded oracle row would
    have been compared with is simply not used for it.

    GARAGE note (2026-12-10, oracle GS trace env8960.err V2158..2161 + frames_garage3d_new F2270): GARAGE uses the same field
    geometry as the mode select screen.  Backdrop stage fb0 at XYOFFSET y 1824.0 (1824.5 on even vsyncs), field buffers fbp 140
    (even vsyncs) / 210 (odd vsyncs) at y 1936.5 / 1936.0, i.e. the two fields differ by one full-height row exactly as above.
    Measured: non-text 2D (y 64..120 bands) is 45 dB vs candidate row 2r for BOTH parities.  The only parity-dependent
    error in the whole frame is small field-stage TEXT (the CP number, x 465..625 y 16..48): odd field 25.7 dB vs even 34.7
    in the top strip, 49.4 dB for both once that rect is excluded.  The odd field's text samples a different vertical phase
    (best match candidate row 2r + 1), which a progressive candidate cannot reproduce, so text is handled by
    --exclude-rects (project text rule), not by a parity-specific shift.

    FIELD-PHASE note (2026-12-10, same trace; --native-odd): the 3D layer of GARAGE is NOT parity independent.  Both field
    copies sample the same 640 x 448 3D target A (the 3D triangles are rasterised identically on even and odd vsyncs: the
    oracle drops the half pixel of XYOFFSET for triangles), as two bilinear passes 0.5 Cs + 0.5 Cs one line lower, but with
    different start v: fbp 210 (odd vsync) v0 = 1/16, fbp 140 (even vsync) v0 = 9/16.  Field row r, as weights on A rows:
      fbp 210: (7/32, 1/2, 9/32) on 2r-1, 2r, 2r+1          -> displayed on the EVEN output rows
      fbp 140: (15/32, 1/2, 1/32) on 2r, 2r+1, 2r+2         -> displayed on the ODD output rows
    The native composite implements the first (gs_ps.hlsl flag 64); the second is 0.5 of a row lower.  With odd=(cand, prev)
    = a second native capture rendered with the second filter, the oracle ODD rows (parity 1) are compared with that capture
    (frame f if f is odd, else f - 1) and the even rows with the normal one.  Measured F2270 car box (text excluded): odd
    rows 27.7 -> 33.1 dB, while the normal capture stays 33.5 dB on the even rows.  Not a progressive-native behaviour:
    the native stays progressive with one filter; the second capture only lets the comparison reproduce the odd field."""
    o = oracle.astype(np.float64)
    if drop_last_col:
        o, cand, cand_prev = o[:, :-1], cand[:, :-1], cand_prev[:, :-1]
    keep = np.ones(o.shape[:2], bool) if exclude is None else ~exclude[:, :o.shape[1]]
    pa = f & 1
    if odd is not None:
        oc, ocp = odd[0][:, :-1] if drop_last_col else odd[0], odd[1][:, :-1] if drop_last_col else odd[1]
        # rows of parity 1 come from the odd-phase capture: frame f when f is odd (field A), f - 1 otherwise (field B)
        cand_a, cand_b = (oc, cand_prev) if pa == 1 else (cand, ocp)
    else:
        cand_a, cand_b = cand, cand_prev
    a = field_rows_of(cand_a)
    b = field_rows_of(cand_b)
    ea = (a - o[pa::2]) ** 2
    eb = (b - o[1 - pa::2]) ** 2
    ka, kb = keep[pa::2], keep[1 - pa::2]
    n = int(keep.sum())
    comb = (float(ea[ka].sum()) + float(eb[kb].sum())) / (3.0 * n) if n else 0.0
    return _db(comb), _db(_masked_mean(ea, ka)), _db(_masked_mean(eb, kb)), _db(_masked_mean((cand.astype(np.float64) - o) ** 2, keep))


def parse_region(text):
    """--region argument: 'x0,y0,x1,y1' (half-open, x1 > x0, y1 > y0). Returns [x0, y0, x1, y1]."""
    try:
        v = [int(x) for x in text.split(',')]
    except ValueError:
        raise argparse.ArgumentTypeError('expected x0,y0,x1,y1 (integers)')
    if len(v) != 4 or v[2] <= v[0] or v[3] <= v[1]:
        raise argparse.ArgumentTypeError('expected x0,y0,x1,y1 with x1 > x0 and y1 > y0')
    return v


def find_frame(directory, index):
    """Finds frame_NNNNNN.ppm (native) or frame_NNNNN.ppm (oracle) for index."""
    for pattern in ('frame_%06d.ppm', 'frame_%05d.ppm'):
        path = os.path.join(directory, pattern % index)
        if os.path.isfile(path):
            return path
    return None


def find_oracle(directories, index):
    for d in directories:
        path = find_frame(d, index)
        if path:
            return path
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--native', required=True, help='directory with the native capture (frame_NNNNNN.ppm)')
    ap.add_argument('--oracle', required=True, nargs='+',
                    help='directories with the oracle frames (frame_NNNNN.ppm), searched in order')
    ap.add_argument('--from', dest='first', type=int, default=0, help='first frame (default 0)')
    ap.add_argument('--to', dest='last', type=int, default=991, help='last frame, inclusive (default 991)')
    ap.add_argument('--crop', type=int, default=0, help='compare the interior only, N px in from each edge')
    ap.add_argument('--drop-last-col', action='store_true',
                    help='leave out column x=639 (black in the oracle movie frames, see the docstring)')
    ap.add_argument('--offset', type=int, default=0, help='native frame N is compared with oracle N+offset')
    ap.add_argument('--field-aware', action='store_true',
                    help='PROGRESSIVE native frames vs the interlaced oracle: parity (f & 1) rows vs native frame f, the other '
                         'parity vs native frame f-1; prints combined / fieldA / fieldB / plain PSNR per frame (opt-in; '
                         'implies --drop-last-col; default numbers of the other modes are unchanged)')
    ap.add_argument('--deinterlace-aware', action='store_true',
                    help='acceptance metric for the game-mode select screen: like --field-aware (same timing rule) but each '
                         'oracle field row r (either parity) is compared with candidate row 2r, independent of the '
                         'parity (implies --drop-last-col)')
    ap.add_argument('--native-odd', metavar='DIR',
                    help='with --deinterlace-aware: second native capture (frame_NNNNNN.ppm) rendered with the filter of the '
                         'oracle ODD field (GARAGE 3D layer, see deinterlace_aware_psnr docstring FIELD-PHASE); the oracle odd '
                         'rows are compared with it, the even rows with --native (opt-in, documented evidence only)')
    ap.add_argument('--exclude-rects', metavar='FILE',
                    help='text-exclusion acceptance rule (DESIGN.md): JSON {frame: [[x0,y0,x1,y1],...]} (oracle frame numbers; '
                         'half-open full-frame pixel rects) or one list for all frames; pixels inside are left out of the '
                         '--field-aware / --deinterlace-aware sums (both fields alike); prints the excluded fraction')
    ap.add_argument('--skip-missing', action='store_true',
                    help='skip frames whose oracle frame or needed native frames (n, n-1, --native-odd) are missing, '
                         'and count them in the summary, instead of aborting (e.g. a 1-in-10 oracle frame set)')
    ap.add_argument('--region', metavar='x0,y0,x1,y1', type=parse_region,
                    help='score only inside this half-open oracle rect (full-frame pixels); combined with --exclude-rects. '
                         'Needs --field-aware or --deinterlace-aware')
    ap.add_argument('--csv', help='per-frame CSV (default: <native>/psnr_vs_oracle.csv)')
    ap.add_argument('--worst', type=int, default=10, help='how many worst frames to list (default 10)')
    args = ap.parse_args(argv)

    csv_path = args.csv or os.path.join(args.native, 'psnr_vs_oracle.csv')
    if args.exclude_rects and not (args.field_aware or args.deinterlace_aware):
        print('--exclude-rects needs --field-aware or --deinterlace-aware', file=sys.stderr)
        return 1
    if args.region and not (args.field_aware or args.deinterlace_aware):
        print('--region needs --field-aware or --deinterlace-aware', file=sys.stderr)
        return 1
    if args.native_odd and not args.deinterlace_aware:
        print('--native-odd needs --deinterlace-aware', file=sys.stderr)
        return 1
    if args.field_aware or args.deinterlace_aware:
        metric = deinterlace_aware_psnr if args.deinterlace_aware else field_aware_psnr
        tag = 'deinterlace-aware' if args.deinterlace_aware else 'field-aware'
        vals = []
        rects_of = load_rects(args.exclude_rects) if args.exclude_rects else None
        fracs = []
        skipped = []
        region_out = None if args.region is None else ~rect_mask([args.region])
        for n in range(args.first, args.last + 1):
            nat, prev = find_frame(args.native, n), find_frame(args.native, n - 1)
            ora = find_oracle(args.oracle, n + args.offset)
            if nat is None or prev is None or ora is None:
                if args.skip_missing:
                    skipped.append(n)
                    continue
                print('missing frame %d (needs native %d and %d, oracle %d)' % (n, n, n - 1, n + args.offset), file=sys.stderr)
                return 1
            text_mask = rect_mask(rects_of(n + args.offset)) if rects_of else None
            mask = text_mask
            if region_out is not None:
                mask = region_out if text_mask is None else (text_mask | region_out)
            kw = {}
            if args.native_odd:
                no, nop = find_frame(args.native_odd, n), find_frame(args.native_odd, n - 1)
                if no is None or nop is None:
                    if args.skip_missing:
                        skipped.append(n)
                        continue
                    print('missing --native-odd frame %d or %d' % (n, n - 1), file=sys.stderr)
                    return 1
                kw['odd'] = (load_ppm(no), load_ppm(nop))
            r = metric(n + args.offset, load_ppm(ora), load_ppm(nat), load_ppm(prev), exclude=mask, **kw)
            vals.append(r)
            ex = ''
            if text_mask is not None:
                fracs.append(float(text_mask[:, :-1].mean()))
                ex = '  excluded %.2f %%' % (100 * fracs[-1])
            print('frame %d %s %.2f  fieldA %.2f  fieldB %.2f  plain %.2f%s' % ((n, tag) + r + (ex,)))
        if not vals:
            print('no frame could be scored (%d skipped)' % len(skipped), file=sys.stderr)
            return 1
        region_txt = '' if args.region is None else '  region %s' % ','.join(str(x) for x in args.region)
        print('%s frames %d-%d: min %.2f mean %.2f%s%s' % (
            tag, args.first, args.last, min(v[0] for v in vals), sum(v[0] for v in vals) / len(vals),
            '' if not fracs else '  (text rects excluded: mean %.2f %%, max %.2f %% of the pixels)' % (
                100 * sum(fracs) / len(fracs), 100 * max(fracs)), region_txt))
        if args.skip_missing:
            print('scored %d frames, skipped %d (missing oracle or native frames): %s' % (
                len(vals), len(skipped), ' '.join(str(n) for n in skipped) or '-'))
        return 0
    rows = []
    skipped = []
    for n in range(args.first, args.last + 1):
        nat = find_frame(args.native, n)
        ora = find_oracle(args.oracle, n + args.offset)
        if nat is None or ora is None:
            if args.skip_missing:
                skipped.append(n)
                continue
            print('missing frame %d: native=%s oracle=%s' % (n, nat, ora), file=sys.stderr)
            return 1
        a = load_ppm(nat)
        b = load_ppm(ora)
        if a.shape != b.shape:
            print('frame %d: size mismatch %s vs %s' % (n, a.shape, b.shape), file=sys.stderr)
            return 1
        if args.crop:
            c = args.crop
            a = a[c:-c, c:-c]
            b = b[c:-c, c:-c]
        elif args.drop_last_col:
            a = a[:, :-1]
            b = b[:, :-1]
        screen, phase = label(n)
        rows.append((n, screen, phase, psnr(a, b)))

    with open(csv_path, 'w', newline='') as f:
        wr = csv.writer(f)
        wr.writerow(['frame', 'screen', 'phase', 'psnr_db'])
        wr.writerows(rows)

    def stats(vals):
        return (min(vals), round(sum(vals) / len(vals), 2)) if vals else (None, None)

    if args.skip_missing:
        print('scored %d frames, skipped %d (missing oracle or native frames): %s' % (
            len(rows), len(skipped), ' '.join(str(n) for n in skipped) or '-'))
    print('frames %d-%d, native=%s, oracle=%s, offset=%d, crop=%d, drop_last_col=%d' % (
        args.first, args.last, args.native, ' '.join(args.oracle), args.offset, args.crop,
        1 if args.drop_last_col else 0))
    print('%-7s %-14s %8s %8s   %8s %8s   %8s %8s' % ('screen', 'frames', 'stat_min', 'stat_avg',
                                                     'fade_min', 'fade_avg', 'all_min', 'all_avg'))
    for s in ['black'] + SCREEN_ORDER + MOVIE_LIKE:
        sel = [r for r in rows if r[1] == s]
        if not sel:
            continue
        if s in MOVIE_LIKE:
            vals = [r[3] for r in sel]
            print('%-7s %-14s min %.2f (frame %d) mean %.2f  below 35 dB: %d  n=%d' % (
                s, '%d-%d' % (sel[0][0], sel[-1][0]), min(vals), min(sel, key=lambda r: r[3])[0],
                sum(vals) / len(vals), sum(1 for v in vals if v < 35.0), len(vals)))
            continue
        st = stats([r[3] for r in sel if r[2] == 'static'])
        fd = stats([r[3] for r in sel if r[2] in ('fade-in', 'fade-out')])
        al = stats([r[3] for r in sel])
        rng = '%d-%d' % (sel[0][0], sel[-1][0])
        fmt = lambda v: '%8s' % ('-' if v is None else ('%.2f' % v))
        print('%-7s %-14s %s %s   %s %s   %s %s' % (SCREEN_NAME.get(s, s), rng, fmt(st[0]), fmt(st[1]), fmt(fd[0]), fmt(fd[1]),
                                                   fmt(al[0]), fmt(al[1])))
    mv = [r[3] for r in rows if r[1] in ('MOVIE', 'RESTART', 'TITLE')]
    if mv:
        print('movie/title blocks (600 frames, min / mean dB):')
        for lo in range(args.first, args.last + 1, 600):
            seg = [r[3] for r in rows if r[1] in ('MOVIE', 'RESTART', 'TITLE') and lo <= r[0] < lo + 600]
            if seg:
                print('  %5d-%5d: %.2f / %.2f' % (lo, min(lo + 599, args.last), min(seg), sum(seg) / len(seg)))
    gap = [r for r in rows if r[2] == 'gap' or (r[1] == 'black' and r[0] > 0)]
    if gap:
        print('black/gap frames: %d, min %.2f' % (len(gap), min(r[3] for r in gap)))

    worst = sorted(rows, key=lambda r: r[3])[:args.worst]
    print('worst %d frames:' % len(worst))
    for n, s, phase, p in worst:
        print('  frame %4d  %-5s %-8s %6.2f dB' % (n, SCREEN_NAME.get(s, s), phase, p))
    print('per-frame CSV: %s' % csv_path)
    return 0


if __name__ == '__main__':
    sys.exit(main())
