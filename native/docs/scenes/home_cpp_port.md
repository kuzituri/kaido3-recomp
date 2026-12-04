# HOME screen (screen 0x0D): C++ port

Spec and traced facts: `home.md` (sections 3, 4, 8, 9). This file covers the native port only: what was ported, how it is
wired, the measured scores, and what is still open. Reference: `native/tools/home_scene.py`, `compose_home.py`,
`kaido_save.py` (read-only save reader).

## 1. Files

| file | role |
|---|---|
| `native/src/formats/save_data.{h,cpp}` | read-only reader of `BISLPM-66022-SYS.00` (FORMATS 8b), HOME fields, zeroed fallback |
| `native/src/scenes/home_art.{h,cpp}` | HOME assets, sequence overrides, object walk, text helpers, GS emission of one label |
| `native/src/scenes/home_scene.{h,cpp}` | `HomeScene : Scene`: first draw label, input lock, frame presentation |
| `native/src/scenes/main_scene.{h,cpp}` | `Phase::kHome`: CONTINUE select label -> HOME, save load, draw routing |
| `native/src/scenes/mode_select_art.{h,cpp}` | shared: `parse_motion_bank()` (moved out of `load()`), `decode_picture_rgba()` (wrapper) |
| `native/src/platform/options.{h,cpp}` | `--memcard DIR`, `--dump-save` |
| `native/src/main.cpp` | `--dump-save` handler, save self-test in `--selftest-mode-select`, flow options |
| `native/CMakeLists.txt` | 3 new sources |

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
  `+8` model id, `+0xCD8` rank (read by `--dump-save`, not drawn, as in the reference).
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
  Geometry is the progressive `prog` rule of `compose_modesel` (x - 0.5, y - 1 for field-stage, y - 0.5 for fb0-stage), the same as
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

* Locked until the traced unlock. After that Left / Right / Up / Down / Cross / Circle are logged as `TODO input (not
  implemented)` only. The HOME cursor is fixed at 0 (CONTINUE row), as in the reference's static HOME.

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

* HOME cursor and menu actions (Left / Right / Up / Down / OK): logged only. Art cross-fade (sequence 903) and the move blink restart
  are not implemented.
* Interlace limit: 27-30 dB against the oracle (same as the reference). Closing it would need the oracle's two-field structure, which
  the progressive rule forbids by design (`home.md` 9.3).
* Car database (`FUN_00185C10`) not implemented: non-247 cars would show TURBO / dash values that the reference does not know either.
* 7-icon HOME has no reference run (only the zeroed fallback).
