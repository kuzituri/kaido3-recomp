# VS BATTLE (two players, split screen)

Specification from static analysis of SLPM-66022. Nothing was observed on the running game.
Marks: **FACT** = read from the code or data, **GUESS** = inference. Numbers `0x...` in "msg" are message ids,
five-digit numbers are `BUILD.TOC` package entries. Shared widgets: `record_challenge.md`, `record_tour.md`.

## 1. Overview

Flow (FACT): mode select item 3 -> course -> direction / weather / time -> mode (SPEED KING / CA KING / SP KING)
-> collision question (not for SP KING) -> 1P: car source, maker, car, colour, shift assist -> 2P: the same ->
race (split screen) -> result page -> popup (RETRY / REPLAY / EXIT).

- Screen 0x2F, constructor FUN_0030F3D0, vtable 0x3E2CF0: +0x10 build FUN_0030EA20, +0x14 state-change hook
  FUN_0030B5C0, +0x1C update FUN_0030B640, +0x20 redraw FUN_0030E3C0, +0x24 state enter FUN_0030D320,
  +0x2C poll FUN_0030CE40, +0x30 draw FUN_0030C790. OK FUN_0030AE20, CANCEL FUN_0030ACC0, GO FUN_0030EE20.
- **Mode select enables the icon only while neither pad reports "not connected"** (command word 0x80000;
  FUN_0023E070 sets or clears bit 3 of the icon mask every frame).

## 2. Screen 0x2F (FACT unless marked)

### 2.1 States

| State | Page | Player | Help message | Instance group |
|---|---|---|---|---|
| 0 | course | 1P | 0x3C0 | 0x31, 0x32, 0x1A2 |
| 1 | direction, weather, time (3 rows) | 1P | 0x3C1 / 0x3C3 / 0x3C4 by row | 0x1A3 |
| 2 | mode (3 items) | 1P | 0x282C + mode | 0x1A5 |
| 3 | question collision, msg 0x282F | 1P | none | question 7 |
| 4 / 9 | car source (3 items), 1P / 2P | 1P / 2P | 0x2833 + item | 0x1A6 |
| 5 / 10 | maker | 1P / 2P | 0x3BE | 0x0C, 0x0D, 0x0E, 0x1A7 |
| 6 / 11 | car of the maker | 1P / 2P | 0x3BF | 0x0A, 0x1A8 |
| 7 / 12 | colour | 1P / 2P | 0x2836 | 0x0B, 0x1A8 |
| 8 / 13 | question shift assist, msg 0x343 | 1P / 2P | 0x34E (yes) / 0x34F (no) | question 7, 0x0E, 0x1A8 |
| 14 / 15 | car of the memory card list, 1P / 2P | 1P / 2P | 0x3BF | 0x0A, 0x0E, 0x1A8 |

Which pad: screen +0x22C is the active player (0 / 1). The state-change hook sets 1 on entering state 9 and 0 on
entering state 4. The update reads only the command word of that pad. So states 9..13 and 15 are driven by pad 2
alone, everything else by pad 1.

Pad 2 removed: the command word becomes 0x80000, which this screen does not handle. A 2P page therefore just
waits; no message is drawn by the screen (a generic handler elsewhere was not searched).

### 2.2 Screen fields

| Offset | Content |
|---|---|
| +0x230 | course cursor, 0..18 |
| +0x231 | row cursor of state 1 |
| +0x232 / +0x233 / +0x234 | direction (2) / weather (4) / time (2) |
| +0x235 | mode: 0 SPEED KING, 1 CA KING, 2 SP KING |
| +0x236 | collision answer: 0 YES, 1 NO |
| +0x237 | car source: 0 NORMAL CAR, 1 memory card slot 1, 2 slot 2 |
| +0x238 | cursor in the card car list |
| +0x23C..+0x2D3F | card car list: header, then records of 0xD8 bytes from +0x310 (count s16 at +0x30C; room for 50) |
| +0x2D40 | 1 = the card was read |
| +0x2D44 + p*0xE4 | per player: car record (0xD8; u16 colour at +0, car number at +8), assist (+0x2E1C), allowed answers (+0x2E20), normal-car flag (+0x2E24) |
| +0xC4 | course mask = save `sys+0xD4E8` |
| +0xD0, +0xF8 | maker cursor, maker mask |
| +0xD4 | car set shown (9 words) |

