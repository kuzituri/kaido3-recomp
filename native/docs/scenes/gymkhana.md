# GYMKHANA (CATEGORY RACE, type 1) and the sponsor bonus

**FACT** = code / data. **SEEN** = PCSX2_ref picture (`build/native_ref/pcsx2/menu/cat4`). **GUESS**. Open points: section 8.
`sys` = save payload, `desc` = race descriptor, `scr` = screen 2 object, `c` = GO PASS course 0..10 (`scr+0x2C1`), `L` = level 0..9 (`scr+0x2C4`),
`m` = `scr+0x2C8` (0 TA ATTACK, 1 CA ATTACK). Companion of category_race.md and category_race_layout.md.

## 0. Corrections to category_race.md
| There | Correct (FACT) |
|---|---|
| 3.2 states 3, 4, 5 = level, TA/CA choice, help | 3 = level **and** TA/CA; 4 = ENTRY / COURSE DATA icons; 5 = help |
| 8: blocks FUN_001B1000 / 001B1200 "TA / CA, GUESS" | 001B1200 = TA (kind **7**), 001B1000 = CA (kind **8**) |
| 8: bits `sys+0xD05C` / `+0xD088` | per course `c`, bit `L`: `+0xD05C+4c` = CA cleared, `+0xD088+4c` = TA cleared |

## 1. Screen 2, states 3..5
### 1.1 Entry and state flow (FACT)
| From | State, cursors |
|---|---|
| type list (GYMKHANA) | state 3, `L`=0, `m`=0 |
| the race (FUN_00253D20: kind of `desc+4` = 0x14) | state 3, `c` = value saved at OK (FUN_0031CE60 / CE50), `L` = `desc+0xF40`, `m` = (kind == 8); a queued event popup first (FUN_00252190 returns to state 3 for table `desc+0xF81` = 3) |
| course data (screen 4) | state 4, icon `scr+0x2D1` = 1, history holds state 3 |

| State | OK | R1 | CANCEL |
|---|---|---|---|
| 3 | → 4. **No check at all** (no C-Lv, car condition or garage test) | → 5 | GO PASS (screen 0x0B) |
| 4 icon 0 ENTRY / icon 1 COURSE DATA | → 6 shift assist / → screen 4 | — | → 3 |
| 5 help | nothing (no case 5 in FUN_0024B9A0) | → back | → 3 |
| 6 shift assist | `scr+0x2C2` = 1 → FUN_002526B0 (else 253410), → screen 0x34 | — | → 4 |

Shift assist: popup, message 0x343, buttons and default exactly as category_race.md 3.2 (`sys+0x21D40`). Cues: as the other states (by the widgets).

### 1.2 Levels and cursors
- 10 levels, all open from the start (`scr+0x2D8`=0, `+0x2DC`=10). Nothing in the save locks a level (FACT).
- Level: LEFT / RIGHT. Left arrow hidden on level 1, right arrow on level 10 (FACT 24E130 parts 0x12 / 0x13; SEEN), so no wrap (GUESS from that).
- TA / CA: two stacked buttons, UP / DOWN (SEEN layout; keys and wrap GUESS). State 4: two icons, LEFT / RIGHT (GUESS, as state 1).
- CLEAR marks of the level: part 0x31 = TA bit (`D088`), part 0x32 = CA bit (`D05C`).

### 1.3 Packages, sequences, parts
| Instance | TOC | Use |
|---|---|---|
| f8 | 19437 | background (as state 0) |
| fa | 19439 | level page: title, rows, TA / CA widget, arrows |
| fb | 19440 | photo: FUN_00220410(base 0, count 2, parts 0 and 1, seq 0x122), frame `1-m` |
| fd | 19613 | state 4: the two icons |
| fe / ff | 19442 / 19443 | help (as CATEGORY HELP) |

| When | Sequences (motion bank 19297), FACT from FUN_0024FF00 |
|---|---|
| enter 3 | 0x105, 0x106 (loop), 0x121, 0x122; fa: 0x11B (from state 4: 0x11D), 0x11C, 0x120 (loop), blink 0x2B on part 0x36 |
| level change | 0x11E / 0x11F (FUN_002202A0) |
| leave 3 → 4 / 4 → 3 / 5 → 3 | 0x11C (fa) / 0x286 (fd) / 0x126 and 0x128 (FUN_0024F390) |
| enter 4 | 0x285 (fd) ; FUN_00222850(inst, slot, seq, loop): slot 0 = in, slot 1 = out |
| enter 5 | 0x125, 0x127 ; list scroll 0x129 / 0x12A |

