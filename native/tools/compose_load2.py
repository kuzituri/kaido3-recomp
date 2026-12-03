#!/usr/bin/env python3
"""KAIDO3 "LOAD SYSTEM DATA" screen, frames 52-168: trace-free generator (status: DONE, see ui_engine.md).

Default (no --trace): every draw is generated from the game's own data and logic, no oracle trace:
  * kaido_ui.py / kaido_ui_scene.py read the UI packages (TOC 19654 backdrop, 19669 panel), the font (19068) and
    the message table (19075) and rebuild the draw list: object tree, sprite emitter conversion, text layout,
    smoothstep tracks of the scene script
  * the five derived classes of the GS frame structure (CLEAR0, BG, FCLEAR, GLOW40, FADE) are generated here
    (sections 9-11 of native/docs/scenes/load_system_data.md)
  * kaido_ui_scene.UiComposer renders with the GS rasteriser model of compose_load.py; textures are bound directly
    (decoded index image + 16/256 colour palette), so no VRAM slot allocation / upload schedule is reproduced.
Reference frames (build/native_ref/frames_boot) are only used to print the PSNR.

With --trace PATH (diagnosis only): the old hybrid mode (--match: exact-match rate of the derived classes against
table.json, --table: render with the trace's uploads and non-derived draws).

Usage:
  python -I native/tools/compose_load2.py --game game                 # trace-free, PSNR of frames 52-168
  python -I native/tools/compose_load2.py --game game --frames 100 125
  python -I native/tools/compose_load2.py --game game --trace build/native_ref/load/table.json --match
"""
import argparse
import collections
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402

REPO = C.REPO
FRAMES = os.path.join(REPO, 'build', 'native_ref', 'frames_boot')
V_FIRST, V_LAST = 62, 187          # vsyncs that carry this screen's draw lists

# ---------------------------------------------------------------- GS constants (from the packet dumps)
OFX = 27648                         # XYOFFSET x = 1728 px (x16)
OFY_FB0 = 29184 + 8                 # fb0 stage: y offset 1824 px + half pixel
OFY_FIELD = 30976                   # field stage strips: 1936 px
STRIP = 512                         # 32 px in 1/16 units
TEST_FLAT = 0x31001
TEST_TEX = 0x30000
CLAMP_COPY = 7679412011018          # CLAMP_1 of the fb0 copy / gradient packets
ALPHA_BLEND = 0x44                  # (Cs-Cd)*As + Cd
ALPHA_HALF = (0x40 << 32) | 0xA8    # Cs * FIX/128
ALPHA_ADD = (0x40 << 32) | 0x68     # Cs * FIX/128 + Cd


def base(**kw):
    d = dict(prim=6, tme=0, abe=0, fst=0, iip=0, alpha=0, test=TEST_FLAT, clamp=CLAMP_COPY,
             scissor=[0, 31, 0, 224], ofx=OFX, ofy=OFY_FIELD, fbp=140, fbw=10, tbp0=0, tbw=10, tpsm=0, tw=10,
             th=9, tcc=1, tfx=0, cbp=0, cpsm=0, csm=0, csa=0, cld=0, lin=1, n=1, verts=[])
    d.update(kw)
    return d


def field_fbp(v):
    return 140 if (v & 1) == 0 else 210


# fade-in: ~linear 128 -> 12 over 18 vsyncs; the exact integer steps (7,6,7,6,6,7,...) are not a floor/round of
# a linear ramp, so the 19 values are kept as a table (the game computes them in float, see the doc)
FADE_IN = [128, 121, 115, 108, 102, 96, 89, 83, 76, 70, 64, 57, 51, 44, 38, 32, 25, 19, 12]


def fade_alpha(v):
    if v <= 80:
        return FADE_IN[v - 62]
    if v <= 140:
        return 0
    if v >= 181:
        return 0                                             # screen switched off
    return min(128, int(3.2 * (v - 140)))


def gen_clear0():
    return [base(fbp=0, ofy=29184, scissor=[32 * i, 32 * i + 31, 0, 448], verts=[
        [OFX + STRIP * i, 29184, 0, 0, 0, 0, 0, 0], [OFX + STRIP * (i + 1), 29184 + 7168, 0, 0, 0, 0, 0, 0]])
        for i in range(20)]


def gen_bg(v):
    x0, x1 = OFX - 8, OFX + 10232
    y0, y1 = 29184 - 8, 29184 + 7160
    c_top, c_bot = (105, 105, 105, 128), (163, 163, 163, 128)
    strip = [(x1, y1, c_bot), (x1, y0, c_top), (x0, y1, c_bot), (x0, y0, c_top)]
    out = []
    for t in range(2):
        vs = [[x, y, 0, 0] + list(c) for x, y, c in strip[t:t + 3]]
        out.append(base(prim=4, abe=1, iip=1, alpha=ALPHA_BLEND, test=TEST_TEX, fbp=0, ofy=OFY_FB0 if (v & 1) == 0 else 29184,
                        scissor=[0, 639, 0, 447], verts=vs))
    return out


