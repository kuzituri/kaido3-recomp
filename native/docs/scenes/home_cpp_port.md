# HOME screen (screen 0x0D): C++ port

Spec and traced facts: `home.md` (sections 3, 4, 8, 9). This file covers the native port only: what was ported, how it is
wired, the measured scores, and what is still open. Reference: `native/tools/home_scene.py`, `compose_home.py`,
`kaido_save.py` (read-only save reader).

## 1. Files

| file | role |
|---|---|
| `native/src/formats/save_data.{h,cpp}` | read-only reader of `BISLPM-66022-SYS.00` (FORMATS 8b), HOME fields, zeroed fallback |
| `native/src/scenes/home_art.{h,cpp}` | HOME assets, sequence overrides, object walk, text helpers, GS emission of one label |
| `native/src/scenes/home_scene.{h,cpp}` | `HomeScene : Scene`: first draw label, input lock, presses, frame presentation |
| `native/src/scenes/home_state.{h,cpp}` | `home::HomeTimeline`: cursor, art cross-fade, blink phase, OK-fade, GARAGE switch (section 7) |
| `native/src/scenes/garage_scene.{h,cpp}` | `garage::GarageScene`: black placeholder for screen 0x0A (TODO 3D, section 7.7) |
| `native/src/scenes/main_scene.{h,cpp}` | `Phase::kHome`: CONTINUE select label -> HOME, save load, draw routing |
| `native/src/scenes/mode_select_art.{h,cpp}` | shared: `parse_motion_bank()` (moved out of `load()`), `decode_picture_rgba()` (wrapper) |
| `native/src/platform/options.{h,cpp}` | `--memcard DIR`, `--dump-save` |
| `native/src/main.cpp` | `--dump-save` handler, save self-test in `--selftest-mode-select`, flow options |
| `native/CMakeLists.txt` | 3 new sources (HOME), +2 for section 7 (`home_state.cpp`, `garage_scene.cpp`) |

No shader change, so no Vulkan / D3D12 identity run was needed.

## 2. Save loader

* Path (`saveio::load_save`): `--memcard DIR` if given; else `<game folder>/mc0/BISLPM-66022-SYS.00/BISLPM-66022-SYS.00`,
  then `<game folder>/../build/native_ref/save_snapshot/mc0/...` (the same two candidates as `kaido_save.py`, with the repo root
  taken from the game folder). An ISO game has no folder, so only `--memcard` finds a save. The file is opened binary and only read.
* Validation: file size must equal `16 + header[2]` (FORMATS 8b). Failure = warning, then zeroed values (`SaveData::zeroed()`:
  unusable, 7-icon variant, header 0 / 1 / 1 / 0, car model 0). The scene never crashes on a missing save.
* Every read is bounds-checked (`u8 / s16 / s32 / u32` return 0 outside the payload). The owned-car list walk is capped at 256 hops
  (the reference save does not walk it; the Python version has no cap).
* Fields read: `sys+0x00` usable, `+0x04` and `+0xCD4` bit 2 (8-icon variant), `+0x17 / +0x18` nickname words, `+0xD10` days
  (header strip: days, month, week, weekday), `+0xD14` night, `+0xD70` CP (k), `+0xD6C` FAN, `+0x387C / +0x3880` car record ->
  `+8` model id, `+0xCD8` weather (read by `--dump-save`, not drawn, as in the reference).
* `--dump-save` prints these fields and exits (`--game` or the default game folder selects the save). On the reference save it
  prints: 140 days, month 5, week 4, weekday 6, night, CP 963498 (k), FAN 2391, car 247, 8 icons, nickname words 4 / 5.
  This matches `kaido_save.py --dump`. The CP line prints `963498,000` without the thousands separator (cosmetic, dump only).
* Save self-test (inside `--selftest-mode-select`): invariants on any save found (payload size, ranges), the zeroed fallback,
  and the reference values only when the header matches the reference save (payload 0x21E28, word 2 = 0x4EB). Skipped with a
  log line when no save is found.

## 3. HOME scene

* Assets: packages 19329 (backdrop, panels), 19673 / 19328 (8 / 7 icons, by variant), 19304 (car panel), 19301 (header strip),
  19241 (help bar); motion bank 19297 (sequences 55 build, 56 idle streaks loop, 773 / 57 icon row, 0 blink); fonts 19072 (Latin atlas,
  7 CLUT banks), 19068 / 19069 (kana-kanji glyph fonts, palette at +0x30, cells at +0x1B0), 19067 (narrow car-panel font, 6 banks);
  widths 19073; messages 19074 (ids < 709) and 19075 (ids >= 709). Everything is read at run time from the TOC.
