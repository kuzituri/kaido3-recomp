#!/usr/bin/env python3
"""KAIDO3 GARAGE screen (screen 0x0A, 2D layer): text-exclusion rects from the scene's own text draws.

Text rule (native/docs/DESIGN.md "Acceptance rule for text-heavy screens"; same as compose_modesel.py / compose_home.py):
a draw whose SOURCE is text is left out of the score, grown by TEXT_MARGIN px on every side.  Text draws of GARAGE:

  item label       garage_art.cpp:81-85   message 983 + cursor (garage_state.h:30), box part 29 of TOC 19501 (garage_art.cpp:20),
                                          atlas font 2, cell 32x16, y + TEXT_DY (garage_art.cpp:25, 85); gated by ui_visible
  car stats rows   garage_art.cpp:86-98   TOC 19305 parts 2..17 (small font 3, cell 24x16, pitch 10 / 24), gated by ui_visible
  help line        garage_art.cpp:106-110 message 2827 + cursor (garage_state.h:31), pen x 24, y 394, 19068 cell 22x22
  CP number        garage_art.cpp:103 -> home_art.cpp cp_text (TOC 19301 part 11, atlas, 32x16)
  header digits    garage_art.cpp:102 walks TOC 19301 (shared with HOME): the day / month / week digit pictures, as the HOME
                   mirror classes them (home_scene.py is_text_item, 19301 spr digits and weekday part 13)

Layout is re-derived here with the record boxes of the game's own packages (read from the disc at run time, nothing from
the game is stored in this file).  Frame F is woven from the candidates of V = F + 10 and F + 9 (compose_modesel.py
V_OF_FRAME_A / B), each drawn with label L = V + 1 (garage_scene.cpp:81-83, DisplayLag 6, LabelOfTick 17).

Usage:
  python -I native/tools/compose_garage.py --range 2100 2279 --write-rects build/native_ref/garage_text_rects.txt
  --enter E      GARAGE enter label; if given, label / stats rows only from E + 36 (garage_state.h:23 kVisualC)
  --cursor N     item cursor (default 0: the scored runs press no left / right before the sub screen)
  --mc PATH      memory card / save (same as the native capture: build/native_ref/save_snapshot/mc0)
Output: JSON {"F": [[x0, y0, x1, y1], ...]} (half-open pixel rects, read by compare_native.py --exclude-rects).
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import compose_load as C  # noqa: E402
import home_scene as HS  # noqa: E402
import kaido_ui as U  # noqa: E402

REPO = C.REPO
FB_W, FB_H = 640, 448
TEXT_MARGIN = 2                       # px on every side (compose_modesel.py TEXT_MARGIN_X / _Y)
V_OF_FRAME = (10, 9)                  # frame F is woven from V = F + 10 and F + 9 (compose_modesel.py)

# GARAGE layout constants (file:line in native/src/scenes/)
TOC_MENU, TOC_HEADER, TOC_CAR = 19501, 19301, 19305     # garage_art.cpp:12-14
LABEL_PART = 29                                         # garage_art.cpp:20
LABEL_FONT, LABEL_CW, LABEL_CH = 2, 32, 16              # garage_art.cpp:21, 85 (atlas, cell box)
LABEL_MSG0 = 983                                        # garage_state.h:30
HELP_MSG0 = 2827                                        # garage_state.h:31
HELP_X, HELP_Y = 24, 394                                # garage_art.cpp:23
HELP_CW, HELP_CH = 22, 22                               # 19068 cell (home_scene.py _help_text)
TEXT_DY = 1                                             # garage_art.cpp:25
SMALL_CW, SMALL_CH = 24, 16                             # home_art.cpp:643 (small row cell box)
SMALL_PITCH, SMALL_WIDE = HS.PITCH_SMALL, 24            # home_art.cpp:641 (c < 100 ? kPitchSmall : 24)
CP_BANK, PAL_DASH = 4, 22                               # garage_art.cpp:26
VISUAL_C = 36                                           # garage_state.h:23 kVisualC


def rect_of(it):
    """Text rect of one drawn text item: the home / modesel rule (x - 0.5, y - 1 field stage / y - 0.5 fb0 stage), padded."""
    dy = -1.0 if it['stage'] == 'field' else -0.5
    x0 = int(math.floor(it['x0'] - 0.5)) - TEXT_MARGIN
    x1 = int(math.ceil(it['x1'] - 0.5)) + TEXT_MARGIN
    y0 = int(math.floor(it['y0'] + dy)) - TEXT_MARGIN
    y1 = int(math.ceil(it['y1'] + dy)) + TEXT_MARGIN
    return (max(0, x0), max(0, y0), min(FB_W, x1), min(FB_H, y1))


def glyph(out, pen, y, cw, ch):
    out.append(dict(stage='field', x0=float(pen), y0=float(y), x1=float(pen + cw), y1=float(y + ch)))


def line(scene, out, codes, advs, box, cw, ch, ydy):
    """home_art.cpp:601-613 (HomeArt::line): pen from the box alignment, one cell per code."""
    x, y, w, kind = box
    total = sum(advs)
    if kind == HS.KIND_CENTRE:
        pen = x + (w - total) // 2
    elif kind == HS.KIND_RIGHT:
        pen = x + w - total
    else:
        pen = x
    for a in advs:
        glyph(out, pen, y + ydy, cw, ch)
        pen += a


def garage_items(scene, pk, L, cursor, enter):
    """Text draws of the GARAGE screen at label L (native label L = frame + 11 via V + 1)."""
    out = []
    visible = enter is None or L >= enter + VISUAL_C
    if visible:
        # garage_art.cpp:82-85: item label
        codes = scene.msg(LABEL_MSG0 + cursor)
        line(scene, out, codes, [scene.adv(c) for c in codes], HS.HomeScene._box(pk[TOC_MENU], LABEL_PART),
             LABEL_CW, LABEL_CH, TEXT_DY)
        # garage_art.cpp:86-98: car stats rows (TOC 19305, small font)
        mid = scene.save.car_model
        rows = {2: HS.SPECIAL_CODES, 3: scene.msg(0x16 + mid), 4: scene.msg(0x142 + mid)}
        for part in (6, 7, 8, 9, 10, 11):
            rows[part] = [PAL_DASH] * 5
        rows.update({12: [104], 13: [102], 14: [103, 24], 15: [108, 24], 16: [107], 17: [107]})
        for part, codes in rows.items():
            advs = [SMALL_PITCH if c < 100 else SMALL_WIDE for c in codes]
            line(scene, out, codes, advs, HS.HomeScene._box(pk[TOC_CAR], part), SMALL_CW, SMALL_CH, 0)
    # garage_art.cpp:106-110: help line, always drawn
    pen = HELP_X
    for code in scene.msg(HELP_MSG0 + cursor):
        glyph(out, pen, HELP_Y, HELP_CW, HELP_CH)
        pen += 11 if code < 130 else 22
    # garage_art.cpp:103: CP number (home_art.cpp cp_text, the HOME scene's own helper)
    scene._cp_text(out)
    # garage_art.cpp:102: header digits (TOC 19301, shared with HOME) classed as text by home_scene.is_text_item
    for it in scene.items(L):
        if it['kind'] == 'spr' and it.get('pkid') == TOC_HEADER and scene.is_text_item(it):
            out.append(it)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--game', default=os.path.join(REPO, 'game'))
    ap.add_argument('--mc', default=os.path.join(REPO, 'build', 'native_ref', 'save_snapshot', 'mc0'))
    ap.add_argument('--range', nargs=2, type=int, default=(2100, 2279), metavar=('FIRST', 'LAST'))
    ap.add_argument('--enter', type=int, default=None)
    ap.add_argument('--cursor', type=int, default=0)
    ap.add_argument('--write-rects', metavar='FILE', default=os.path.join(REPO, 'build', 'native_ref', 'garage_text_rects.txt'))
    ap.add_argument('--show', type=int, default=2270, help='print the rect list of this frame')
    a = ap.parse_args(argv)

    disc = C.Disc(a.game)
    scene = HS.HomeScene(disc, HS.HomeScript(), mc=a.mc)
    pk = {TOC_MENU: U.Package(disc.entry(TOC_MENU)), TOC_CAR: U.Package(disc.entry(TOC_CAR)),
          TOC_HEADER: scene.pk[TOC_HEADER]}
    rects = {}
    for F in range(a.range[0], a.range[1] + 1):
        got = set()
        for V in (F + V_OF_FRAME[0], F + V_OF_FRAME[1]):
            for it in garage_items(scene, pk, V + 1, a.cursor, a.enter):
                got.add(rect_of(it))
        rects[str(F)] = sorted(list(r) for r in got if r[2] > r[0] and r[3] > r[1])
    distinct = {json.dumps(v) for v in rects.values()}
    show = rects[str(a.show)]
    print('frames %d-%d: %d distinct rect sets' % (a.range[0], a.range[1], len(distinct)))
    print('frame %d: %d rects' % (a.show, len(show)))
    for r in show:
        print('  [%d, %d, %d, %d]' % tuple(r))
    os.makedirs(os.path.dirname(a.write_rects), exist_ok=True)
    with open(a.write_rects, 'w', encoding='utf-8') as f:
        json.dump(rects, f)
    print('wrote', a.write_rects)


if __name__ == '__main__':
    main()