In-poll (FUN_0024F870) waits: state 3 → fa (entering or from 4), plus f8 and fb on a fresh entry; state 4 → fd, then shows part 0x34 and part 8+`m` of fa.

| fa part (FUN_0024E130 = state 3 draw) | Content |
|---|---|
| 0, 1 | button texts: format msg 0x35F of {FUN_00319D00(2) resp. (1), msg 0x361} → "TA ATTACK", "CA ATTACK" |
| 0x14, 0x15 | level number picture, frame `L`+0x10 (title "GYMKHANA LEVEL n", SEEN) |
| 0x16..0x1A | CP prizes 1ST..5TH (number format 4, units of 1,000) |
| 0x1B..0x1F | TA: target times (time format) |
| 0x20..0x24, group 0x2F | CA: target points (msg 0x326) with the "pts" group (hidden for TA) |
| 0x12, 0x13, 0x36 | arrows left, right, their group |
| 0x34, 8 / 9 | TA/CA widget and its cursor |
| 0x37 | shown in state 3 |

Common: car box FUN_00222AF0(..,1,0x30E), header, help bar msg 0xEDC (state 3). State 4 (FUN_0024DDD0): page kept, title "CATEGORY RACE",
label = fd part 9, msg 0xEE0+icon ("ENTRY" SEEN, then COURSE DATA), help msg 0xEE7+icon (SEEN "レースに参加します。"). No C-Lv box (SEEN).

### 1.4 Help (state 5, FUN_0024D420, FACT)
ff part 0x43 = msg 0x272+`L`; 0x45 = msg 0xF17 (TA) / 0xF18 (CA); parts 9, 10, 11 = "------" (msg 0x371); part 0x42 = CA time limit (CA only);
part 0x0C shown for CA only. Car list: the player's cars with **no** condition filter (a rival's car in use stands first). 4 rows, scroll arrows 0x10 / 0x11, 0x4B.

## 2. Data tables (FACT; sizes checked). Course group `g` of `c`: 0,1→0; 2..4→1; 5..7→2; 8,9→3; 10→4 (FUN_00253C90)
| Table | Where | Record (index `L*5+g`) |
|---|---|---|
| TA | TOC 3103, 50 × 0x2C (FUN_0031F880) | +0x00 five target times (frames at 60 Hz), +0x14 five CP prizes (×1000), +0x28 C-EXP |
| CA | TOC 3104, 50 × 0x30 (FUN_0031F850) | +0x00 time limit (frames), +0x04 five target points, +0x18 five CP prizes, +0x2C C-EXP |
| Gates | TOC 19239 | u32 level count (10), u32 offset per level; level: {u32 gates, u32 cone mask, gates × {s16 A, s16 B}} |
| Gate fallback | ELF 0x3B1FC0 / 0x3B1FB8 | used only if `L` == level count |

A, B = indices into the 25 grid points of part 5 of the course package (cone i sits at point `i+6+2*(i/3)`, port `RaceCones::place`).
The cone mask is 0x1FF at every level: **the nine cones never move; a level differs only in its gate list**, TA and CA share it.
Times are packed by FUN_00314080 (min, sec, ms = rest*1000/60). C-EXP is 0 in all 100 TA / CA records: no C-EXP row, no C-Lv up from this mode.

## 3. Race request (FUN_002526B0, FACT)
| desc | Value |
|---|---|
| +4 / +5 | course **8** (port `kCourseGymkhana`), direction 1 |
| +6 | weather = FUN_0022A200(FUN_0022A0C0(`c`), `sys+0xCD8`): the weather of the GO PASS course today (snow on courses 5, 6) |
| +7 | `sys+0xD14` (day) ; +0xC = 0, +0x10 = -1 |
| +8 / +0xA | START 0 / GOAL 1 (the same place as the TEST RUN gymkhana) |
| +0xED0 | kind 7 TA / 8 CA; +0xED1 class = 1 (career: 6 from 001B0D70, replaced by `DAT_003B1E94` in 001B0C40); +0xEE4 = 1 |
| +0xED4 | TA: 1ST time; CA: time limit (packed) |
| +0xED8 | CA: 1ST target points |
| +0xF40 | `L` |
| event block +0xF44 | +0x00 five targets, +0x18 five prizes, +0x30 sponsor bonus, +0x34 `L`, +0x38 C-EXP, +0x3C `c`, +0x3D table **3**, +0x3E kind, +0x40 time (TA 1ST / CA limit) |