def gen_fclear(v):
    F = field_fbp(v)
    return [base(fbp=F, scissor=[32 * i, 32 * i + 31, 0, 224], verts=[
        [OFX + STRIP * i, OFY_FIELD, 0, 0, 0, 0, 0, 0], [OFX + STRIP * (i + 1), OFY_FIELD + 3584, 0, 0, 0, 0, 0, 0]])
        for i in range(20)]


def gen_glow(v):
    F = field_fbp(v)
    par = v & 1
    out = []
    for tap, alpha in ((0, ALPHA_HALF), (1, ALPHA_ADD)):
        v0 = (9 if par == 0 else 1) + 16 * tap
        for i in range(20):
            out.append(base(tme=1, abe=1, fst=1, alpha=alpha, test=TEST_TEX, fbp=F,
                            scissor=[32 * i, 32 * i + 31, 0, 224],
                            verts=[[OFX - 8 + STRIP * i, OFY_FIELD, STRIP * i, v0, 128, 128, 128, 128],
                                   [OFX - 8 + STRIP * (i + 1), OFY_FIELD + 3584, STRIP * (i + 1), v0 + 7168,
                                    128, 128, 128, 128]]))
    return out


def gen_fade(v):
    F = field_fbp(v)
    a = fade_alpha(v)
    return [base(abe=1, alpha=ALPHA_BLEND, fbp=F, scissor=[32 * i, 32 * i + 31, 0, 224], verts=[
        [OFX + STRIP * i, OFY_FIELD, 0, 0, 0, 0, 0, a], [OFX + STRIP * (i + 1), OFY_FIELD + 3584, 0, 0, 0, 0, 0, a]])
        for i in range(20)]


def derived(v):
    """class name -> list of generated draw dicts for vsync v."""
    return collections.OrderedDict([
        ('CLEAR0', gen_clear0()), ('BG', gen_bg(v)), ('FCLEAR', gen_fclear(v)), ('GLOW40', gen_glow(v)),
        ('FADE', gen_fade(v))])


# ---------------------------------------------------------------- trace classification (evaluation only)
def classify(d):
    sc = d['scissor']
    strip = d['prim'] == 6 and sc[1] - sc[0] == 31
    if strip and not d['tme'] and not d['abe']:
        return 'CLEAR0' if d['fbp'] == 0 else 'FCLEAR'
    if strip and d['tme'] and d['abe'] and d['tbp0'] == 0 and d['tpsm'] == 0 and (d['alpha'] & 0xFF) in (0xA8, 0x68):
        return 'GLOW40'
    if strip and not d['tme'] and d['abe'] and (d['alpha'] & 0xFFFF) == ALPHA_BLEND and d['fbp'] != 0:
        return 'FADE'
    if (d['prim'] == 4 and not d['tme'] and d['abe'] and d['iip'] and d['fbp'] == 0 and sc == [0, 639, 0, 447]
            and d['verts'][0][4] in (163, 105)):
        return 'BG'
    return None


def fingerprint(d):
    """Fields that influence rasterisation (leftover registers of untextured draws are ignored)."""
    f = [d['prim'], d['tme'], d['abe'], d['iip'], d['alpha'] & 0xFFFFFFFFFF if d['abe'] else 0, d['test'],
         tuple(d['scissor']), d['ofx'], d['ofy'], d['fbp']]
    for x, y, u, w, r, g, b, a in d['verts']:
        f.append((x, y, u if d['tme'] else 0, w if d['tme'] else 0, r, g, b, a))
    if d['tme']:
        f.append((d['tbp0'], d['tbw'], d['tpsm'], d['tw'], d['th'], d['tcc'], d['tfx'], d['clamp'], d['lin'], d['fst']))
        if d['tpsm'] in (19, 20):
            f.append((d['cbp'], d['csa'], d['csm']))
    return tuple(f)


def load_events(path):
    return json.load(open(path, encoding='utf-8'))['events']


def hybrid_events(events, stats=None):
    """Replace the draws of derived classes by generated ones, keep every other event as in the trace."""
    out = []
    pend = {}
    cur = None
    for ev in events:
        if ev['t'] != 'draw' or not (V_FIRST <= ev['vs'] <= V_LAST):
            out.append(ev)
            continue
        if ev['vs'] != cur:
            cur = ev['vs']
            pend = {k: collections.deque(l) for k, l in derived(cur).items()}
        cls = classify(ev)
        if cls and pend[cls]:
            g = dict(pend[cls].popleft(), t='draw', vs=cur)
            out.append(g)
            if stats is not None:
                stats[cls][0] += 1
                stats[cls][1] += fingerprint(g) == fingerprint(ev)
        else:
            out.append(ev)
            if stats is not None and cls:
                stats[cls][2] += 1
    return out


