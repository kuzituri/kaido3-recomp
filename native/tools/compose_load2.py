#!/usr/bin/env python3
"""KAIDO3 "LOAD SYSTEM DATA" screen, frames 52-168: second composer (status: partial).

Goal (see native/docs/scenes/load_system_data.md): build the per-vsync draw list from
disc data (BUILD.TOC/BUILD.DAT, SLPM_660.22) plus derived game logic only.

What this script does today:
  * Renders with the GS model of compose_load.py (imported, not modified).
  * Without a seed, it cannot render: the upload descriptors (dbp, dsax, dsay, rrw, rrh, chunk sources)
    and the per-vsync draw records are still trace-dependent (see the doc, section 8). Running without
    --table prints the blocking layers and exits 2.
  * --table PATH (build/native_ref/load/table.json) enables the two measurements that support the
    derivation work:
      1. --match: per-vsync draw-record match rate of vsync v against v-1, v-2 and v-4 (the even/odd
         double buffer means v-2 repeats most of the list).
      2. --lag2: frames 52-168 rendered with every draw list of vsync v replaced by that of v-2
         (uploads kept from the trace), PSNR against build/native_ref/frames_boot.

Usage:
  python -I native/tools/compose_load2.py --game game
  python -I native/tools/compose_load2.py --game game --table build/native_ref/load/table.json --match
  python -I native/tools/compose_load2.py --game game --table build/native_ref/load/table.json --lag2
"""
import argparse
import collections
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402

REPO = C.REPO
FRAMES = os.path.join(REPO, 'build', 'native_ref', 'frames_boot')

BLOCKERS = [
    'upload descriptors: dbp/dbw/dpsm/dsax/dsay/rrw/rrh and chunk sources (table.json "tran" events)',
    'draw records per vsync: GS register state and vertices (table.json "draw" events)',
    'CLUT load events (table.json "tex0" events, cbp/csa/cld)',
]


def fingerprint(e):
    return json.dumps({k: v for k, v in e.items() if k not in ('vs', 't')}, sort_keys=True)


def load_table(path):
    return json.load(open(path, encoding='utf-8'))['events']


def match_report(events):
    draws = collections.defaultdict(list)
    for e in events:
        if e['t'] == 'draw':
            draws[e['vs']].append(fingerprint(e))
    for lag in (1, 2, 4):
        same = tot = 0
        for v in range(60, 170):
            if v in draws and v - lag in draws:
                a, b = collections.Counter(draws[v]), collections.Counter(draws[v - lag])
                tot += sum(a.values())
                same += sum((a & b).values())
        print('lag %d: %.1f%% of draw records of vsyncs 60-169 also occur in vsync v-%d' %
              (lag, 100.0 * same / max(tot, 1), lag))


def lag2_render(events, game):
    draws = collections.defaultdict(list)
    for e in events:
        if e['t'] == 'draw':
            draws[e['vs']].append(e)
    seen = set()
    stream = []
    for e in events:
        if e['t'] == 'draw' and e['vs'] >= 60:
            if e['vs'] not in seen:
                seen.add(e['vs'])
                for d in draws.get(e['vs'] - 2, []):
                    dd = dict(d)
                    dd['vs'] = e['vs']
                    stream.append(dd)
            continue
        stream.append(e)
    # The blob is only needed for chunks without a disc source; the table has none in practice.
    blob = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build',
                             'native_ref', 'load', 'blob.bin'), 'rb').read()
    comp = C.Composer({'events': stream}, blob, C.Disc(game))
    res = {}

    def on_end(vs, c):
        f = vs - C.FIELD_OFFSET
        if C.FRAME_FIRST <= f <= C.FRAME_LAST:
            ref = C.load_ppm(os.path.join(FRAMES, 'frame_%05d.ppm' % f))
            res[f] = C.psnr(C.compose_frame(c.vram), ref)

    comp.run(C.FRAME_LAST + C.FIELD_OFFSET, on_end)
    vals = [res[f] for f in sorted(res)]
    print('lag-2 draw substitution, frames %d-%d: min %.2f mean %.2f dB' %
          (min(res), max(res), min(vals), sum(vals) / len(vals)))
    print(' '.join('%d:%.1f' % (f, res[f]) for f in sorted(res)[::8]))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--table', help='trace event stream (build/native_ref/load/table.json); seed only')
    ap.add_argument('--match', action='store_true', help='draw-record match rate across vsync lags')
    ap.add_argument('--lag2', action='store_true', help='render with draws of v-2 and report PSNR')
    args = ap.parse_args(argv)

    if not args.table:
        print('compose_load2: cannot render from --game alone. Blocking layers:')
        for b in BLOCKERS:
            print('  - ' + b)
        print('Derivation targets and addresses: native/docs/scenes/load_system_data.md, section 8.')
        return 2
    events = load_table(args.table)
    t0 = time.time()
    if args.match:
        match_report(events)
    if args.lag2:
        lag2_render(events, args.game)
    print('done in %.0f s' % (time.time() - t0))
    return 0


if __name__ == '__main__':
    sys.exit(main())