Player car with the weather compound for car types `+0xC4` = 2 / 3, as the other races. One car, no ghost, no laps.

## 4. During the race
### 4.1 Rules (FUN_001B3E40 / 001B1900, per tick; FACT)
| Item | Rule |
|---|---|
| Gate crossing (001B7400 → 001B8620) | Only the **next** gate counts. P = car (x, z) now, Q = car (x, z) **two ticks before** (history shift register). With F(u,v)=u.z*v.x-u.x*v.z: F(B-A, P-A) >= 0 and F(B-A, Q-A) <= 0 (one direction only), and A, B on opposite sides of the line Q→P (F(P-Q,A-Q) and F(P-Q,B-Q) differ in sign or one is 0). P == Q: no |
| Finish | gate index == gate count → won (`desc+0xEC9`=1) at that tick. No goal gate, no course-out, no lap |
| Missed / wrong-side gate | nothing happens; the gate stays the next one |
| Time limit | CA only: clock over `+0x40` → lost. TA: none |
| CA points (FUN_001B65F0) | every tick while the gear `car+0x8DC` != -1 (not reverse): the drift formula of practice.md 8, added straight to the total (`desc+0xDCC`). **No caps** (course 8 has none), no loss at a cone or standstill, no combo |
| Cone / wall contact | **no penalty, no failure**: career class only counts contacts (flags 0x20000/0x40000, FUN_001B6EB0, statistics). The 500..4000 ms time penalty of that function needs flag 0x10000, set for other classes only. Sound and physics = normal contact (port done; cones are fixed cylinders) |
| RETIRE | pause menu (`desc+0xEC8` = 3) |

Gate state: the history words are not set by FUN_001B85C0; start them at the start position (GUESS; avoids a false first crossing).

### 4.2 Arrow, cones, HUD
- Cones (FUN_0018C600): mask bits 0..8 draw cones and numbers; bit 30 the arrow; bit 31 the numbers (30, 31 set unless replay, `DAT_003B1E90`). FUN_001B5300
  sets the mask to 0x1FF for **course 8** (`desc+4`, not the kind): TA, CA and TEST RUN all show nine cones.
- **Arrow** (4th item of part 5; the port loads only points, numbers, cone model): at the midpoint of the next gate A-B. Yaw from the indices:
  B-A==1 → +90°; A-B==1 → -90°; else A<B → 0°, A>B → 180°. Not drawn if A==B or (A,B)==(20,21). Axis and sense of the yaw: GUESS (FUN_00141870), check by picture.
- Top panel (FUN_001FD860, table 0x3D6140 row `+0x139`): TA row 7 = **TOC 19202**, CA row 8 = **TOC 19201**.
  SEEN TA: "LEVEL TA02", "1ST TIME", "PLAYER'S TIME"; CA content not seen (GUESS: LEVEL CAnn, total / target points, time limit).
- Plan top left (FUN_001F4DD0, origin and size from grid points 0 and 24): the port draws numbers and car. **Missing: the route line** (next row).
- **Route line** (SEEN grey with a yellow leg that changes): TOC **19079+`L`** holds one picture (128x160) per gate = that leg. Drawn each tick, i = next gate
  (`rules+0x109C`, copied by FUN_001DA310), n = gate count: leg n-1 (value 0.5); leg i if i < n-1 (0.5); leg i-1 if i >= 1 (1.0). The value at entry +0x14
  is alpha or brightness (GUESS; numbers use 1.0). Loader FUN_001FA1C0, common plan pictures 19078.
- SEEN: gauges, car name, TIRE / BRAKE as usual; no course map or progress bar; chase camera; countdown words **CATEGORY / RACE** then READY.

## 5. Result and award (FACT)
| Case | Rank (0 = 1ST .. 4 = 5TH, 5 out, 6 retire) |
|---|---|
| retired / not won (CA over time) | 6 / 5 |
| TA (001B0E10) | first i with time `desc+0xD90` <= target i; none → 5 |
| CA (001B0F00) | time over limit → 5; else first i with points >= target i; none → 5 |

