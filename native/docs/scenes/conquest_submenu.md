# CONQUEST MODE sub menu (select screen state 1): Python reference

Status 2026-12-04. Reference implementation: `native/tools/modesel_submenu.py` (scene), `native/tools/compose_submenu.py`
(renderer / scorer, reuses `compose_modesel.py`). Static spec: `home.md` section 2. Reference capture: `build/native_ref/frames_home`
(script "132:start:150,140:cross:150,145:cross:150"; frame F shows vsync V = F + 10 (rows of parity F & 1) / F + 9).
Timeline unit = GS trace label L = V + 1. A script press at script frame f is read at V = f + 16, effective label Lx = f + 17.

## 1. Timeline (frame indices F of frames_home, labels L, vsync V)

| event | script frame / V / L | first visible in F | how determined |
|-------|----------------------|--------------------|----------------|
| cross 1 on CONQUEST MODE | f 8384, V 8400, Lx = 8401 | - | pad script |
| select highlight (gold box) hidden | L = Lx + 1 = 8402 | 8391 | FIT: 1-label scan, all other values lose >= 1.5 dB on F 8390-8391 |
| out animation of state 0 = sequence 7 of 19299 (17 steps, c = 0 at L 8402, ends c = 17 at L 8419): icon pictures fade (obj 22 alpha, c 0..10), rings shrink (objs 14-19 scale c 7..17), CLUT bank 7 -> 0 | L = Lx + 1 | 8391 .. 8408 | FIT of the start label (scan -1..+2: only +1 reaches 37.8 dB on F 8388-8408); the sequence itself is data |
| state 1 enter hook: sequence 5 of 19300 (open, 18 steps), c = 0 at L = 8420 = Lx + 1 + 17 + 1 | L 8420 | 8409 (help bar), 8413 (first bar pixels) | FIT (scan 1..6 of the gap; only gap 1 after the end of seq 7 keeps F 8412-8426 flat at the static score) |
| help bar CANCEL picture: CLUT bank 1 (grey) -> 0 (coloured) | L 8420 (= seq 5 c = 0) | 8409/8410 | measured on the oracle (the whole CANCEL pixel block changes at one label) |
| texts + gold highlight (blink = sequence 0 from its start) appear | L = 8420 + 18 + 1 = 8439 | 8428 | FIT (scan of the delay -3..+2 on F 8424-8436) |
| static sub menu | L 8439 .. 8701 | 8428 .. 8690 | |
| cross 2 (CONTINUE) | f 8684, V 8700, L 8701 | - | pad script |
| gold highlight hidden | L = 8701 + 1 | 8691 | FIT, same +1 as cross 1 |
| fade-out overlay, A(k) = floor(128 k / 40), k = L - 8701 (k = 0..39), black quad over everything | L 8701 .. 8740 | 8691 .. 8730 | mean brightness of the oracle frames: model with the field timing rule, offset 0 gives rmse 0.26 (offsets +-1: 1.5 / 2.0) |
| black | L >= 8741 | 8731 .. 8744 | oracle mean 0.00; F 8745 is the first HOME fade-in step (mean 4.1) |

All timing offsets are one-label steps relative to the pad press, not per-frame fits; they are the same pattern in both presses
(+1 label for the highlight, 1 + 17 + 1 for the open). The oracle runner should confirm them (section 6).

## 2. Objects

Package TOC 19300 (instance 0x2A), field stage (all sprites layer 3). Draw order = parts in reverse, depth first:
group part 29 (grey bars, group 8 at (80,272), three row groups 5/6/7 = parts 24/25/26 at y 0/32/64, each 3 sprites: left cap
(picture 1), right cap (picture 2) at x 208, middle (picture 0) scale-x 5.5; node alpha 0.7), then part 28 (gold highlight, group 4 at
(80,272), row groups 1/2/3 = parts 12/13/14, pictures 3/4 with an x-flipped cap), then part 27 (text group at (80,277), three text boxes
240 x 16 of kind 0x12 at y 0/32/64).

* Grey bars: sequence 5 tracks (obj 24, 25, 26 prop 12 = scale x, 0 -> 1 over c 0..10 / 4..14 / 8..18, smoothstep; obj 29 prop 15 = alpha 0 -> 1 over c 0..14).
  The bars grow from their left edge (scale about the group origin x = 80).