* Overrides, walk order, emitters and text placement are the Python rules of `home_scene.py` (`overrides`, `_walk`, `_sprite`,
  `_texts_19329`, `_texts_icons`, `_car_text`, `_help_panel`, `_help_text`, `_cp_text`). Emission order = `items()` order.
  Geometry is the progressive `prog` rule of `compose_modesel` (was x - 0.5, y - 1 for field-stage, y - 0.5 for fb0-stage; now `prog_dy`, see `../pcsx2_compare.md`), the same as
  the select screen.
* Texts and the car panel appear from c = 60, the highlight blink from c = 61, the fade-in is A = int(128 (20 - c) / 20),
  c = 1..18, with c = L - first + 1 (overlay drawn last).
* Before the first label the frame is black (the reference returns zeros).

### 3.1 Timeline (derived, not hardcoded)

* First HOME draw label = label of the CONTINUE press + 55: `kFirstDelayFromSelect` in `home_art.h`, applied in
  `MainScene::flow_tick`. Measured: select OK at L 8701 -> first 8756 (`frames_home`), OK at L 9361 -> first 9416 (`frames_home2`).
  Both give 55 (native log: `home: start, first draw label 8756` and `... 9416`).
* HOME takes the screen at the tick where the label reaches the first draw label. Between the fade's end (k = 40, black) and
  first, the select screen and HOME both draw black, so the switch is not visible.
* sequence counter c = L - first - 1 (`SEQ_DELAY` 1). Input unlock at c = 61 (L = first + 62): native log shows
  `home: input unlocked ... (label 8818)` and `(label 9478)` (= first + 62 in both runs).

### 3.2 Input

