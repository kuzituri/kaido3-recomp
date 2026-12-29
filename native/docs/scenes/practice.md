# PRACTICE (GO PASS → PRACTICE), screen 0x1A

From static reading (Ghidra, RAM addresses) and the PCSX2_ref capture `pr2` (inputs in `build/native_ref/pcsx2/menu/pr1.in`). **SEEN** = in the capture,
**FACT** = in the code, **OPEN** = not determined. Sections 6 to 8 are the native version.

## 1. In GO PASS (screen 0x0B)
Menu item 2 (PRACTICE) → state 3: two buttons TA ATTACK / CA ATTACK (package id 13b = TOC 19537, sequences 0x1D1 / 0x1D2; SEEN 3230..3560),
texts 0 / 1 = message 0x35F ("%s %s") with 0x3A3 (TA) / 0x369 (CA) and 0x361 (ATTACK), cursor `scr+0x1F3`; the SELECT hint is dimmed; help text as for the menu item. OK → fade → screen 0x1A. CANCEL → menu.

## 2. Screen 0x1A (FACT)
Ctor 002C3F10, vtable 0x3E2890: build 2C39A0, update 2C10B0, redraw 2C38B0 (courses < 11: 2C1F40, others 2C1860), state-enter 2C2D50, in-poll 2C2AB0,
out-poll 2C2840, OK 2C0EA0, race request 2C3A50, marker glide 2C13F0.
Packages (list 0x3C5890): common 0..9, 25, 26, 27, F1..F7, 143, own 13C..141 (13C background, 13D course bar for < 11, 13E the same for >= 11,
13F markers for < 11, 140 markers for >= 11, 141 submenu); 7 = popup. TOC: 13C 19538, 13D 19539, 13E 19540, 13F 19461, 140 19541, 141 19542, popup 19307.

| Field | Content |
|---|---|
| +0xC0 | first state: 0 (course < 11) or 2 (circuits) |
| +0xC1 | kind from GO PASS +0x1F3: 0 TA ATTACK, 1 CA ATTACK |
| +0xC2 / +0xC3 | START / GOAL point, 0..9 (first values 9 and 0); circuits: 0..1, GOAL is always the other one |
| +0xC4 | submenu cursor: 0 START PRACTICE, 1 COURSE DATA (a widget with 3 entries; two are used) |
| +0xC5 | shift assist answer: 0 YES, 1 NO; opens on YES when `sys+0x21D40` == 1, else NO |
| +0x1F0 / +0x1F4 | wanted / shown x of the moving marker |
| +0x1F8 | course |

| State | OK | Help message |
|---|---|---|
| 0 START | → 1. If START == GOAL: GOAL + 1 when START < 5, else GOAL - 1 | 0x3C1 |
| 1 GOAL | → 3; nothing when START == GOAL | 0x3C2 |
| 2 circuit direction | → 3 | 0x3C1 |
| 3 submenu | START PRACTICE → 4; COURSE DATA → screen 4 (course data; comes back to state 3 with the points kept) | 0xBE1 + cursor |
| 4 shift assist (0x343, buttons YES / NO) | race request, → screen 0x34, back screen 0x0B | 0x32E |
CANCEL: previous state; from 0 or 2 → screen 0x0B (which opens on state 3). Cues: OK 0, CANCEL 2, move 3 (default argument of FUN_0020CFD0; submenu and
points), and one case (widget value 2) with cue 4. States 0..2 allow the SELECT shortcut menu only while the marker stands.

**Markers**: x = point * 56 + 24 (circuits: point * 9 * 56 + 24), objects 0x20 START and 0x21 GOAL of package 13F (0x10 / 0x11 of 140), command 2.
A move starts when the wanted x differs from the shown one: sequence 0x14D (to the left) or 0x14E (to the right) moves the marker, and its offset is added
to the shown x; input is held until it ends. In state 1 GOAL never stays on START: moving right it steps on (+1, or -1 at 9), moving left it steps on
(-1, or +1 at 0), and glides once more.

**Course bar** (package 13D, courses < 11), lo / hi = smaller / larger point, L(a, b) = length between points:
- segments 0..8 shown for lo <= i < hi; picture frame = course * 2 + 1; the course line (object 10) frame = course * 2; background object 14 frame = course;
- profile (object 0xF): x ends = L(0, p) / L(0, 9) * 260 + 3 for lo (command 0x1C) and hi (0x1D, 0x1E); heights = 63 - L(0, p) / L(0, 9) * 60, for lo at
  commands 0x2C and 0x2E, for hi at 0x2D; object 0x10 keeps 3 and 263;
