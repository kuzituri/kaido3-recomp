# CATEGORY RACE: page layout for the port's UI engine (companion of category_race.md)

**FACT** = code / data. **SEEN** = PCSX2_ref picture (build/native_ref/pcsx2/menu/cat2, cat3, cat5). **GUESS**. **OPEN**.
`pN` = part number (as `kit.walk` uses it). Seq = sequence of motion bank TOC 19297 (len in frames). Prop 12/13 scale, 15 alpha, 23 palette bank.

## 1. Type list (GO PASS state 2): TOC 19436 (package ac); same structure as the GO PASS menu 19389
| Layer (bottom first) | Content |
|---|---|
| frame | 19387 as in state 1 (loop 0x95). No map 19388 (FACT) |
| names | 19386 held, as state 1: course name / LENGTH / HEIGHT, arrows p8 alpha 0 (SEEN) |
| list | 19436 (below) |
| on top | header 19301, CP, help bar 19241 with msg 0xED7+cursor (FACT + SEEN) |

| Part of 19436 | What (FACT, pictures looked at) |
|---|---|
| p0, p1 | event name text (old / new), group p42 at (48,109), **clip x 48..328** (so p1 at +280 is hidden at rest); msg NORMAL 0x2A4+i, ADVANCE 0x286+i, MASTER 0x27C+i |
| p2..p5 | icons 64x64 at (32+72i, 312): NORMAL, GYMKHANA, ADVANCE, MASTER (picture 5, a "DUMMY", has no part) |
| p6..p9 | cursor light: gold 80x80 square under the icon; widget group = root child 0x12; only the cursor one, blinking seq 0 |
| p10..p13 | frame: flashes in (scale, palette banks 0→7) and stays as the icon border (SEEN) |
| p14 | text box of the label: msg 0xED2+cursor (NORMAL RACE, ..) |
| p15 | title picture "CATEGORY RACE" 288x32 at (32,240), alpha 0.8 (replaces GO PASS) |
| root child 0x11 (p2..p5) | dim: alpha 1.0 if mask bit set, else 0.3 (FUN_002217C0), the same as state 1 |

| Time | Rule (FACT) |
|---|---|
| in | seq 0x103 (41): p10..13 scale 0→1 (0..10, +4 each) and bank 0→7 (from 10, +4 each, 7 frames); p15, p16 (bar) alpha 0→0.8 over 41; p17 (icons) 0→1 over 24..41. Input after its end. Before it, the menu leaves with 0x9B (state 1 table) |
| out, CANCEL | seq 0x104 (17): icons stay to 10, flash shrinks, title / bar fade; then state 1 (menu 0x99). Cursor light off at once |
| OK | no 0x104 (out-poll skips when the target is screen 2): the page stays, fade to black, screen 2 |
| back from screen 2 | state 2 entered without history: frame 0x94 + 0x95 and names 0x90, 0x91 run too |
| widget | vtable 0x3E1380: LEFT / RIGHT, steps over dim items and wraps (FUN_001E8E60); start cursor moved to the first enabled at or after it (FACT, closes the OPEN of category_race.md 9) |