If `sys+0xEC66 == 0` the constructor first runs FUN_00315870(`sys+0xD4C4`) (the RECORD CHALLENGE block: free cars and
courses).

### 2.3 Entry state

| Previous screen | State |
|---|---|
| 1 (card read), read failed | 4 (1P) or 9 (2P) |
| 1, read succeeded | 14 (1P) or 15 (2P), card cursor 0 |
| 0x19 (car list, opened with R1) | 14 or 15, cursor kept |
| any other, also mode select and after the race | 0, everything zero |

On re-entry from 1 and 0x19 the choices (+0x22C..+0x238), the card list and both car selections are copied back
from the other screen's object.

### 2.4 Input

OK = bit 0x10, CANCEL = 0x20, R1 = 0x1000. Sounds (FUN_0020CFD0): 0 OK, 2 CANCEL, 3 / 4 cursor move (by the widget's
result type). R1 does something only in states 14 / 15 (sound 0, screen 0x19). A cursor move in states 6 / 11 sets
the colour back to 0.

OK:

| State | Effect |
|---|---|
| 0 | -> 1; rows reset to 0 (+0x231..+0x234) |
| 1 | -> 2; mode and collision reset |
| 2 | SP KING -> 4, else -> 3 |
| 3 | -> 4 (both answers) |
| 4 / 9 | NORMAL CAR: normal-car flag = 1, -> 5 / 10. Memory card: flag = 0, FUN_0031CE40(9), screen 1; no state change |
| 5 / 10 | reset the car record, -> 6 / 11 |
| 6 / 11 | maker 17 (cursor value 0x11) -> 8 / 13, else -> 7 / 12 |
| 7 / 12 | -> 8 / 13 |
| 14 / 15 | copy the card record to the player, -> 8 / 13 |
| 8 | -> 9 |
| 13 | GO (section 5), screen 0x34 |

CANCEL:

| State | Goes to |
|---|---|
| 0 | screen 0x0F (mode select) |
| 4 | 2 (also from a CA / SPEED KING run: the collision question is skipped on the way back) |
| 9 | 4 (back to the first page of 1P's car) |
| 8 / 13 | the state OK came from (history stack at +0x3C, count +0xBC) |
| 14 / 15 | 4 / 9 |
| others | state - 1 |

A state change fades when the two states are in different instance groups (FUN_0030EDC0: {0,1}, {2,3,4,9},
{5,10}, {6,7,8,11..15}).

## 3. Packages and page content (FACT unless marked)

Instance list at 0x3C5E50: common set (0..9, 0x25-0x27, 0xF1-0xF7, 0x143) plus:

| Instance | TOC | Use |
|---|---|---|
| 0x31, 0x32 | 19311, 19312 | course page and backdrop (same as RECORD CHALLENGE) |
| 0x0C, 0x0D | 19446, 19447 | maker page |
| 0x0A, 0x0B | 19324, 19325 | car, colour |
| 0x0E | 19448 | spec panel |
| 0x1A2..0x1A8 | 19717..19723 | VS pages (states as in 2.1) |
| 0x20 | (not looked up) | |

Sequences started at build (FUN_00222850; slots 0, 1 intro, 2 loop): 0x1A2 0x378 / 0x379 / 0x37A and slot 3 0x38A;
0x1A3 0x37B / 0x37C / 0x37D; 0x1A4 0x37E, slot 2 0x37F; 0x1A5 0x380 / 0x381; 0x1A6 0x382 / 0x383; 0x1A7 0x384,
slot 2 0x385; 0x1A8 slot 2 0x386. Course page sequences on entering state 0: 0x32 0x18 / 0x19 / 0x1A(loop),
0x31 0x14 / 0x15, arrows group 8 0x2B.

- **State 0** (FUN_0030C110): as the RECORD CHALLENGE course page. 0x31 parts 5 / 3 / 7 = course frames n, n + 0x13,
  n + 0x28 of the cursor; parts 4 / 2 / 6 the course being left during a change. Courses outside the mask are skipped by the widget
  (GUESS). 3D: the course preview FUN_0020F230(1, FUN_0031A9B0(cursor)).
- **State 1** (FUN_0030BD10, FUN_0030C480; instance 0x1A3): row plates parts 0x3B..0x3D; icons part 0x1F + direction,
  0x21 + weather, 0x25 + time; texts parts 0 / 2 / 4 = msg 0x3E8 START POSITION, 0x3E7 WEATHER, 0x3A5 TIME;
  values parts 1 = msg 0x333 / 0x334 (DOWNHILL / HILLCLIMB), 3 = weather name by kind (0x339, 0x33A, 0x33D, 0x33B,
  0x33C, 0x33E), 5 = 0x33F / 0x340 (DAYTIME / NIGHTTIME). Part 0x48 frame = course cursor. Parts 0x0D, 0x0E (rain/storm
  or snow/snowstorm icons) frames 0x19, 0x1C for a course with rain, else 0x1A, 0x1B (snow course). UP / DOWN change the row, LEFT / RIGHT the value.
  Weather and time masks: 0xF and 3 while the course cursor is below 11, else 1 and 1 (only fine daytime).
- **State 2**: msg 0x2829 + mode (SPEED KING MODE, CA KING MODE, SP KING MODE) on part 0x0C.
- **State 3**: question box over the page, cursor +0x236.
- **States 4 / 9** (0x1A6): item text msg 0x2830 + source on part 0x0E; player plate part 0x0B frame 9 / 10 and part
  0x0C frame 4 / 5 (1P / 2P).
- **States 5 / 10**: maker widget as RECORD CHALLENGE (FUN_0021FAB0, FUN_0021EF70); part 0x0D frame 0x0E / 0x0F = 1P / 2P.
- **States 6 / 11**: car panel FUN_0021EC50 / FUN_0021E270, spec FUN_0021EF50 / FUN_0021EE60; player frame: part 1
  frame 4 / 5. 3D car room FUN_0020F230(2, 4).
- **States 7 / 12**: colour widget FUN_0021D580(car, colour).
- **States 8 / 13**: question box (7) with msg 0x343 over the 3D car.
- **States 14 / 15**: list widget FUN_0021DBC0(cursor, count) with the card car in 3D.

## 4. Choices

- **Course**: the courses open in RECORD CHALLENGE (`sys+0xD4E8`; bought circuits and LONG COURSE included).
  Course id = FUN_0022A0C0(cursor), entries from FUN_00229D30(course, direction).
- **Weather kind** = FUN_0022A200(course, +0x233). **Night** = +0x234.
- **Mode**: the three above. There are no lap, handicap, boost or damage options; the only rule switch is collision.
- **Shift assist**: per player, starts on YES. NO is selectable only if car DB s32/float +0x1A0 <= 0
  (FUN_0031CCD0), as in RECORD CHALLENGE.
- **NORMAL CAR**: maker and car from the RECORD CHALLENGE car set `sys+0xD4C4` (264 bits; makers with at least one car
  in it), default record (FUN_0032D930), colours of the car; maker 17 has no colour page. At GO
  FUN_003196A0(record, course cursor, weather kind, 1) = the normal-car fit of RECORD CHALLENGE
  (`fit_record_car`: tyres by weather and course, brake pads, rear spring, hand brake).
- **MEMORY CARD**: screen 1 reads the system data of the chosen slot; the page lists that save's cars with their
  settings (GUESS: the owned cars). No maker or colour page. At GO FUN_003196A0(..., 0): the car is unchanged, except
  maker 17 cars, which get the weather tyres, the rear spring and the hand brake value.
- Both players may choose the same car and the same card (no check seen).

## 5. GO (FUN_0030EE20, FACT)

FUN_001B09C0 resets the descriptor, then:

| Field | Value |
|---|---|
| game mode `0x3B1E94` | **4** (RECORD TOUR is 3, a rival battle 1, record modes 2) |
| +4 / +5 / +6 / +7 | course / direction / weather kind / night |
| +8, +0x0A | start entries (FUN_00229D30, then resolved by FUN_001B0620) |
| +0x0C / +0x10 | 0 / -1 |
| +0x20, +0x6D0 | two car entries of 0x6B0 (1P, 2P); +0xD80 = 2 |
| entry +0x6A0 | bit 0 set for both; bit 3 (no collision) set for both when mode != SP KING and the answer was NO |
| entry +0x6A4 | shift assist |
| entry, next 4 bytes | from FUN_0032C7B0(car record) (GUESS: number plate) |
| +0xED0 kind | by mode from table 0x3C6C20: SPEED KING 2, CA KING 1, SP KING 0 |
| +0xED1 class | 4 (copied from the game mode) |
| +0xEE4 | 2 (as a rival battle) |
| +0xEE5 | 4 (default) |

No entry has an AI driver. Then FUN_001B0870 requests the race and the screen goes to 0x34.

## 6. Race

### 6.1 Split screen (FACT)

- The flag is `*(0x3F2710)+8`, set by FUN_00132AD0 when the game mode is 4 **and the replay counter 0x3B1E90 is 0: a VS replay is a single full-screen
  view**.
  Two camera objects exist at `0x3F2710` +0 (1P) and +4 (2P).
- View structs of 0x5C0 bytes at 0x3F3080: index 0 full screen, **1 = top half (y 0, height h/2), 2 = bottom half
  (y h/2, height h/2)**, full width (FUN_00162F30). 1P is on top. The split is horizontal.
- FUN_00155B20 writes the same camera focal length into the full-screen record (+0x44) and the split record
  (+0x3A4), and the view's pixel aspect comes from the full screen height (fy = 0.9125 fx): so the horizontal field of
  view is that of a one-player race (55 degrees) and each half shows half the vertical field. Projection centre = middle of the half (GUESS).
- Each camera follows its own car (FUN_00132B20). The view cannot be changed: FUN_00131EE0 does nothing in VS
  (GUESS: it is the Triangle handler) and FUN_00132750 starts with view 0 (camera behind the car). The mirror belongs
  to the single view only.
- **Collision NO also changes the drawing**: FUN_00139CC0 sets `+0x720 = 1` for the entries with flag bit 3 in mode 4,
  the ghost path of FUN_0013AE20, which picks view and camera per car when split (GUESS: the opponent's car is half
  through in the other player's half).
- FUN_00162F30 has a parameter (`0x3F3078` = 2) that changes a distance of the views from 2000 to 1400; whether the
  split sets it was not traced.

### 6.2 HUD

FUN_001FFFB0: HUD type `+0x138` = 9, flag `+0x388` bit 0 = two players, `+0x134` = 2 views, per-player state at
+0x140 + p*0x124. Packages come from table 0x3D6040 with the second (two-player) column:

| Use | 1P game | VS |
|---|---|---|
| HUD | 19190 | **19206** |
| countdown | 19191 | 19248, with the words package **19293** (table 0x3D6130: READY, SPEED KING / CA KING / SP KING; same counts as 19248, GUESS: used in its place) |
| reverse, arrows, finish word | 19192, 19193, 19212 | 19207, 19208, 19213 |
| table 0x3D6040 row pair 5 | 19194 | 19247 |
| top panel by mode | | 19211 SPEED KING, 19209 CA KING, 19210 SP KING (`+0x139` = 0x0F / 0x11 / 0x10) |
| other rows | | 19218 (`+0x13C` = 4), 19238 result page (`+0x13D` = 0x0C), 19224 popup (`+0x13E` = 5) |
| pause | | 19245 (`+0x13A` = 3) and 19246 (`+0x13B` = 4) |

- 19206 holds every per-player element twice, the second 224 px lower: e.g. gauges at (520, 164) and (520, 388),
  needle sprites at (504, 82) and (504, 306). The meters of FUN_001F4680 draw at y 88 and y 312 (x 504),
  and a third one at (24, 408).
- The course bar at the left (x 24, y 112..320) exists once and is shared.
- Corner arrows: FUN_001F6580 (two players). No separate minimap package was seen.
- The countdown is one for both players (GUESS: centred on the whole screen).

### 6.3 Rules and end (FACT: FUN_001B3E40, FUN_001B1900)

| Mode | Race flags | End and winner |
|---|---|---|
| SPEED KING | goal | the first car at the goal wins; the race ends at once |
| CA KING | goal, CA points | ends when **both** have passed the goal (FUN_001B62B0); more points wins, equal = draw |
| SP KING | SP gauges (12000 each), goal, contact damage | a gauge at 0 loses; else the first at the goal wins |

- SP KING is the battle of `go_pass.md`: gap drain FUN_001B63F0, rate factors by the power difference of the two
  cars (+0x123C: 2.0/1.0 down to 1.5/1.5), wall damage 40, car damage 10.
- No time limit and no lap option. A circuit ends at its normal goal.
- Result bytes: desc+0xEC8 = kind of finish (1 goal / points, 2 gauge empty), **desc+0xEC9 = winner: 1 = 1P,
  2 = 2P, 3 = draw**.
- Pause menu: FUN_001ECDD0 has no VS test (its only game-mode test is for mode 5); only the packages differ
  (GUESS: the rows of `race_pause.md`, with RETIRE). Which pad opens it and who wins after a retire were not traced.
  A retire is desc+0xEC8 = 3.

## 7. Result and exit

FUN_001EAC50 / FUN_001E8F40 with result type 9, page scene 19238, popup 19224 (FACT).

- Title msg 0x35F ("%s %s"): first word by kind (0x39E SP, 0x369 CA, 0x39F SPEED), second 0x388 (KING MODE).
- Banner: part 0x0E of 19238, frame **4 = "1P WIN!!"**, **5 = "2P WIN!!"**, 6 = neither (draw).
- Other parts follow the common page code (date, course, direction, weather, time; `battle_hud.md` 6.2). The exact set
  visible for type 9 was not checked. 19238's root has parts 10..16: four of type 3, the banner 14 at (176, 268), two
  groups at (24, 192) and (24, 216).
- Popup type 5, items from table 0x3D5BC0: **RETRY, REPLAY, EXIT** (item types 1, 2, 4). No REPLAY SAVE, no CONTINUE.
  After a retire REPLAY is off (item type 2 has mask 1; `res+0x1610` bit 0 is set when desc+0xEC8 == 3).
  Item list widget ids 0x0E / 0x0D / 0x0F (table 0x3D5BE0 row 5).
- RETRY restarts the same descriptor and REPLAY plays it (as for other modes, message 0x0E values (0,1) and (1,1)).
- EXIT leaves the race. The screen manager stored 0x2F as return screen and FUN_00210BB0 has no branch for mode 4, so
  it returns there: VS BATTLE from the course page (GUESS: derived from code, not observed).

**Save**: nothing is written. There is no win counter, no money or record update (FUN_00210BB0 does nothing for mode
4). The only change is the in-memory initialisation of `sys+0xD4C4` on first entry. The second card is only read.

## 8. Open points

1. Nothing here was checked against the running game (two pads are needed).
2. Pause menu in VS: which pad opens it, what RETIRE does to the winner and the result page.
3. Exact parts and texts of result page 19238 and popup 19224 for type 9, and the frame 6 picture (draw).
4. Positions of the parts of 19248, 19293, 19207, 19208, 19213, 19209-19211, 19218 and their sequences; when the top
   panel is shown.
5. Card read (screen 1 with job 9): its pages and messages, failure cases, and which cars are copied; screen 0x19 with
   the card list.
6. Sequences per state on 0x1A2..0x1A8 (which slot starts in which state) and the parts not listed in section 3.
7. Widget directions (up/down or left/right) on pages 2 and 4 / 9.
8. View centre per half, the far-distance parameter of the views, and whether detail or effects differ in split screen.
9. Which song plays in the menu and race; replay camera of a two-car replay (FUN_00134250 alternates the two cars).

## State of the port
Menus (states 0 to 13) are ported: `vs_scene.{h,cpp}` (rules, question, kind of car), `record_course` with `versus` (course and conditions),
`day_shop_*` with `versus` = 1 or 2 (makers, car, colour, shift assist). Still pictures 38 to 52 dB against PCSX2_ref, cancel paths included.
The race is `vs_race.{h,cpp}` (rules in `game/battle.cpp` with `BattleSetup::versus`), its result page the `versus` part of `battle_hud`. Missing: the words NOW LOADING. The second memory card is not read. Standing result page 46 to 52 dB; popup 30.7 dB because of the
pale icon; road pictures 27 to 30 dB (edges and road texture, as in race_view.md 6). After a contact of the cars the run differs slightly from the original.

Seen in PCSX2_ref:
- The question about collisions opens on YES, its help bar is closed (no room for a text line).
- The plate of the chosen row of the condition page glows from the first frame of the page on, also while the page fades.
- When player 2 opens the page of the same car as player 1, it is there at once: no ring, it turns from the first black frame on.
- The label of the kind of car appears about 19 frames later for player 2 than for player 1.
- The race starts with the countdown and "SPEED KING STYLE READY" in both halves; when the other car reaches the goal, the word CONCLUDE stands in
  both halves, then fade out and the result page ("1P WIN!!" / "2P WIN!!" blinks) with the popup RETRY, REPLAY, EXIT. EXIT goes to the course page.
- Both halves show the view from the driver's seat, not the camera behind the car (6.1 is wrong there); the cars stand side by side at the start.
- A half has no sky and no hills: background, draw distance and fog are those of group 2 of the scene record (100 m on most courses). There is no vertical filter
  as in a one-player race: each field is drawn on its own rows (field 0 is row 2r + 1 of the port, field 1 row 2r).
- START of either pad opens a menu with CONTINUE and EXIT (19245). EXIT goes to the course page without a result page.
- CA KING shows the large points of both players all the time, 0 outside the caps.
- Collision NO: the other car is drawn solid (the guess in 6.1 is wrong).
- GUESS: both pads move in the menu, whoever opened it.
- Countdown (19248): its digits are as large as their pictures (80 x 96), like those of 19191 (SEEN). Standing cars before GO, HAKONE day: 30 - 31 dB (rows 2r / 2r+1 of the port against
  the fields); the rest is single pixels at the edges of distant fences, trees and guard rails in the half-height picture. While driving 20 - 29 dB. Open.

## 13. REPLAY (SEEN vsq, vsu; `VersusRace::start_replay`)

- One whole picture from the roadside, the cameras of `replay.md`; Triangle does nothing. The countdown is package 19293 (frames of parts 9 to 11: 20 SPEED KING, 17 CA KING, 18 SP KING / 21 STYLE / 19 READY). No dials.
- FUN_00134250: 180 frames after GO and later the camera goes over to the other car when that one is ahead (and not yet at the goal), or its own car is at the goal, and the other car is in another part of the road.
- When the race ends the camera of the end comes; about 90 frames later the picture goes dark and the popup returns with the cursor on REPLAY.
- START (either pad): package 19246 with CONTINUE, AGAIN, END REPLAY; motion sequences 0x27 / 0x28.
- The cameras are chosen at random in both programs, so only the pictures of the same camera can be compared (by eye: the same).