def match_report(events):
    stats = collections.defaultdict(lambda: [0, 0, 0])
    hybrid_events(events, stats)
    total = collections.defaultdict(int)
    for ev in events:
        if ev['t'] == 'draw' and V_FIRST <= ev['vs'] <= V_LAST:
            total['all'] += 1
            if classify(ev):
                total['cls'] += 1
    print('class    generated  exact  extra-in-trace')
    for k in ('CLEAR0', 'BG', 'FCLEAR', 'GLOW40', 'FADE'):
        g, e, x = stats[k]
        print('%-8s %8d %6d %6d  (%.2f%% exact)' % (k, g, e, x, 100.0 * e / max(g, 1)))
    ge = sum(s[1] for s in stats.values())
    print('draws in vsync %d-%d: %d; in derived classes: %d (%.1f%%); generated exactly: %d' % (
        V_FIRST, V_LAST, total['all'], total['cls'], 100.0 * total['cls'] / total['all'], ge))


def render_table(events, game):
    table = {'events': hybrid_events(events)}
    blob = open(os.path.join(C.LOAD_DIR, 'blob.bin'), 'rb').read()
    comp = C.Composer(table, blob, C.Disc(game))
    res = {}

    def on_end(vs, c):
        f = vs - C.FIELD_OFFSET
        if C.FRAME_FIRST <= f <= C.FRAME_LAST:
            res[f] = C.psnr(C.compose_frame(c.vram), C.load_ppm(os.path.join(FRAMES, 'frame_%05d.ppm' % f)))

    comp.run(C.FRAME_LAST + C.FIELD_OFFSET, on_end)
    print('frame  psnr_db')
    for f in sorted(res):
        print('%5d  %6.2f' % (f, res[f]))
    vals = [res[f] for f in sorted(res)]
    worst = sorted(res, key=lambda f: res[f])[:5]
    print('frames %d-%d: min %.2f mean %.2f; worst %s' % (min(res), max(res), min(vals), sum(vals) / len(vals),
                                                       ' '.join('%d(%.1f)' % (f, res[f]) for f in worst)))


def ui_events(disc):
    """Trace-free event list: derived classes + scene objects built from the game's UI packages."""
    import kaido_ui_scene as S
    scene = S.Scene(disc)
    events = []
    for v in range(V_FIRST, V_LAST + 1):
        d = derived(v)
        order = [d['CLEAR0'], d['BG'], scene.fb0_items(v), d['FCLEAR'], d['GLOW40'], scene.field_items(v), d['FADE']]
        if v >= 181:
            order = []
        for lst in order:
            for e in lst:
                e = dict(e, t='draw', vs=v)
                events.append(e)
    return events


def render_ui(game, frames=None):
    import kaido_ui_scene as S
    disc = C.Disc(game)
    comp = S.UiComposer({'events': ui_events(disc)}, b'', disc)
    res = {}

    def on_end(vs, c):
        f = vs - C.FIELD_OFFSET
        if C.FRAME_FIRST <= f <= C.FRAME_LAST and (frames is None or f in frames):
            res[f] = C.psnr(C.compose_frame(c.vram), C.load_ppm(os.path.join(FRAMES, 'frame_%05d.ppm' % f)))

    comp.run(C.FRAME_LAST + C.FIELD_OFFSET, on_end)
    print('frame  psnr_db')
    for f in sorted(res):
        print('%5d  %6.2f' % (f, res[f]))
    vals = [res[f] for f in sorted(res)]
    worst = sorted(res, key=lambda f: res[f])[:5]
    print('trace-free frames %d-%d: min %.2f mean %.2f; worst %s' % (
        min(res), max(res), min(vals), sum(vals) / len(vals), ' '.join('%d(%.1f)' % (f, res[f]) for f in worst)))
    return res


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--trace', help='table.json of the oracle (diagnosis: --match / --table hybrid mode)')
    ap.add_argument('--match', action='store_true', help='exact-match rate of the generated classes vs the trace')
    ap.add_argument('--table', action='store_true', help='render frames 52-168 (hybrid) and print PSNR per frame')
    ap.add_argument('--ui', action='store_true', help='trace-free render from the UI packages (default without --trace)')
    ap.add_argument('--frames', type=int, nargs='*', help='limit --ui to these frames')
    args = ap.parse_args(argv)
    if args.ui or not args.trace:
        render_ui(args.game, set(args.frames) if args.frames else None)
        return 0
    if not args.trace:
        print('Not derived yet: upload descriptors (dbp/rect/chunk sources), CLUT loads, picture layers, panel, dots,\n'
              'text sprites. Pass --trace build/native_ref/load/table.json for the hybrid evaluation.', file=sys.stderr)
        return 2
    events = load_events(args.trace)
    if args.match:
        match_report(events)
    if args.table:
        render_table(events, args.game)
    return 0


if __name__ == '__main__':
    sys.exit(main())