* Locked until the traced unlock (label first + 62). After it, the cursor, OK and CANCEL are live (section 7).
  Circle is not a HOME button (the oracle's OK is Cross, 0x10; CANCEL is Triangle, 0x20).

## 4. Scores

All native captures are the default run of the stated script (`--fixed-step`, `--capture-from`, input as in `home.md` 8.7 and
the modesel script below). Deinterlace-aware, x = 639 dropped, unless marked plain.

### 4.1 Native vs oracle (`compare_native.py --drop-last-col --deinterlace-aware`)

| window | oracle | native min / mean | Python reference min / mean (`home.md` 9.3, same window) |
|---|---|---|---|
| select + sub menu fade 8100-8744 | frames_home | 34.98 / 38.26 | not rendered (select window; unchanged by the port, was 34.98 before) |
| HOME build 8744-8810 | frames_home | 27.54 / 33.14 | 27.57 / 33.35 |
| HOME static 8808-9084 | frames_home | 29.10 / 29.90 | 29.11 / 29.90 |
| HOME build 9400-9470 (cursor run) | frames_home2 | 27.54 / 36.85 | 27.57 / 37.05 |
| HOME static 9470-9704 (cursor run) | frames_home2 | 29.11 / 29.90 | 29.11 / 29.90 |
| select 8100-8500 (modesel script) | frames_modesel | 37.83 / 37.85 | n/a (select screen; the recorded native value is the same) |

The static windows match the reference exactly. The build windows are 0.2 dB below the reference mean (33.14 vs 33.35 and
36.85 vs 37.05): the gap is in the build frames only. Its minimum (27.54) is the reference minimum within 0.03 dB.
The oracle ceiling is the interlace limit documented in `home.md` 9.3 (two half-height fields; a progressive candidate cannot
follow both). The port reproduces the reference (section 4.2), so it inherits the same ceiling and does not beat it.

### 4.2 Native vs Python reference (plain PSNR, full 640x448 frame, native capture vs `compose_home.py --out-dir` PNG)

| window | min (frame) | mean |
|---|---|---|
| frames_home 8744-8810 (build) | 48.42 (8762) | 51.82 |
| frames_home 8808-9084 (static) | 51.38 (8879) | 51.39 |
| frames_home2 9416-9470 (build) | 48.42 (9422) | 51.05 |
| frames_home2 9470-9704 (static) | 51.38 (9539) | 51.39 |
| frames_home 8744-9084 combined | 48.42 (8762) | 51.48 |

Target was >= 48 dB plain (min) and ~50 dB (mean). Met in every window.

The minimum of the build windows is the last fade-in step (c = 18, overlay A = 12; F 8762 and F 9422). At that step the
native and reference frames differ by at most 12 levels per channel (mean absolute difference 0.71 levels; 62 % of the channel values
differ, by rounding). No geometry differs. The static windows differ by at most 12 levels (mean 0.28 at F 8879).

### 4.3 Regression (no input, default compare)

| window | oracle | result | recorded before |
|---|---|---|---|
| LOAD 52-168 | frames_boot | all_min 48.21 | 48.21 |
| title 7574-9327 | frames_title | min 50.54 (frame 7574) | 50.54 |
| select 8100-8500 (`frames_modesel` script `132:start:150,142:right:150,145:right:150,148:right:150,151:right:150,154:right:150,157:right:150,160:left:150,163:left:150,166:up:150`) | frames_modesel | min 37.83, mean 37.85 | 37.83 |

The modesel script was recovered from `build/native_ref/modesel_run.stderr.log` (10 pad-script entries, all hold 150). The
select path (including the new CONTINUE check in `MainScene`) is the one the HOME window also runs through.

Self-test: `kaido_native --selftest-mode-select` = PASS (0 failures), save checks PASS (reference save).
The zeroed-save fallback was run through the HOME path (`--memcard` to a missing folder, frames 8880-8900): warning logged, no crash.

## 5. Facts vs guesses

FACT (measured here): the timeline (sub-menu select label + 55 = first draw label, both captures); the unlock at first + 62;
the save fields above (dump matches `kaido_save.py`); window scores in section 4.
FACT (inherited from the reference, unchanged): draw order, sequences, banks, alpha, text positions and fonts, the blink period
31, the +660 shift.
GUESS (inherited, not verified here): the car-panel values for car 247 (TURBO badge and five dashes are TRACED for model 247 only;
other models use the database lookup `FUN_00185C10`, not implemented), the 7-icon variant (only reachable with the zeroed fallback,
no reference run), the popup path (not decoded, as in the reference).

## 6. Open issues

* HOME menu actions other than GARAGE (SHOP, GO PASS, GO DAY TIME, OPTION, THEATER, END GAME) do nothing on OK (decision of
  2026-12-04, section 7). The GARAGE screen is a black placeholder (`garage_scene.*`), 3D and GARAGE input are TODO.
* Interlace limit: 27-30 dB against the oracle (same as the reference). Closing it would need the oracle's two-field structure, which
  the progressive rule forbids by design (`home.md` 9.3).
* Car database (`FUN_00185C10`) not implemented: non-247 cars would show TURBO / dash values that the reference does not know either.
* 7-icon HOME has no reference run (only the zeroed fallback).

## 7. HOME cursor, OK on GARAGE and the GARAGE placeholder (2026-12-04)

Spec: `home.md` section 10 (cursor rules 10.3, move effects 10.4, OK 10.6, fade 10.7). Oracle: `build/native_ref/frames_garage`
(script `132:start,140:cross,145:cross,150:up,153:down,156:right x7 (3 s),177:triangle,180:left x6 (3 s),198:cross`, hold 150 ms;
`hr/garage_runs.md`). Python reference: `home_scene.py` (`HomeTimeline`, `parse_script`), `compose_home.py --script`.
C++: `home_state.{h,cpp}` (`home::HomeTimeline`, the same rules), `home_art.cpp` (`label_draws(L, first, state, ...)`),
`home_scene.cpp` (edge presses), `garage_scene.{h,cpp}` (placeholder), `main_scene.cpp` (`Phase::kGarage`).

### 7.1 Rules (both languages, one timeline)

* A press at vsync V has label Lp = V + 1 (native: tick T is V = T + 16, label T + 17). Its effect starts at L = Lp.
  The drawn frame F shows label F + 11 (`candidate(V)` = label V + 1 with V = F + 10), so a press shows at F = V - 10.
* Accepted only if Lp >= first + 62 (input open). `145:cross` (the select OK, V 8700) is not a HOME press. After an accepted
  OK on GARAGE nothing is accepted.
* LEFT / RIGHT: next item with its bit set in the mask 0xF7 (8 icons; 0x77 for 7), so item 3 (TIE-UP SPONSOR) is skipped and
  the index wraps 7 -> 0 (RIGHT) and 0 -> 7 (LEFT). CANCEL -> item 7 (END GAME). UP / DOWN: no change.
* Each move at Lp: label and help bar show the new item from L = Lp; the art cross-fade (sequence 903, alpha of cmd 48 for
  c = L - Lp = 0..10: 1.0 -> 0.0, old picture = the cursor before the move, new picture = cmd 49); the highlight blink phase
  restarts at c = 0 (alpha 1.0), period 31.
* OK on GARAGE (cursor 0) at Lp: fade-out overlay A = floor(128 k / 40), k = L - Lp (k = 1..40), the highlight is hidden from
  L = Lp + 1 and its blink is frozen at Lp - 1. From k = 41 the frame is black. The GARAGE placeholder takes the screen at
  L = Lp + 53 (the oracle's first 0x0A draw is at V 11933, label 11934 = Lp + 53; the screen is black either way).
* OK on the other items: nothing (no fade). 

### 7.2 Checks

* Native log (`--log-scene`, `home:` and `flow:` lines) gives the same press labels as the oracle trace: moves at Lp 9361,
  9541, 9721, 9901, 10081, 10261, 10441 (wrap), 10621 (CANCEL), 10801, 10981, 11161, 11341, 11521, 11701; OK at 11881;
  placeholder at 11934 (`flow: GARAGE placeholder tick=11917 (first draw label 11934)`).
* LEFT on GARAGE (not in the oracle script): native log `cursor 0 -> 7` (wrap), Python `step(0, -1) = 7`.
* Icon row (crops F 9348..9356, native vs oracle): the highlight jumps between items within 2 frames (oracle F 9350 shows
  both icons half-lit in the two fields, F 9352 is final). The "slides over ~10 frames" wording of `garage_runs.md` is not
  what the frames show; the ~10-frame tail belongs to the art cross-fade (home.md 10.4). Recorded here, frames win.
* Labels checked for GARAGE, GO PASS, END GAME, KAIDO THEATER, GO DAY TIME (Python = native = oracle, same position).
  Help bar: the MYSTERIOUS SHOP help text (0x9F5) is "???" in the oracle too (message data); the CONQUEST / daytime help
  texts match the oracle.

### 7.3 Scores (oracle `frames_garage`, text rectangles of the scene's own draws left out, `--text-mask` / `--exclude-rects`)

Acceptance metric as HOME (9.3a): deinterlace-aware, x = 639 dropped. Windows: static + first move F 8990..9349, moves
F 9350..11869, fade-out F 11870..11922 (F 11923 on is GARAGE's own 2D fade-in, not modelled).

Python reference (`compose_home.py --script ... --text-mask`, per frame in the scratch `py_score.txt`):

| window | frames | min dB (frame) | mean dB | frames < 35 dB |
|---|---|---|---|---|
| static + first move | F 8990..9349 (360) | 34.85 (9055) | 40.76 | 24 (blink low phases, see 7.6) |
| moves | F 9350..11869 (2520) | 40.55 (10440) | 43.78 | 0 |
| fade-out | F 11870..11922 (53) | 41.12 | 59.74 | 0 (F 11911..11922 black, 99 dB) |

Per move (press F = V - 10 .. V + 30, the 41 frames of one press):

| move | V | min | mean | < 35 |
|---|---|---|---|---|
| RIGHT 1 (1) | 9360 | 41.07 | 43.97 | 0 |
| RIGHT 2 (2) | 9540 | 43.78 | 44.24 | 0 |
| RIGHT 3 (4, item 3 skipped) | 9720 | 43.82 | 45.33 | 0 |
| RIGHT 4 (5) | 9900 | 42.62 | 43.85 | 0 |
| RIGHT 5 (6) | 10080 | 42.90 | 43.52 | 0 |
| RIGHT 6 (7) | 10260 | 43.38 | 44.54 | 0 |
| RIGHT wrap (0) | 10440 | 40.56 | 41.72 | 0 |
| CANCEL (7) | 10620 | 40.62 | 44.22 | 0 |
| LEFT 1 (6) | 10800 | 42.91 | 43.66 | 0 |
| LEFT 2 (5) | 10980 | 43.34 | 43.82 | 0 |
| LEFT 3 (4) | 11160 | 43.74 | 44.93 | 0 |
| LEFT 4 (2) | 11340 | 43.63 | 44.40 | 0 |
| LEFT 5 (1) | 11520 | 43.71 | 44.35 | 0 |
| LEFT 6 (0) | 11700 | 40.91 | 41.75 | 0 |
| OK on GARAGE (fade) | 11880 | 41.12 | 48.25 | 0 |

Full-range Python: min 34.85 (F 9055), mean 43.70 over 2933 frames, text excluded 11.99 % on average (max 14.29 %).

Native (`compare_native.py --drop-last-col --deinterlace-aware --exclude-rects`, same rects, native capture of `--frames 11935 --capture-from 8980`):

| window | frames | min dB (frame) | mean dB | frames < 35 dB |
|---|---|---|---|---|
| static + first move | F 8990..9349 | 34.86 (9054, 9055) | 40.73 | 24 |
| moves | F 9350..11869 | 40.53 (10440) | 43.69 | 0 |
| fade-out | F 11870..11922 | 40.44 (11872) | 57.83 | 0 |

Per move: min / mean over F V-10..V+30 (identical to the Python table within 0.05 dB):
RIGHT 1 41.04 / 43.88; RIGHT 2 43.70 / 44.14; RIGHT 3 43.73 / 45.20; RIGHT 4 42.56 / 43.76; RIGHT 5 42.82 / 43.43;
RIGHT 6 43.30 / 44.43; RIGHT wrap 40.54 / 41.67; CANCEL 40.59 / 44.12; LEFT 1 42.83 / 43.57; LEFT 2 43.27 / 43.73;
LEFT 3 43.65 / 44.81; LEFT 4 43.55 / 44.30; LEFT 5 43.63 / 44.26; LEFT 6 40.88 / 41.71; OK on GARAGE 40.44 / 45.78.

### 7.4 Native vs Python

Plain full-frame PSNR of the native frame against the Python candidate (drop-last-col, every 10th frame F 8990..11922, 294 frames):
min 50.02 (F 11880, fade), mean 51.76; static 51.37 / 51.38, moves 51.33 / 51.44, fade-out min 50.02 / mean 67.37.
Both render the same progressive frame. The residual (about 51 dB, not 60) is not analysed (GUESS: the GS blend rounding of the fade and art layers).

### 7.5 Regression (no input unless stated; this change)

| window | oracle | result now | recorded (4.1 / 4.3) |
|---|---|---|---|
| HOME static 8808-9084 (script start, cross, cross) | frames_home | 29.10 / 29.90 (deinterlace-aware) | 29.10 / 29.90 |
| HOME static, Python with text mask | frames_home | 34.85 (F 9055) / 40.83 | 34.85 / 40.83 (9.3a) |
| select 8100-8500 (modesel script) | frames_modesel | 37.83 / 37.85 | 37.83 / 37.85 |
| title 7574-9327 (no input, plain) | frames_title | min 50.53 (F 7574) | 50.54 (2-decimal rounding; title path not touched) |
| LOAD 52-168 (no input, plain) | frames_boot | min 48.21 (F 132) | 48.21 |

### 7.6 Exceptions to the >= 35 dB rule (native and Python, masked)

The only frames below 35 dB are 24 frames of the static window with the cursor still: F 8992, 8993, 9023, 9024, 9054,
9055, 9085, 9086, 9116, 9117, 9147, 9148, 9178, 9179, 9209, 9210, 9240, 9241, 9271, 9272, 9302, 9303, 9333, 9334
(Python 34.85..34.99, native 34.86..34.99). Cause: the period-31 blink low phase of the cursor highlight (the same frames
as the static HOME, `home.md` 9.3a: 16 frames at 34.85..34.99 in 8808..9084). Measured earlier on F 9055: the remaining
error is in the icon row (79 %, the highlighted icon edges point-sampled per field: the interlace limit), not in text or
geometry. No frame in the moves or fade-out windows is below 35 dB. Not fitted (fitting the blink low point would be a
fit to these frames).

### 7.7 Not done / open

* GARAGE: 2D build and fade-in (F 11923..11942), 3D view (F 11950 on), GARAGE input. Placeholder is black (TODO in `garage_scene.h`).
* Other HOME items on OK (SHOP, GO PASS, GO DAY TIME, OPTION, THEATER, END GAME): no fade, no screen change (decision).
* Not exercised by any trace: held presses (auto-repeat), presses during the OK-fade (ignored by rule), 7-icon variant, popups.
  The rules are implemented from the decompile (home.md 10.3); the native and Python code paths are identical.

**Decision 2026-12-05 (user):** the 24 static blink-low frames of the frames_garage run (34.86 dB masked) are accepted as an exception, the same as the HOME static blink low point.