## 2. Event page, screen 2 state 0
Slots: f8 = 19437 (background), f9 = 19438 (data), photo = 19473+c, logo = 19462+c, c = course.
Layers bottom first (SEEN; the order of the engine's draw calls is not the layer order): f8, photo, logo, f9, car box, header 19301, CP, help bar (msg 0xEDC).
Draw: state enter FUN_0024FF00, redraw FUN_0024EB30 → rows FUN_0024CB10, common texts FUN_0024C7B0.

### 2.1 Photo and logo: frame per event (FACT; SEEN HAKONE CA CUP 5, NA FESTA 0 — closes the GUESS of category_race.md 3.4)
`n` = event index - first index of its type on this course (**not** the cursor: closed ADVANCE events are missing from the list). Frame = base + n, the same for photo and logo: ADVANCE base 0 (n 0..3), MASTER 4, NORMAL 5 (CA, TA, TAC = 5, 6, 7).
- Photo package: p0 (**old**, on top) and p1 (new), 352x176 at (0,96). p0 has a clip rectangle (props 4..7 = x0,y0,x1,y1) (0,0,338,448); seq 0x10F fades p0 and wipes it (x1 338→0). Widget FUN_00220410(part 0, part 1, base, seq 0x10F), step FUN_00220330.
- Logo package: group at (352,184), **clip x 192..352** (screen, GUESS); p0 at x -160 = the visible one at rest (screen 192), frame of the shown (old) index; p1 at x 0 = clipped away, frame of the new cursor. 160x96 each.

### 2.2 Parts of 19438 (numbers computed / texts set by the code; FACT unless marked)
| Part | What |
|---|---|
| p0, p1 | event name text (old / new), group at (48,109); msg NORMAL 0x2A4+i, ADVANCE 0x286+i, MASTER 0x27C+i |
| p2, p3 (group p45) | arrows left / right at (32,116) / (344,116); p2 hidden on the first event, p3 on the last (no wrap); blink seq 0x2B |
| p43 | CLEAR mark at (32,112), shown only if cleared (FUN_00231BE0) |
| p44 | "R1 CATEGORY HELP" at (40,88); palette loop seq 0x12E |
| p25, p26, p27 (group p50 at (24,264), y 0/40/80) | labels C-EXP, PRIZE, third label: frame of p27 = "PARTS" (item type 0..2) or **"CAR"** (item type 3; frames 2 / 0 of p27) |
| p4, p5, p6 (group p46 at (24,282), y 0/40/80) | values: C-EXP `%dpts`; item name for PRIZE; item name for PARTS or CAR; "------" (msg 0x371) for the other one, and for both once cleared |
| p34..p38 (group p56 → g9 at (368,120), y 48i) | row bars 1ST (orange) .. 5TH |
| p28..p32 (in p56, x +208) | "pts" unit pictures: shown for CA (p40 group), hidden for TA / TAC |
| p19..p23 (group p49 at (416,121), y 48i) | CA targets (number msg 0x326) |
| p13..p17 (group p48, box x 432) | TA / TAC target times (time format) |
| p7..p11 (group p47, box x 440, y 140+48i) | CP prizes; p7 = "------" for an uncleared ADVANCE event |
| FL / LF (kinds 3, 4) | hide p7..11, 13..17, 19..23, 28..32, 34..38; show p39 ("WIN" bar), p18 (msg 0x374), p12 (CP prize, or 0x371 if not cleared) at row y +56. No "pts" (p33 parent p40 stays hidden); p24 gets no text |
| p55 | blue plate 240x32 at (368,360) |
| p51..p54 | C-Lv box texts: p51 msg 0xF1A "C-Lv.n" (376,365), p52 points msg 0x326, p53 "/" msg 0x405, p54 next threshold; at level 20 p54 = text composed of msgs 0x370 + 0x397 (SEEN "----pts") |
| p57 | shape, alpha 0.7 |

Car box top right: FUN_00222AF0(current car, 1, 0x30E) = the port's `HomeArt::car_block` (package 19304). It stays through states 0, 1 and popups (SEEN).

### 2.3 Sequences and motion
| Sequence (len) | Package / what | When |
|---|---|---|
| 0x105 (40), 0x106 (140, loop) | f8 in, moving streaks (p8..11) | 0x105 stepped only on a fresh entry (previous state -1); 0x106 runs on |
| 0x107 (40) / 0x112 (40) | photo / logo fade in over 30..40 | fresh entry only |
| 0x10A (50) | f9 in: labels, values, bars (scale, 20..38), name, plates | fresh entry only |
| 0x10C (20) | f9: only p56 (row bars) alpha 0→1 | back from state 1 |
| 0x10B (10) | f9: p56 alpha 1→0 | leaving to state 1 (the only thing out-poll waits for) |
| 0x10D / 0x10E (11) | f9: name group slides 48→-232 (next) / 48→328 (previous), p1 at ±280, jumps back at 11 | event change |
| 0x113 / 0x114 (11) | logo group x 352→192 (p1 at 0) / 352→512 (p1 at -320), back to 352 at 11 | event change |
| 0x10F (10) | photo p0: alpha 1→0, clip x1 338→0 | event change |

Input: after the stepped sequences end (FUN_0024F870). Back from help (2) or a refusal (7..9) no sequence is stepped.

### 2.4 Texts from when (conditions of 24EB30, 24E6E0, 275740; helper meanings b6d0 = steady, b750 = entering, b730 = leaving are GUESS)
| Page | Drawn when (FACT for the conditions) |
|---|---|
| state 0: name, values, C-Lv texts, car box | steady, or previous state != -1, or leaving: on a fresh entry only once steady |
| state 0: row numbers | steady; entering with previous != -1; leaving with next != 1. So they go at once on ENTRY, stay under the popups of 7..9 (SEEN) |
| state 1: p12 label | steady, or previous != 0 and next != 0, or target screen 4. Name / values / C-Lv always |
| type list: p14 label | steady, or leaving to screen 2; not during 0x103 nor on CANCEL |

## 3. State 1 (ENTRY / PADDOCK / COURSE DATA): state 0 page + fc = 19441
| What | Rule (FACT; SEEN p_03500) |
|---|---|
| stays | f8, photo, logo, event name p0, labels C-EXP / PRIZE / PARTS and values, C-Lv box, car box, CLEAR mark (if cleared) |
| leaves | rows: bars fade (f9 0x10B), numbers not set; arrows p45 and "CATEGORY HELP" p44 hidden |
| fc p11 | title picture "CATEGORY / RACE" (two lines) 224x64 at (400,144), alpha 0.8 |
| fc p0, p1 (g0) / p12 | label bar at (400,208) / its text box: msg 0xEDD+cursor |
| fc p2, p3, p4 | icons 64x64 at (408+72i,248): flag (ENTRY), pit (PADDOCK), course sheet (COURSE DATA); no dim mask |
| fc p5..p7 / p8..p10 | gold cursor light (widget root child 0xF, blink seq 0, LEFT / RIGHT) / frame: flashes in and stays as the icon border (ends at bank 7; SEEN dark border) |
| help | msg 0xEE2+cursor |
| in 0x123 (25) | p8..10 scale and bank, p11, p13 (bar) alpha in 0..20, p14 (icons) 14..21. Not replayed coming back from state 6 |
| out 0x124 (17) | as 0x104; cursor light off. Played on CANCEL (to state 0, f9 0x10C) |
| from course data (screen 4) | entered without history: f9 0x10B is stepped to its end at once (bars gone), cursor 2 |

## 4. Popups: state 6 (shift assist), states 7..9 (refusal)
| State | Package, sequences (FACT) | Text |
|---|---|---|
| 6 | 19307, open 0xA / close 0xB (FUN_0021D2C0) over the state 1 page: the same popup as PRACTICE (practice.md section 2) | msg 0x343, buttons 0x2C7 / 0x2C8 (YES / NO); cursor on YES when `sys+0x21D40` != 0, else NO |
| 7, 8, 9 | 19306 notice, open 8 / close 9, over the state 0 page (f9 p45 arrows hidden); no buttons; port `PartsArt::question(kit, cx, 19306, 17, text)` | 7: 0xEE6 / 0xEE5 / 0xEE9; 8: 0xEEB; 9: 0xEEA with the level |
- State 6: part 1 of the popup gets alpha 1.0 or 0.3 from bit 0 of FUN_0031CCD0(current car) (`scr+0x2EC`); meaning OPEN (both bright in p_03900).
- SEEN p_03700 (rival car): page dimmed by the popup, help bar text empty.

## 5. State 2 CATEGORY HELP (R1): fe = 19442, ff = 19443 (draw FUN_0024D7C0; no capture)
| Part | What (FACT from code; pictures looked at; positions from the package) |
|---|---|
| fe p1, p2, p0 | full-width background 643x288 at (0,56) alpha 0.6; shape p2; title "CATEGORY HELP" at (288,48) alpha 0.5 |
| ff p68 / p66 | required "C-Lv.n" (msg 0xF1A, record +8) box at (448,93) / CA time limit at (440,176), time format, CA only (record +0x20) |
| ff p67 / p69 | event name box (64,93) / description box (56,120): msg NORMAL 0xEEC CA, 0xEED TA, 0xEEE TAC; ADVANCE 0xEEF+i; MASTER 0xF0D+i |
| ff p12 | "CLEAR TIME" label (g3 x+256), shown for CA only |
| ff p9, p10, p11 (g2) | C-EXP, PRIZE item, PARTS / CAR item ("------" as in 2.2) |
| ff p13, p14, p15 (g3 at (64,176)) | labels C-EXP, PRIZE, PARTS; p15 frame "CAR" for item type 3 |
| ff p74 | label "eligible cars" picture at (56,256) |
| ff p18..p29 (rows 3 x 4, g5..g8 at (64,285), step 32) | the player's cars passing the entry condition: maker, model, grade (FUN_0031A010 / A040 / A030) |
| ff p16, p17 / p75 | vertical scroll arrows (hidden at the ends) / blink seq 0x2B |
| Sequences | fe 0x125 in (30), 0x126 out (20); ff 0x127 in (20), 0x128 out (20); list scroll up / down 0x129 / 0x12A (6) |

While entering or leaving, the state 0 page is still drawn under it (FACT).

## 6. Result page (career category race): 19227 is "package object 8" (identified by its part numbers; PRACTICE uses 19228)
Same base as the battle / PRACTICE page (go_pass.md 6.4, practice.md 6): course-name pack, header 19301, help bar without message, and **19225**: mode bar group 0 at (24,192) (CA ATTACK; TA ATTACK for kind 2, TAC text OPEN), three cells (DOWNHILL / FINE / DAYTIME), banner p14 at (176,268).
| Part of 19227 | What (FUN_001E3E60 FACT; positions package; SEEN p_10400) |
|---|---|
| p27 | half-disc cap 16x32 at (224,112) before the two lines |
| p16 (box 248,113) | msg 0x35F = 0x391 NORMAL / 0x362 ADVANCE / 0x38E MASTER + 0x398 RACE (orange) |
| p17 (box 248,129) | event name (msg 0x2A4 / 0x286 / 0x27C + i) |
| p0..p15 (groups at (24,296/320/344/376)) | four label / value bars |
| p18, p19, p20, p21 (x 48, y 301/325/349/381) | PRIZE (0x396), SPONSOR BONUS (0x3A0, 0x367), TOTAL PRIZE (0x3A6 + 0x396), C-EXP (0x368) |
| p22, p23, p24, p25 (x 328, same y) | `CP` values: prize of the rank, bonus, sum; C-EXP format 0x3BA: `desc+0xF7C` for 1ST, else 0 |
| p26 (488,248) | rank badge, frames 0..4 = 1ST..5TH (pictures looked at; hidden when OUT OF RANK, SEEN) |
- Banner frames of 19225 p14: 0 RANKING (GUESS: ranked, beside the badge), 1 OUT OF RANK (SEEN), 2 RETIRE. The code that sets p14 / p26 is OPEN.
- Popup (SEEN p_10700): label CONTINUE (help "next phase"), two icons at x 248 and 320, y 312: double arrow, camera. **19221** (battle_hud.md: scene type 9; its p2..p4 = double arrow, camera, save), third icon not shown.
  No RETRY (PRACTICE uses 19220 with four icons). Sequences and cues: as the battle popup (GUESS). The page is darkened under it; header on top (SEEN).

## 7. HUD of the race: differences only (battle_hud.md, go_pass.md 5.4)
Top-panel package = row `+0x139` of table 0x3D6140; FUN_001FD860 sets it from the kind `desc+0xED0` (FACT, table read from the ELF).
| Kind | Panel | Content / difference |
|---|---|---|
| 1 CA | 19195 | as the CA battle (SEEN p_04700, p_05300): TOTAL POINT, CLEAR POINT = 1ST target (`desc+0xED8`), big points, REST THE CAP, CLEAR TIME = limit, PLAYER'S TIME |
| 2 TA | 19199 | as the TA battle: car name, CLEAR TIME = 1ST time, PLAYER'S TIME |
| 5 TAC | **19200** (row 5) | SP bar, CLEAR TIME, PLAYER'S TIME (pictures looked at; part rules OPEN) |
| 3 / 4 FL / LF | 19197 (rows 3, 4) | as the FL / LF battles |
- All: no rival, no ghost, no second map marker; words of the countdown 19191 frames 23 CATEGORY, 24 RACE (port `race_hud.cpp` `Words::kCategory` exists; SEEN two words only).
- Rest (gauges, map with GOAL, progress bar, arrows, CONCLUDE / FAILURE 19212) as the battle / PRACTICE HUD.

## 8. OPEN
| Item | How to close |
|---|---|
| writer of result banner p14 and badge p26 frames; TAC mode-bar text | decompile the state code of the race result screen (vtable user of 001E3E60) |
| popup package of the result page proven only by battle_hud.md + picture | trace the loaded TOC |
| TAC / TA / FL / LF HUD against a capture | captures (only CA was captured) |
| state 6 popup part 1 alpha | FUN_0031CCD0 |
| layer order of screen 2 is read from pictures, not from code | FUN_00204FE0 |
| GYMKHANA (states 3..5), PADDOCK, award pages | not asked |