* Gold highlight: only the cursor row; alpha = sequence 0 blink (as the select screen, period 31), restarted at every cursor move.
* Texts: message 2595 / 2596 / 2597 (index 1886..1888 of TOC 19075), font atlas 19072 cells (32x16, CLUT bank 0), advance = u16 table 19073
  [1 + code], glyph cell top = box y + 1 (same rule as the select label, traced 234 for box y 233), field stage.
  Text box kind 0x12 = horizontally CENTRED in the box width (pen = x + (240 - sum of advances) // 2); the select label box has kind 0x11 = left aligned.
  Horizontal centring is exact (a 0.25 px shift costs 0.7 dB).
* ADVANCE NEW GAME row: shown in the reference (script parameter `advance_new_game`, = `scr+0x1F8 == 1`; not fitted, read from the frames).
  `enabled_mask` (scr+0xD4 bits) = 7 in the reference (all three rows drawn at full contrast, CONTINUE highlighted initially); a row with a clear bit is drawn at alpha 0.3 (GUESS, as the VS icon).
* 19299 during the sub menu: label bar "CONQUEST MODE" and car art unchanged; icon row plays sequence 7 (above) and stays at scale 0.
  19241 help bar: CANCEL bank 0 from state 1 enter on (SELECT stays bank 1).

## 3. Sequences used (motion bank 19297)

| seq | instance | length | role |
|-----|----------|--------|------|
| 7 | 19299 | 17 | icon bar pop-out = out animation of select state 0 (started at the press, c = 0 one label later) |
| 5 | 19300 | 18 | open (grey bars) |
| 6 | 19300 | 14 | close (cancel): obj 29 alpha 1 -> 0 over 14; obj 26 scale 1 -> 0 c 0..10; obj 25 c 2..12; obj 24 c 4..14 (not captured) |
| 0 | 19299 | 30 (+1) | blink of the gold highlight |
| 4 | 19299 | 37 | icon pop-in (replayed when the sub menu is cancelled; not captured) |

## 4. Up / Down / Cancel / select (implemented per spec, NOT in any capture)

* Up / Down: cursor prev / next over enabled items with wrap-around (wrap is a GUESS; `FUN_00216270/370` follow the enable mask), gold highlight jumps to the new row and the blink restarts at the press label (same rule as the select screen). Input is ignored until the open sequence has ended (+1; GUESS from home.md 2.3).
* Cancel: sequence 6 from the press label, texts hidden while it runs (GUESS), gold hidden; after 14 + 1 steps state 0 re-enters, sequence 4 replays and the select highlight re-arms after it (GUESS). Not verified.
* Select (second cross): fade as in section 1; the screen keeps animating underneath (blink loop, backdrop shine continue; highlight is hidden).

## 5. PSNR vs `frames_home` (deinterlace-aware, x = 639 dropped, `compose_submenu.py --range A B`)

Underlying content is the half-height UI (no full-detail movie) in every window, so `--deinterlace-aware` is the right metric. The
`--field-aware` numbers are only listed to show that it is not (about 23 dB: same-parity row comparison of a progressive frame against half-height content).

| window | frames | min dB | mean dB | field-aware min |
|--------|--------|--------|---------|-----------------|
| select static before the press (regression) | 8100-8390 | 37.85 | 37.88 | 23.34 |
| open (icon pop-out, bars, text) | 8380-8440 | 35.05 | 37.27 | 22.60 |
| static sub menu incl. blink | 8440-8690 | 34.99 | 35.04 | 23.27 |
| fade-out + black | 8690-8744 | 35.04 | 57.12 | 23.30 (8690-8745) |
| F 8745 (first HOME fade-in step, candidate stays black) | 8745 | 32.54 | | |

Text-exclusion rule (DESIGN.md section 7: PSNR >= 35 dB outside the text rectangles; rects = the scene's own glyph draws + 2 px / 2 rows margin;
`compose_submenu.py --text-mask [--write-rects FILE]`; excluded 4.84 % of the pixels with the three rows and the select label shown, 2.1 % mean over the open window):

| window | frames | min dB (masked) | mean dB (masked) | unmasked min |
|--------|--------|-----------------|------------------|--------------|
| open | 8380-8440 | 40.31 (F 8405) | 40.54 | 35.05 |
| static sub menu incl. blink | 8440-8690 | 40.36 (F 8487) | 40.41 | 34.99 |
| fade-out + black | 8690-8744 | 40.39 (F 8690) | 60.80 | 35.04 |

Every window clears 35 dB by more than 5 dB with the mask; the 0.01 dB shortfall of the unmasked static score is text (FACT: masking text lifts it to 40.4).
Native comparison: `compare_native.py --deinterlace-aware --exclude-rects` with the file written by `--write-rects` (masked native numbers not measured here).

Static sub menu is 34.99-35.06 (min at the blink phase of F 8488, 0.01 dB under the 35 target). The loss against the select
screen (37.85) is entirely the three text rows: each costs about 3.9 MSE units; background bars and highlight match to < 0.1 % of the
error. Evidence: scan of text offsets (x +-0.25 -> -0.7 dB, y +-0.25 -> -0.5 dB, per-row +-1 -> -1 .. -3.5 dB, every optimum is 0), and the
oracle's two fields differ at glyph edges (field row 145 at x 222: even field 30, odd field 172, the candidate has 99 = their mean), so the single progressive sample
cannot do better there. A vertical pre-filter of the glyph cells (either direction, 0.5 weight) was tried and loses 1 dB. This is the same limit as the select label (section 17 of mode_select.md).

## 6. Facts, guesses, open questions for the runner agent

FACT (measured against the oracle or read from data): the sub menu objects and draw order; sequence 5 / 7 contents; text positions, centring and
atlas; ADVANCE NEW GAME row present and all rows enabled in the reference save; CONTINUE highlighted first; help bar CANCEL becomes active at open start;
the 40-frame fade A = floor(128 k / 40) with k = V - V0 (V0 = vsync of the press), highlight hidden one label after each press; black after the fade until HOME starts at F 8745.

FIT (documented one-label offsets, see section 1): highlight hide L = Lx + 1, sequence 7 start Lx + 1, sequence 5 start Lx + 19, text start sequence 5 + 19.

GUESS: wrap-around, cancel path (close timing, text hiding, sequence 4 replay, highlight re-arm), disabled-row alpha 0.3, input unlock time, which part of the gold row blinks differently when selected.

Questions for traced runs (home.md section 5, windows P1 - 2 .. P1 + 45 and X2 - 2 .. X2 + 45):
1. Draw lists of the open window: confirm sequence 7 c = 0 at V 8401 (label 8402), sequence 5 c = 0 at label 8420, and what releases state 1 (out animation end + 1?).
2. CLUT banks of the grey bars (pictures 0-2, 9 banks) and gold bars: the reference uses the sprite default bank 0 and matches; confirm no per-row bank select (enabled / disabled / cursor).
3. Frame at which the text and gold highlight first draw (label 8439) and with what alpha.
4. Does the fade quad get drawn into the field buffer after the glow (as the select fade-in) and from which label (V0 or V0 + 1)? The model uses k = V - V0 in vsync (label L - (V0 + 1)).
5. Up / Down, Cancel captures (timing of close, whether texts stay, wrap-around).

## 7. Shared tool change

`kaido_ui_scene.picture_tex`: rows are tightly packed, the padding of an image block is at its END (19241 picture 3, the CANCEL help bitmap: 88x16 PSMT4 = 704 B in a 768 B block).
The earlier "padded stride = img_size / h" rule sheared this bitmap (garbage CANCEL label in every select frame). With the fix the select window 8100-8390 scores 37.85 (was 37.07).
mode_select.md section 17/18 and the C++ port (`mode_select_art`) should check that they use the same layout.

Regression of `compose_modesel.py` after the `picture_tex` change (min dB, before -> after): fade-out 7904-8000 (field-aware) 50.72 -> 50.72;
7995-8100 37.09 -> 37.88; static 8100-8500 37.07 -> 37.85; cursor move 1 8504-8549 36.60 -> 37.29. Other cursor windows were not re-run.

## 8. C++ port (2026-12-04)

Files: `native/src/scenes/mode_select_submenu.*` (`SubmenuState`: timeline and phase, pure logic, port of
`modesel_submenu.SubmenuScene.timeline / phase / overlay_alpha`), `native/src/scenes/mode_select_art.*` (TOC 19300 package,
`submenu_overrides`, sub menu walk, centred item text `emit_sub_text`, fade-out through `emit_black`), `mode_select_scene.*`
(input routing), `native/CMakeLists.txt` (new source). Labels as in the Python reference (L = pad tick + 17).

* Input: OK on CONQUEST (entry 0, icon row) opens the sub menu; while it is open (or in the cancel lock) the icon row sees
  no pad input. Up / Down / OK / Triangle (cancel) go to `SubmenuState::key`. Cross or Circle = OK, as on the icon row.
* Wrap-around, cancel path and the 40-frame fade are the Python rules; nothing new was measured for them (GUESS, sec. 4).

Scores (`native/tools/compare_native.py --drop-last-col --deinterlace-aware`, native capture vs oracle; reference = the
Python candidate of `compose_submenu.py`, numbers from section 5):

| window | oracle run | native min / mean | Python reference min | note |
|--------|-----------|-------------------|----------------------|------|
| select static 8100-8390 | frames_home | 37.83 / 37.85 | 37.85 | (stride fix: 37.05 before it) |
| open 8380-8440 | frames_home | 35.04 / 37.23 | 35.05 | |
| static sub menu 8440-8690 | frames_home | 34.98 / 35.02 | 34.99 | 0.01 dB under the 35 target, as the reference |
| fade-out 8690-8744 | frames_home | 35.01 / 56.18 | 35.04 | black from 8731 |
| static sub menu, cursor windows | frames_home2 | 34.98 .. 35.11 per window (8380-9400) | | Down / Up / wrap run; no reference run |

Native vs Python candidate (`compose_submenu.py --out-dir`, F 8440-8442, full frame, x = 639 dropped): 52.3 dB.

Regression (no input, default compare with the oracle run): LOAD 52-168 min 48.21 (unchanged); title 7574-9327 min
50.53 (recorded 50.54; the minimum is frame 7574, before the select constructor, so this code does not run there).
Mode select (`frames_modesel`, right / left / up presses at N = 142..166): 7995-8100 37.85, 8100-8500 37.83, 8504-8549
37.29 (cursor move), 9944-10000 39.92.

The packed-stride fix (section 7) is in `mode_select_art.cpp` `decode_picture`: the rows are tightly packed, the image block
is padded at its end (the old `img_size / H` rule sheared the CANCEL bitmap, 19241 pic 3).

Open: the sub menu of entry 2, the HOME target (screen 0x0D; black after the fade for now), the cancel path and the
wrap-around (GUESS, unverified by any capture), and whether Circle should be cancel rather than OK (the icon row treats
Circle as OK).