| Award (FUN_00230940, table 3) | Rule |
|---|---|
| Statistics | FUN_003527B0(`sys+0x1C`, 3, rank): counters at `+0x1C + 3*0xC + {0xC, 0xBB0, 0xB74} + {1ST 0, 2..5 4, out 8}`; not on retire |
| C-EXP | only 1ST: `sys+0xD0B4` += record, cap 9999 (all records are 0) |
| Fans (`sys+0xC30`, `+0xD6C`) | gain table 3 = **0**; 1ST gives +1 only if the level-failed test of category_race.md 7.2 hits; other ranks: -0 |
| CP | **every time** (not only the first clear): prize of the rank (5 → 1 = 1,000 CP, 6 → 0) + sponsor bonus (1ST only). Written to `+0xD70` (cap 999999999), `+0xC24`, `+0xC28`, `+0xC78` twice |
| Cleared bit | only 1ST: TA `sys+0xD088+4c`, CA `sys+0xD05C+4c`, bit `L` |
| Items | none |
| C-Lv up | never in practice (C-EXP 0) |
| Day | not used up |

Result page (FUN_001E3E60, `desc+4`==8): 19227 part 0x10 = msg 0x382, part 0x11 = msg 0x3AD with `L`+1; the NORMAL-RACE / event name lines and the
**C-EXP row are not set**; PRIZE, SPONSOR BONUS, TOTAL PRIZE as category. Mode bar TA / CA ATTACK, popup CONTINUE + replay (GUESS, as category).
After CONTINUE: screen 2 state 3 on the same level and mode (section 1.1).

## 6. Sponsor bonus (all category races, 1ST only; FUN_0032C910, 0031F910)
```
sum = 0
for slot in 0..15:  id = s8 car_record[0x6C + slot]          // -1 = empty
    r = first of 40 records (TOC 3126, 0x28 bytes) with s16 r[0x24] == id; none → skip
    sum += s32 r[0x08 + 4 * slot_class[slot]]                // slot_class = s32[16] at ELF 0x3DDBC0 (values 0..5)
NORMAL: sum    ADVANCE: sum*2    MASTER: sum*3               // FUN_001B1340
GYMKHANA: (int)((float)sum * f32[min(L, 9)] at ELF 0x3B1EA0) // FUN_001B1000 / 001B1200
```
Unit = the CP prize unit (×1000). Stored in event +0x30; FUN_001B0DC0 returns it for rank 0, else 0. `car_record` = the 0xD8-byte record of the car in use.

## 7. Native port (2026-12-28)
Code: `src/game/gymkhana.*` (tables, gate rule, award, sponsor bonus), `category_state.*`, `category_art.*`, `battle.*`, `race_cones.*`, `race_course.*`, `race_hud.*`.
Complete from the level page to the return after the race, with the CLEAR mark. Not ported: replay.

| Checked against PCSX2_ref | Result |
|---|---|
| level page, levels 1 and 2 (blinking button and arrows masked) | 38.6..38.7 dB |
| icon page | 38.1 dB |
| gate arrow: gates 1..3 of level 2, place, direction, brightness | same; mean colour within about 5 (one frame 15) at the nearest frame |
| plan legs, top panel TA | by eye |

- Arrow: yaw +90 / -90 / 0 / 180 degrees around Y as in 4.2, at the height of the grid points. Its vertex alpha is halved; this factor is measured, the reason
  is not found in the code. D3D12 and Vulkan differ by 1 level in 17..20 pixels of a race frame.
- The title "GYMKHANA LEVEL n" slides inside its plate and is cut there. The digits start at frame 1 in 19202 and 13 in 19201 (large ones 0).
- 19201 (CA), as drawn by the port: TOTAL POINT, 1ST POINT, LEVEL CAnn, CLEAR TIME, PLAYER'S TIME.
- The way to 1ST place was run in native with a gate list cut to three gates; a whole level was not driven.

### COURSE DATA (screen 4, state 5; FUN_0024A640, FUN_00249A50, FUN_0024A260)
- Packages 19713 (backdrop: 0x372 in, 0x373 loop) and 19714 (0x374 in; part 0 = title, frame `L`+0x16; part 12 = plan, frame `L`+2). No texts; header
  and help bar with the empty message 0x32E. The plan depends on the level only, not on the course or on TA / CA. OK and CANCEL both leave.
- Back in state 4 the original starts only the loop 0x106 of 19437, not 0x105, so the frame of the photo is dark from there on. During the entry of the
  icons the button texts, the cursor and the car box are missing and the label stays.
- PCSX2_ref: page 45..52 dB, way in and back 36..50 dB (TA and CA of level 2). The other levels were not compared.

## 8. Open
| Item | How to close |
|---|---|
| CA race screen, help, result page (mode bar, popup, blank C-EXP row): never compared | capture |
| gate-pass cue (none found) | FUN_001BC2B0 |
| why the arrow has half the alpha | VU program of the 0IVX draw |
| sponsor bonus with stickers on the car: the test car has none (0) | capture |