- texts: LENGTH (row 12) = trunc L(hi, lo), INTERVAL (row 11) = trunc of FUN_0031A150(hi, lo), format 0x326.
- L = FUN_0031A580: floats at 0x3DCEF0 + course * 0x48, nine per direction (first nine for START > GOAL, next nine for START < GOAL), summed from lo to hi.
  HAKONE 9 → 0: 4113 (SEEN). FUN_0031A150 is the height table, same shape: address OPEN.

**Sequences on entry**: state 0 from outside: 13C 0x1D3 and 0x1D4 (loop), 13D 0x1D5, 13F 0x1D6; every state 0..2: 0x1D7 on the active marker label (object 1 START,
4 GOAL; the other is shown still) and buttons 0x1D8 from object 0x1E; circuits: 13E 0x1D9, 140 0x1DA, 0x1DB, 0x1DC. State 3: submenu 141 0x1DD, 0x1DE
(texts 0xBDF, 0xBE0). State 4: popup 0x2C7 / 0x2C8.

## 3. Race request (FACT)
Request: course = FUN_0022A0C0(course), direction byte = START <= GOAL, +2 weather = FUN_0022A200(course, `sys+0xCD8`), +3 night = `sys+0xD14`,
u16 +4 / +6 = START / GOAL, +8 = night ? `sys+0xCE4 + course * 4` : 0. Player's car record (compound by weather for +0xC4 = 2 or 3), start and goal points in the car
entry too. Rule block: kind byte 2 for TA ATTACK, 1 for CA ATTACK, +0x14 = 4. Shift assist = 1 - (+0xC5).
TA ATTACK is the race of TEST RUN (kind 2: PLAYER'S TIME, corner arrows, course map with GOAL distance, progress bar; SEEN in capture `pr3`, HAKONE 9 -> 0, night), with
two differences seen: the words under the countdown are SECTION / PRACTICE in place of RUN / FOR / TRIAL, and the race may begin and end at any point.
From OK on the question (pr3 4600) the screen is black until about 4950; GO at about 5190. CA ATTACK during the race, what happens at the goal, and the way back
(screen 0x0B, state 3): OPEN.

## 4. After the goal (SEEN in capture `pr4`, HAKONE P7 -> P6, shift assist on)
The points may be moved while the marker glides about 10 frames per step; LENGTH / INTERVAL change at the press. The race starts at the START gate of the chosen
point and the map counts the distance to the chosen GOAL (0.32 km). Goal crossed at about 6690 (time 18.174 s); the result page is there from about 6800:
header, course name with PRACTICE beside it, bar TIME ATTACK, three cells DOWNHILL / FINE / NIGHTTIME, bar TOTAL TIME with the time; help bar without a
message (SELECT and CANCEL dimmed, OK lit). It waits for OK.
At the goal the word CONCLUDE comes over the race as after a battle and the picture fades out (6700..6780). OK on the page (pr5 7200): the page is
darkened and the menu of four icons opens: RETRY, replay, save replay, exit (help of RETRY: run once more under the same conditions); RETRY (7600) starts the
same race again (countdown at 7800). The save icon writes a replay to the memory card: never choose it in a capture. Exit → GO PASS: not captured.

## 5. CA ATTACK (SEEN in capture `pr6`, same section)
Words under the countdown: SECTION / PRACTICE / (READY). HUD: TOTAL POINT with "0 pts" in the place of the car name, a large "0 pts" at the top right,
REST THE CAP with the number of gates left (03 at the start of P7 -> P6, 00 before the goal), then PLAYER'S TIME. Page: bar CA ATTACK, the same three cells,
TOTAL CA POINT "0pts". How points are given: section 8.

## 6. Native version: the menus (compared with capture `pr7`, 2026-12-27)
`practice.h/.cpp` and the PRACTICE page of `parking_state` / `parking_art`. Course 0, even rows: GO PASS page 50..56 dB (without the film), screen 0x1A 36..43 dB, the menu
leaving and coming back 50 dB and more. One frame at the end of the entry animation is 34.7 dB (light of the first point). The load before screen 0x1A is 21 frames
longer than the common one (`fade_exit_label`); the load on the way back to GO PASS is longer in the original too and is not measured.
Not compared: circuits (courses 11 and up), GOAL stepping over START, the way back from COURSE DATA.

## 7. TA ATTACK race (ported)

- `game::Battle` with `solo`: our car alone on the start slot of a TEST RUN, clock, goal. No contact, no SP, no rival.
- Goal (FUN_001B8350): the number of the road piece under the car is compared with that of the goal point. Against the point order the piece
  before the goal point counts, so the goal comes one point (2.5 m) early. The time is taken between two ticks (FUN_001B6B30):
  `clock - (1 - part) * 16.67 ms`, `part = (|goal - prev| - f0) / (f1 + |cur - prev| - f0)` in road points; f0, f1 = the fractions +0x18CC, +0x18C8
  as they are, also against the point order. SEEN 18.174 s, port the same.
- 19292 replaces 19272: names, drive icon, PLAYER'S TIME (digits 0..6, frame = digit). The bar and the map have no rival; our marker at x = 28.
- Words of the countdown (19191): frames 20 SECTION, 21 PRACTICE, 22 READY.
- From the goal to the banner 7 frames (FIT), then as in a battle. The car is driven by the stop driver of the AI (FUN_001C30F0: both brakes,
steers to the road point 5 ahead; its input follows from the state one frame before and works in the same step; the brakes begin 2 frames after the frame that crosses the goal, SEEN pr8), the gearbox goes on by itself, the lamp of the hand
  brake stays dark.
- Page: 19214, course name, 19225 without the banner (TIME ATTACK), 19228 (word PRACTICE, TOTAL TIME), header 19301 over everything (the shade of
  the popup does not reach it, in battles neither).
- Popup type 1 = 19220, sequences 0x36 / 0x37: RETRY, REPLAY, REPLAY SAVE, EXIT (labels 0x39B, 0x39A, 0x39A + 0x39C, 0x37D; help 0x6A9 + type).
  The gold plate blinks anew after each step of the cursor. RETRY and EXIT: the plate goes, the popup stays, 20 frames to black. CANCEL: the popup
  closes (17 frames). REPLAY and REPLAY SAVE are not ported (error cue).
- RETRY loads the same race again. EXIT opens GO PASS on its menu (ENTER PARKING) as a fresh entry: frame, names and icons come in, input after 70
  frames. The way back from the parking does the same (SEEN px1); CANCEL on screen 0x1A leads to the PRACTICE page without it (SEEN px2).
- RETIRE of the pause menu: result page and popup, see race_pause.md (RETIRE).
- The course map of the races (line, arrows) is drawn in the full-height stage: the field copy filters it up and down (7/32, 1/2, 9/32 and
  15/32, 1/2, 1/32 of three rows). Port: `field_copy_alpha`.

Compared with PCSX2_ref (HAKONE, P7 to P6, throttle only; the fields of the reference lie on the other rows there): countdown 40-41 dB, drive 32-41,
page 35.3, popup 35-41, dark 42-50, GO PASS 37-56. Below 35: moving frames at places (smoke, 32), a late frame of the reference (27), the second after
the goal (30-34: place within 3 cm, steering equal, heading 0.03 to 0.16 degrees off).

## 8. CA ATTACK race (ported: `game/ca_points.h`)

The race of section 7 with points for sliding (FUN_001B7880, FUN_001B65F0).

- Caps: course lists + 0x20 = {count, pointer}, entries of 20 bytes {number, section, point, section, point}: first and last road piece. Only the caps with
  both ends between the start and the goal count (P7 to P6 of HAKONE: 3 of 21).
- Each tick inside a cap: slip angle in degrees (none below 10, none below 30 km/h) * v * (1 + (v - 8.33) / 27.8) * 1.5 with counter steer
  * (1 + 0.2 per spinning front/first wheel) * 1.2 with the throttle open * (1 + 0.3 * front share) * 0.02, cut to a whole number.
- Leaving the cap adds its points, and from the second cap in a row with 1000 points or more also +1000, +1500, +2000, then +3000. A wall or less than
  3 km/h ends the cap without points (STOP JUDGMENT!) and ends the row.
- HUD: 19291 instead of 19292 (TOTAL POINT, REST THE CAP, time) and 19269 (counter and words) with the sequences 7..12 of the bank 19077: counter white
  while it rises, counter jumps, ACTION!, praise, COMBO BONUS, STOP JUDGMENT!. After a cap the counter runs over into the total, 20 a frame.
  Praise by the points of the cap: up to 1000, 2500, 4000, 7500, more; nothing below 100.
- Cues: 14 into a cap, 11 (loop) while the points rise, 10 for a good cap, 13 for a lost one.
- Page: bar CA ATTACK (0x369 + 0x361), TOTAL CA POINT (0x3A6), the points with "pts" in blue.

Compared with PCSX2_ref: without points (pr6) countdown 40-41 dB, page 36. With a slide in the first cap (ca1; the car does not take quite the same line, so no
dB): counter 441 / 895-995 / 1427 / 2324 / 2703, port 453 / 889 / 1356 / 2340 / 2772 in the same frames; ACTION!, STOP JUDGMENT! and REST THE CAP alike.
SEEN only in the port: praise, COMBO BONUS, the counter running over into the total.
