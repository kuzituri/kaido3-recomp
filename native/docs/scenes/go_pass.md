# GO PASS: race against one rival (menu and rule side)

Corrections: `battle_hud.md` is right where the two differ (gap number layout; popup package 19221; BATTLE TIME 19229; the result page runs inside
the race screen).

From static reading (Ghidra), package dumps and PCSX2_ref captures `build/native_ref/pcsx2/menu/gp1..gp4`
(HAKONE downhill, night, fine, SP battle; NNNNN = vsync; race RAM `gpe/ee_05150.bin`). **SEEN** = in a capture. **FACT** = seen in code, **GUESS** = inferred,
**OPEN** = not determined. Rival driving: rival_drive.md. `sys` = save payload. Cues: 0 OK, 2 cancel, 3 move, 4 refused.
Pad: 0x10 OK, 0x20 CANCEL.

## 0. Path (night)

HOME 0x0D item 2 → GO PASS 0x0B (course → menu) → parking area 0x09 (area → rival → submenu → 3 steps)
→ [film 0x35, 6.6] → fade, NOW LOADING → race 0x34 → CONCLUDE → result page → popup (CONTINUE) →
post-race dispatcher FUN_00210bb0 → [film 0x35, 6.6] → parking area 0x09 (SEEN: area page, gp3 7450).

`sys+0xD14`: **1 = night** (HOME 0x0D), 0 = day (HOME 0x0C). HOME → 0x0B uses a 40-frame fade-out, generic fade-in.

## 1. GO PASS, screen 0x0B (FACT)

Ctor FUN_00277800, vtable 0x3E2480: build 2776D0, leave 279280, update 2796C0, redraw 277480,
state-enter 2769A0, in-poll 276420, out-poll 275FC0, OK 278290, CANCEL 2780D0.

Instance:TOC package list: common 0:19301 1:19302 2:19303 3:19304 4:19305 5:19739 6:19306 7:19307 8:19580 9:19614
25:19425 26:19426 27:19484 f1..f7:19429,19430,19431,19432,19433,19434,19435 143:19513;
own a8:19386 a9:19387 aa:19388 ab:19389 ac:19436 13b:19537 6c:19653 ad:19445 12e:19526 197:19670 198:19671 199:19672.

| State | Page | Sequences on entry |
|---|---|---|
| 0 | course select, title msg 0xE7E | aa 0x96,97,98; a9 0x94,95; a8 0x90,91 |
| 1 | menu | ab 0x99,9B,303,304 |
| 2 | day category race list | ac 0x103,104 |
| 3 | practice sub-menu → screen 0x1A | 13b 0x1D1,1D2 |
| 4,5 | event popups | 6c 0x2E9,2EA; ad 0x12F,130; 12e 0x1B8 |
| 6,7,8 | tyre exchange, part list, confirm | 197 0x2FE,2FF; 198 0x300,301; 199 0x302 |

Cursor bytes: course scr+0x1F0 (remembered at *(0x500220)+0x18, FUN_0031CE50/60), menu +0x1F1, list +0x1F2,
+0x1F3, night copy +0x1F4. Course mask +0x1EC = `sys+0x49C4`; if night or `sys+0xCD8`≠0 it is ANDed with
FUN_00327240(0) (bits 0..10). Course selector FUN_00212B40: ±1 over set bits, wrapping over bits 0..20.

Entry by previous screen (*(0x4FEB98)+0x20): HOME (0x0C/0x0D) → state 0; −1 → 1; 9 → 1, menu item 1;
0x1A → 3 (history holds 2); 2 → 2 with cursors restored.

State 0 OK: first visit of course < 11 (bit of `sys+0x49C8` clear) sets the bit, queues an event
(type 1, arg course+3, 0x17) and goes to screen 0x35, which returns to 0x0B; otherwise state 1.

State 1 items (title 0xE7F+i, help 0xE83+i), mask +0x1F8:

| i | Item | Shown when | OK |
|---|---|---|---|
| 0 | CATEGORY RACE | course < 11 and day | state 4 if a type-2 event is queued (FUN_00353110, `sys+0xD0B8`), else 2 |
| 1 | ENTER PARKING | always | screen 9 (fade) |
| 2 | PRACTICE | always | state 3 → 0x1A |
| 3 | TIRE EXCHANGE | current car record +0xC4 == 0 | state 6 → 7 (part ids 0x237..0x24D, category 0x18) → 8; leave hook writes the car record |

Night menu = ENTER PARKING, PRACTICE, TIRE EXCHANGE. CANCEL: pop history; state 0 → 0x0D (night) / 0x0C (day);
refused in states 4,5,8.

Day version (left out beyond this): CATEGORY RACE list titles 0xED2+i (NORMAL, GYMKHANA, ADVANCE, MASTER,
PADDOCK), help 0xED7+i, mask +0x1FC from FUN_00230830, OK → screen 2.

## 2. Parking area, screen 9 (FACT unless marked)

Vtable 0x3E2400: build 2703F0, leave 2661B0, update 2684B0, redraw 26FE40, state-enter 26EE30, in-poll 26E580,
out-poll 26DEB0, OK 266CB0, CANCEL 266B50.

Added packages (besides common): 12b:19543 12c:19524 12d:19525 12e:19526 12f:19527 130:19528 131:19529
132:19530 133:19531 134:19532 135:19533 136:19534 137:19535 138:19732 139:19536 13a:19726 b1:19730
ad:19445 ae:19502 b0:19504 11d:19458 11e:19454 11f:19455 120:19457 0e:19448 16:19652 1e:19710.

Cursor: state +0x1DD, course +0x1DC, area +0x1DF (0..4; keys 0x400 / 0x2000 = −/+, wrap), slot +0x1E0 (0..5),
submenu +0x1E1 (mask +0x214). Key 0x1000 = info page. Backdrop group by course: {0,1}:0 {2,3,4,10}:1
{5,6,7}:2 {8,9,16}:3 else 4.

### 2.1 Who is parked: FUN_0022EFF0 (uses RNG FUN_00141480)

Runs on entry from 0x0B. Writes `sys+0x5258` = 5 areas × 6 s32 rival ids (−1 empty).

1. Draw rand%10 five times; each picks an area's slot mask from the table at 0x3D7E50
   {13,15,19,23,25,26,29,2A,31,32} (hex).
2. Candidates, 4 priority classes. Class 0: story boss records 0x20F/0x210, sponsor rivals 0x18D..0x1B4,
   rival+0x38 bit 0x20. Classes 1/2: queued type-3 events, mark (+0x17D) 2, team leaders (mark 1 members are
   replaced by the leader, FUN_0032C6B0(team +0x174)). Class 3: beaten rivals flagged to return
   (rival+0x34 bit 0x10000000 night / 0x08000000 day). Never-beaten ones need `status` (sys+0x49D0+6·id) ≠ 0.
3. Fill up to 10, class by class: rand%count picks the rival (class 1 is taken in descending order instead),
   rand%5 the area, a random free bit of the area mask the slot.

Availability FUN_00230350: rival+0x34 bit 28 night / 27 day; bit (day−1)%7; bit 7+((day−1)/7 & 3);
bit 11+((day−1)/28 % 12); weather bits 0x800000<<w; fans `sys+0xD6C` ≥ s16 rival+0x3C;
player car id in the five s16 at rival+0x3E (−1 = any).

Note `sys+0xCE4` (open CA areas) and `sys+0x52D0` (day category lineup, day_night.md 3) do **not** choose these rivals.

Id classes FUN_00327D20: 0..0x164 → 0 (normal), 0x165..0x1B4 → 1 (sponsor), 0x1BF..0x1FB → 2 (story),
0x20F/0x210 → 3 (boss). Hovering a class-0 rival raises its `status` to 2 ("known").

### 2.2 States

| State | Meaning |
|---|---|
| 0 | area select; OK → first occupied slot, state 1. CANCEL → 0x0B |
| 1,2 | rival list (two states alternate for the page animation); OK → 3 (sponsor: screen 0x2B, or 5 if ≥16 sponsors) |
| 3 | rival card / talk; OK → 6 |
| 4 | rival info page |
| 6 | submenu: 0 battle, 1 profile/talk (state 0xB), 2 COURSE INFO (screen 4). Unbeaten team leader narrows the mask |
| 8, 9 | not enough CP; cannot bet |
| 0xC, 0xD, 0xE | confirm car bet / part bet |
| 0xF, 0x10, 0x11 | pre-race question(s); SEEN: one dialog "enable shift assist?" YES/NO, default NO (gp1 4100); OK → build request. Why three states: **OPEN** |
| 0x12..0x1D | event pages after a race (queue driven) |

Stake FUN_00234E90: not yet beaten → item rival+0 with type rival+0xC (team member: leader's); else CP rival+4.
Types: 1 part, 2/3 car, 4/5 CP (CP halved by level bits `sys+0xC88+4·level`). Battle OK: cost > CP `sys+0xD70`
→ 8; part → 0xD; car → 9 or 0xC (condition GUESS); else 0xF.

## 3. Race request: FUN_002715D0 (class 0 rival) (FACT)

Differs from race_start.md §1 (TEST RUN). FUN_001B09C0 resets; `DAT_003B1E94` = 1 (rival race).

| Field (descriptor = *(0x4C9188)+n·0xFB0) | Value |
|---|---|
| +4 course | FUN_0022A0C0(course index) |
| +5 direction | rival+0x34 bit 29 |
| +6 weather class / +7 night | FUN_0022A200 / `sys+0xD14` |
| +8, +0xA | u16 rival+0x2C, +0x2E (start positions) |
| +0xC | night ? `sys+0xCE4+4·course` : 0 |
| +0x20 + i·0x6B0, count +0xD80 | player first, rival second (count 2) |
| +0xED0 (0xD8 bytes) | condition block below |

Condition block (defaults FUN_001B0D70, then FUN_00327900, FUN_00327940):

| Off (desc) | Value |
|---|---|
| +0x00 (+0xED0) | rival+0x30, **battle kind** |
| +0x14 (+0xEE4) | 2 (rival battle) |
| +0x20 (+0xEF0) / +0x28 (+0xEF8) | rival id / mark +0x17D |
| +0x2C (+0xEFC) | float rival+0x10 (dry) or +0x14; already beaten → (0→1.0)·0.8 |
| +0x34 (+0xF04) | first time only: 2 for marks 3,4,7,13,14,15; 1 for 9..12 (queues a scene) |
| +0x68 | already beaten |
| kind 1,2,5,6,7 | time / points / count parameters from rival+0x18..+0x24 |

Screen after submit: 0x35 (film, 6.6) if +0xF04 == 1, else 0x34. Unbeaten team members queue several slots (relay);
rival+0x38 bit 0x10 chains two.

Player car = current record (`sys+0x387C`==−1 ? +0x3880 : owned list), passed through FUN_00327370 if
record+0xC4 is 2 or 3. Rival car = FUN_003273F0(record, rival+0x4C), +0xC4 = 2, FUN_00327370.
Writers for sponsor (2711F0), story (270B70) and boss (2704C0) rivals were not studied.

## 4. Battle kinds (rival+0x30)

TOC 3101: 529 records × 0x184. First 357 rivals: kind 0 = 210, 1 = 25, 2 = 25, 3 = 24, 4 = 73.

| Kind | Screen name | Rule |
|---|---|---|
| 0 | SP (msg 0x39E) | SP bars; drain to zero or first to the goal (§5). **Port first** |
| 1 | CA | the player alone (5.4): win = at the goal with at least rival+0x20 points inside rival+0x18 frames; else lost (FACT, **ported**) |
| 2 | TA | the player alone (5.4): win = at the goal inside rival+0x18 frames (FACT, **ported**) |
| 3 / 4 | FL / LF | **ported** (rules, start, panel 5.3); FL = the player leads, LF = the player follows; gap battle: win at gap ≥ +200 / +100 m, lose at ≤ −100 / −150 m (FACT, FUN_001B1900/1B3E40; gap = own − rival progress) |
| 5, 6, 7 | TAC, CAT, — | not in the first 357 (OPEN) |

## 5. Race rules for kind 0 (FACT unless marked)

Race object FUN_001B1880 = *(0x4C9700); per car 0xA0 bytes at +0x1008; **SP = s32 +0x40** (car0 +0x1048,
car1 +0x10E8). Init FUN_001B3E40, per-frame FUN_001B1900 (active while race-screen byte +0x704 == 6).
Kind 0 sets race flag 2 and per-car flags 0x10 (goal) and 0x80 (contact damage).

**Start SP** 12000 (FUN_001B16F0). Relay second+ race, player only: min(previous final SP + 4000, 12000).

**Gap drain** FUN_001B63F0, per frame; `d` = car+0x18A8 (progress, m):

```
behind = d_other - d_own
if behind > 50:  SP_own -= (int)(mult * clamp((behind-50)/150, 0, 1) * 14 + 2);  SP_own = max(SP_own, 0)
```
`mult` is read from car0's struct for **both** cars (as decompiled; verify).

**mult** (race start, FUN_001B3E40): from the difference of the two cars' float +0x123c (GUESS: power).
The car with the higher value gets the first number:

| abs diff > | 30 | 20 | 10 | 5 | else |
|---|---|---|---|---|---|
| higher / lower | 2.0/1.0 | 1.8/1.2 | 1.7/1.3 | 1.6/1.4 | 1.5/1.5 |

**Contact damage** (per car, when *( *(car+0x15C)+0xE4) is non-null = the last contact record of the frame (for walls this is the FIRST contact in the order in which the port solves them, SEEN in a trace of the LOSS TIME sum); the walls are done after the cars, so a wall
wins over the other car): FUN_001581D0(obj)==0 (no other body = **wall**) → dmg = k1·40; else (**other car**) only if SP > 3000, dmg = k2·10. Then
dmg = max(dmg, dmg·x/1000), x = obj+0x40 = the impulse along the normal without the restitution (FUN_0016E540 wall, FUN_0016E310 car). SP = max(SP−dmg, 0). k1 = k2 = 1.0, except k1 = 0.5 if car0 descriptor byte +0x6A0 bit 1.
Only the wall sets the bit for the trail on the bar.

**End** (order per frame): desc+0xF00 ≠ 0 early rule (SP0 > 9000 and SP1 < 3000 → win; meaning OPEN);
gap drain: SP0 = 0 → lose, else SP1 = 0 → win; then per car: goal (FUN_001B8350, finish segment
race+0x70C/70E) → that car wins; contact: SP = 0 → that car loses. Result is sent as message
FUN_001B8E40(.., 0xB, ..); final SP lands in desc+0xDC8, win flag in desc+0xEC9 (writer GUESS).

**Retire**: a lost battle, see race_pause.md (RETIRE).

### 5.1 HUD (SEEN unless marked; screen px of 640×448, package positions are top-left anchored)

HUD type: FUN_001FFFB0 gives +0x138 = 3; RAM bytes +0x138..0x13E = 3,1,0,2,0,2,2. +0x139 = 1 selects row 1 of
table 0x3D6140 = **19198** (top panel). `+0x138`'s switch is not the pack choice for the course name (§6.4).
In race RAM: 19190, 19191, 19192/19207, 19193, 19198, 19212, 19224, 19272, motion 19077.

| Item | Source | Status for the port |
|---|---|---|
| gauges, speed, gear, boost, TIRE/BRAKE | 19190 groups 1/2/6, parts 37..39 | as ported |
| corner arrow | 19193 | as ported |
| countdown PREPARE / 3,2,1 | 19191, seq 27 | as ported (same look, gp2 4700); START gate is scene geometry (GUESS) |
| car label of TEST RUN (19272) | — | not visible; names of 19198 replace it |
| top panel, SP bars, names, gap, clock | **19198** | new |
| course map with GOAL | code-drawn | new |
| vertical S→G bar | **19190** root parts 40..44 (hidden in the port now) | new |
| CONCLUDE banner | **19212** parts 0,1 | new |

**19198 parts** (frames = picture index):

| Part | What | Position / rule |
|---|---|---|
| 15, 16 (pic29, 30; 320×56) | panel halves with "SP" | (0,16), (320,16) |
| 11 / 12 (pic0, bank 0 / 1) | own SP bar yellow / red trail | anchor x 296, grows leftwards, sx 34, sy 0.5, y 38; sx = 34·SP/12000 (linear GUESS; drains from the outer end SEEN) |
| 13 / 14 | rival SP bar / trail | anchor x 344, grows rightwards, same rule |
| 27, 28 (text) | own name / rival name | (24,48) left; (376,48) width 240, right aligned |
| 7, 8 (frames 1 red, 2 blue) | gap bar end markers | group at (408,24); SEEN centres ≈ x 412 (blue) and 532 (red), only red at gap 0 |
| 9 / 10 (pic28, bank 0 / 1) | gap line red / blue, 56 px | from the own end when behind (SEEN full at 56 m and 118 m; length = min(abs gap/50,1)·56 GUESS) |
| 0..6 | gap number: sign, 3 digits, '.', 1 digit, 'm' | group (544,24), x offsets 0,16,26,36,44,52,60; frames 4..13 = 0..9, 14 '-', 15 '+', 16 '.', 3 'm'; "-56.4m" = rival ahead; start shows "0.000m" (format rule OPEN) |
| 20..26 (group 4) | clock MM'SS"mmm digits | (488,72), x 0,16,40,56,88,104,120; frames 17..26 = 0..9 |
| 17..19 (group 3) | clock separators | (520,72), x 0,40,46; frame 27 |

SP trail (FUN_001DAC50): previous SP hud+0xD8, red length +0xDC, falls 0x2C per frame (0x30 if flag 1).
Distance left per car (hud+0x120) = course length (FUN_001B1880()+4) − car+0x18A8, ≥0.

**Vertical bar** (19190): 44 = track 16×224 at (24,200) with G on top, S below; 42/43 = fill (pic3, sy 12 = full
package height, banks 1/0) growing upward from y≈408; 40, 41 = the two car markers (pic5, pic4). Player marker
red, rival blue; position = progress ratio hud+0x64 (linear GUESS).

**Course map** (code-drawn; its function was not found, **OPEN**): black square x 24..151, y 72..199 with a thin grey
frame; course as a white line ~3 px, rotated so the player's heading is up; player = red triangle near (88,136)
(centre), rival = blue triangle; "GOAL" top right (≈112..148, 75..86) and the player's distance left "1.59 km"
under it. Map scale to be measured from captures.

**Names** in the captures are nickname strings (own left, rival right); their source is OPEN.

### 5.2 End of the race (SEEN, gp3 6230..6480, lost at SP 0)

| Time from the end event (≈ vsync 6276, clock 23.561) | What |
|---|---|
| 0 | clock and SP freeze; car control removed, car brakes itself (brake lamps) 78→0 km/h |
| ≤ 14 | 19212 CONCLUDE banner centred ≈ (320,225), with a dotted frame that then fades (by +54 text only) |
| ≈ 74 | speed 0, banner gone, fade to black starts |
| ≈ 94..200 | black, then the result page fades in (seen complete at +204) |

The same banner is used for a win. Exact banner keys (motion bank 19077) and fade lengths: **OPEN**.

### 5.3 Panel of the gap battles, 19197 (FUN_001F2DE0, flags FUN_001DA700) (FACT; SEEN rk10: top of the screen 44 dB)

| Part | What |
|---|---|
| 0..4 | GOAL DISTANCE: metres left / 1000, five places, the dot moves right as the number grows (FUN_001EE070; frames 0..9, 14 = dot) |
| 28, 17..21 | RIVAL DISTANCE: sign (frame 12 −, 13 +, hidden at 0), own − rival progress in m, same number rule |
| 7..13 | clock, frames 15..24 |

Flashing (bank 0 → 2 → 0 in 25 frames, TOC 19077): sequence 0x19 on 0..4 while less than 500 m are left; 0x1A on 17..21 while the gap is below
5 m (FL) or below −120 m (LF). Both stand still after the end. Start: rival_drive.md 8.

### 5.4 CA and TA battles (kinds 1, 2)

FUN_002715D0 gives the rival's car flag 8 (ghost) and, when table 0x3D71B0 (`{u32 toc, toc_easier}` per rival, 0x15C rows) has an entry, 0x20
and that number: **the rival is a recorded run**, BUILD.TOC 18861..18960, one pair per CA / TA rival (`game/ghost_run.cpp`). FACT, file:
u32 offset h (0xF70 / 0xF90), then a race request; at h the controls: u32 n, n records of 0x84 bytes {u32 channel, 64 values, 64 run lengths},
room for 512. Channels: 0 throttle, 1 brake, 2 handbrake, 3 steering (128 = middle), 4 buttons, 5 unused. At h + 4 + 512 * 0x84 + 12: u32 number of
frames, then 0x70 bytes per 10 frames: 3 floats body origin, 5 * 3 s16 displacement in mm (every 2 frames, the first is 0), 5 * 3 s16 (unknown),
5 quaternions s16 / 32767. The clock of the record says GO at frame 210; it goes on past the goal until the car stands. The port steps the car with the
recorded controls (wheels, revs, lamps) and then puts it on the recorded place; PCSX2_ref follows the record within 1.5 mm.
Drawing (FACT, FUN_0013AE20, SCANMSK 3): shown when `sys+0x21D5C` is on, only on every second row, so the field copy makes it half through;
when a corner of its box is before the near plane its triangles are cut there (SEEN, it stays in sight). Its shadow is drawn on every row. The port takes the mean of the picture with and without the ghost.
Start on the centre line at `E - 3*dir`. Only the player's car has rules (FUN_001B3E40, +0xEE4 = 2): goal, time limit desc+0xED4, CA also the
points desc+0xED8. Order in a frame: time over the limit → lost, clock set to the limit; then the goal (FUN_001B8350).
"Easier" values rival+0x1C / +0x24, and AI speed × 0.8 (0 → 1.0 first), apply to a rival never beaten whose bit in `sys+0xCA0` is set
(the level was failed by losing to them, FUN_00239E70).

Panels (FUN_001F3510, FUN_001F30D0): 19199 = name of the player's car as in 19292 (texts 20..22, icon 26), CLEAR TIME 0..6, PLAYER'S TIME 7..13;
19195 = TOTAL POINT 30..35, CLEAR POINT 0..5 (frames 2..11), REST THE CAP 28, 29, CLEAR TIME 6..12, PLAYER'S TIME 15..21 (frames 13..22).
SEEN (rk2, rk9; start screen 39.2-39.9 dB): both panels, the start and the colours are the same; the ghost starts in the same place as the car, is half through and has its
markers on the map and the bar. Ghost with our car standing: 38.0-39.3 dB (rk2), 36.1-39.3 dB (rk9); a picture while driving beside it was not measured. Counter and words are those of CA ATTACK. The page after the race shows BATTLE TIME for both (GUESS for CA). Seen only in the port: lost by
time; a win was not run.

## 6. After the race

FUN_00210BB0 (race type 1): for each queued race call FUN_0022C2F0(sys, desc); remember the course
(FUN_0031CE60); if a type-5 event is queued, build a conversation and go to screen 0x35 (calls FUN_00239940,
purpose OPEN); else return screen FUN_0031CF00() (GUESS 0x09).

### 6.1 FUN_0022C2F0 order (+0xEE4 = 1 or 2) (FACT)

1. `sys+0xC34` += desc+0xE18; float `sys+0xC84` and car record +0xCC += float desc+0xE1C (GUESS distance).
2. Kind 0: `sys+0xC5C` = running mean of finalSP/12000, count `sys+0xC60`.
3. Class-0 rival: win → FUN_00233A90, loss → FUN_00234A00. Sponsor/story/boss use other functions.
4. Remove the rival from `sys+0x5258` (FUN_0032DB60): after a win (except a mark-1 rival with no earlier win);
   after a loss only for marks 3,4,6,14,15 (and story rivals).

### 6.2 Win, FUN_00233A90, in order

1. Read the stake (before counting the win); remove a queued type-3 event for this rival.
2. Fans: g added to `sys+0xC30` and `sys+0xD6C`. g = 1 if a level bit of `sys+0xC88+4·level` (bits 0,1) is set;
   otherwise a value the decompiler dropped (GUESS FUN_00327DE0()).
3. If status < 3: **RNG** % N == 0 → status 3 and event type 8. N by mark, (margin float > 0) / (else):
   m0,1: 10/40; 2: 15/45; 3: 35/100; 4,5: 20/70,55; 8: 16/50; 9: 50/255; 10,11: 100/400; 12: 120/1000;
   13: 255/300; 14: 75/300; 15: 75/1000; 6,7: 1.
4. History FUN_00352B60(`sys+0x1C`); status at least 2; **wins** s16 `sys+0x49CE+6·id` += 1 (max 999).
5. If level bit 1 clear and `sys+0xC50`+`0xC52` ≥ 10 and their ratio < 0.2 → FUN_00239E70(sys,1,0).
6. Rematch (wins before ≠ 0): CP only: `sys+0xC28`, `+0xC78`, `+0xD70` += stake (cap 999999999). Stop.
7. First win: car → added (FUN_00239310); part → `sys+0xC38`++ and bit in FUN_0035C520(`sys+0x4650`);
   CP as above; second reward id stake[2] ≥ 0 → `sys+0xC3C`++, FUN_003531E0(`sys+0xCE5C`). Each queues event 0.
8. Mark 9 → FUN_0023A1B0 when the rival's level matches; marks 12/11/10 → `sys+0xCD4` |= 4/1/2; queue event 5.

### 6.3 Loss, FUN_00234A00 (FACT)

Fans `sys+0xD6C` −= FUN_00327E50(mark) (≥0); history FUN_003528C0; status ≥ 2; **losses** s16 `sys+0x49CC+6·id` += 1; same
ratio check; the value of the stake is added to `sys+0xC2C`, `+0xC7C` and taken from the CP (≥0). A part or a car at stake is
never lost: its **price** is paid (part FUN_0031F6D0, car cardb+0x2DC). Never-beaten rival of the present level: at 10 losses
(mark 9) or 5 losses (marks 0..5,8,14,15) → FUN_00239E70(sys,0,id).

### 6.3.1 Port (`battle_reward.cpp`)

- Fans by mark 0..15, won FUN_00327F00: 1 1 2 3 5 3 10 40 20 2 30 30 30 30 15 10; lost: 2 2 4 6 6 6 25 50 5 10 100 100 100 100 15 10.
- The odds of 6.2 step 3 depend on desc+0xECC = power of the own car (+0x123c) less that of the rival.
- A member (mark 1) races for the stake of the leader until the leader is beaten; the leader's stake is always CP and a win over a member
  gives none. The first win over a leader (mark 2) takes the whole team out of the parking. CP stakes are halved once the level has failed.
- FUN_00239E70 (level failed): `+0xCD0/1` keep `+0x17/18`, `+0xC10` = 1, bit in `+0xC88+4·level`, a fifth of the fans leave, bit `+0xCA0`.
- FUN_0023A1B0 (mark 9): counters `+0xC48..0xC53` and `+0xCA0..` = 0, `+0x5680` bit 4, bonus 1500/2500/3500 (failed level 3900/6500/9100).
- Checked in the port: loss, rematch, a part (16), a car (65). Not seen: a prize (raw+8), level bonus.
- **Not ported**: `+0xC34` (desc+0xE18), `+0xC08` (230 km/h reached), best values FUN_00352730 / 00352670,
  wear FUN_0032CA30. The events 0 (item won) and 8 (rival became a friend) are not queued: they go straight to the pages of 6.5.

Today's list `sys+0x5254`, weekly stats `+0x58..`/`+0xBC0..`, clock and day advance: none seen in these
functions (OPEN).

### 6.4 Result page and popup (SEEN gp3 6480..7450, gp4)

Packages: common header (day/night, days, CP), course-name pack, **19225**, **19226**, popup **19224**.

| Element | Source / position |
|---|---|
| course name (箱根 / HAKONE), upper left | pack by race+4 (FUN_001FBA40 switch), table below |
| battle name bar "SP BATTLE" | 19225 group 0 at (24,192); text part 10 at (196,197) w 256 |
| direction / weather / time cells | 19225 group 1 at (24,216); texts 11,12,13 at (52/252/436, 221) w 160 |
| banner | 19225 part 14 at (176,268) 400×40; frame 4 YOU WIN!! (red), 3 YOU LOSE…; also 0 RANKING, 1 OUT OF RANK, 2 RETIRE, 9 FAILURE, 10 SUCCESS |
| "BATTLE TIME" + final clock | 19226 (one label/value bar, y ≈ 296..316) |
| popup | 19224: help strip group 0 at y 240, three 64×64 icons parts 2..4 (CONTINUE, replay, save replay) at x 248/320/392, y 312; frames parts 5..7, highlight 8..10; label text 11 at (192,249) |

Course-name pack (race+4 id → TOC): 0:19251 1:19249 2:19256 3:19254 4:19252 5:19258 6:19257 8:19268 9:19250 10:19253
11:19259 12:19255 13:19261 14:19262 15:19263 16:19264 17:19267 18:19265 19:19266 20:19260 (table 0x3BF368, read completely).

Flow: page waits for OK → popup (label "CONTINUE", help "次のフェイズに進みます", cursor on CONTINUE) → OK → black →
parking area page (≈ 300 vsync later). CANCEL is shown in the help bar (closes the popup, GUESS).

Writes: the result page still shows the **old** CP (963,498,000); the parking page shows −2,000 after a loss and
+2,000 after a win (rival card "2,000CP"). So §6.1–6.3 run after CONTINUE (FUN_00210BB0), as read.
A beaten rival is gone from the area; an area with no rival shows only the backdrop, OK greyed (gp4 6950).

**OPEN** for the page: screen/state ids, sequence ids and lengths, cues, message ids of the three cells.

### 6.5 Pages after a won race (states 0x12..0x15, 0x19, 0x1A; FACT + SEEN, port: `battle_notice.cpp`)

Queue order: car or part, prize, then the friend; each page ends with OK (fade 40 labels), about 100 black labels, the next page or the
map of the parking area. A rematch and a loss show nothing. The first page comes 167 labels after OK on CONTINUE (loading: 166..189 seen).

| Item | State | Drawn |
| --- | --- | --- |
| part | 0x12 | 19502 backdrop (seq 0x18D), box 19306 (seq 8), part name with the value in colour 4 + msg 0xF20 |
| car | 0x14, OK → 0x15 | 19502, name 19448 (0x2C), 3D car on the turntable with room picture 4, stats block with the **catalogue** power and torque (FUN_00225730), after 20 labels; OK opens the box with msg 0xF1F {maker, 0x16+model, 0x142+model} and lights CANCEL |
| prize | 0x13 | 19502, 19504 (0x18F): title part 12 under the 3D prize, plates and texts 0 (0xF1B {5, 4, n+1}), 1 (0x9C6+n) over it |
| friend | 0x19 / 0x1A | 19502, box 19730 (0x39F), text part 0x12 msg 0xE9B {4, 0x6C0+id, 0, 0x43F+id}, lines from the left edge |

Against PCSX2_ref: part 46..50 dB, prize 40..47, car 38..51, friend 44..48 (rivals 94, 13, 65; the win was forced in the reference).

### 6.6 Films (screen 0x35)

Screen 0x35 plays PSS films from a 2-entry ring at 0x4FEBD8 (0x30 bytes: count, position, film numbers). Film numbers: 3 + course = `03_CRS`,
0xE + course = `04_CLA`, 0x15 + level = `05_IM`, 0x19 + course = `06_BOS`, 0x24.. = `07_BED01`, `02`, `03`, 0x27 / 0x28 = `08_STF01` / `02` (FACT).
START skips one film. There is no other kind of "conversation" screen.

| When | Films | Then |
| --- | --- | --- |
| OK on a course 0..10 for the first time (bit of `sys+0x49C8`) | `MV0/03_CRS{c+1}` | GO PASS menu, cursor on ENTER PARKING |
| Battle against mark 9..12 without a win or a loss before (FUN_00327940, `+0x34` = 1) | `MV1/06_BOS{c+1}` | race |
| First win over mark 9 (event 5, FUN_00210BB0) | `MV0/04_CLA{c+1}`; if the level of the course is the current one also `MV1/05_IM{level}` | the time goes on (FUN_00239940), day HOME (0x0C) |
| First win over mark 10 / 11 / 12 | `07_BED01`, `08_STF01` / `07_BED03`, `08_STF01` / `07_BED02`, `08_STF02` | the same |

No notice pages (6.5) come between the race and the films. Ported: `film_player.*` (also the NEW GAME film), `GarageScene::film_done`.
Compared with PCSX2_ref for course 0 and rival 12 (films 41 to 72 dB, fade-out 48, HOME after it 42 to 50); the course film behind the menu
after the visit film starts a little differently (30 to 32 dB for some frames). Films of mark 10..12 and `05_IM` were not run. The mark 2 value
of `+0x34` (marks 3, 4, 7, 13..15) and 3 (relay) have another meaning: OPEN.

## 7. Parking area and GO PASS pages as captured

Layout only; part indices, message ids, sequences were **not** dumped (see §9).

| Page | What is on screen (640×448) |
|---|---|
| GO PASS course (gp1 2700) | left: course name with ◀ ▶, LENGTH, HEIGHT, Japan map with a marker at the course; right: film of the course in a curved frame, sponsor/event logo lower right; help bar "choose a course" |
| GO PASS menu (2900) | same page, "GO PASS" title, item label bar, 4 icons (night: the unavailable one greyed) |
| parking state 0 (3300) | left: course name, LENGTH, HEIGHT, colour legend TEAM, HI GAMBLER, SUPPORTER, MEDALIST, TRICKER, SLASHER, ???; right: letters A..E (cursor = yellow disc) over a plan with numbered pins |
| parking state 1/2 (gp3 7850) | 3D rival car on a night parking backdrop; top right "HAKONE PA" and rival card (kind badge "SP BATTLE", names, stake, CONQUEST tag), "▲R1 RIVAL DATA"; bottom L2 NEXT AREA A..E R2 |
| loading (gp1 3500) | ring of circles and GENKI / KAIDO logo in place of the car while it loads |
| state 3 talk (3700) | white silhouette in front of the car, speech balloon |
| state 6 (3900) | "GO BATTLE" label bar and 3 icons under the card; help "start the battle" |
| question (4100) | centred dialog, YES / NO, cursor on NO |

19275 / 19276 (loaded during the race) are car information cards, probably R1 RIVAL DATA (GUESS).
Car camera and turntable, pin colours and order, silhouette choice, talk-message lookup, CONQUEST rule,
map-marker positions: **OPEN**.

## 8. Left out

Sponsor, story, boss, team-relay and day category races; kinds 1..8 beyond §4; PRACTICE / free-run CA
wandering; tyre exchange detail; COURSE INFO; result page layout and messages.

## 9. OPEN and how to close it

| Item | Way |
|---|---|
| parts, messages, sequences of 0x0B and 9 (states 0,1,3,6,0xF) | read redraw 277480 / 26FE40 and state-enter 2769A0 / 26EE30; pk.py on the packages of §1, §2 |
| rival car backdrop, camera, turntable; talk lookup; silhouette; pins; CONQUEST | read screen 9 build 2703F0, update 2684B0 |
| result page states, sequences, cues | find the code that loads 19225/19226 |
| course map drawing, gap number format, names | find the HUD draw that uses 19198 parts |
| drain rate, contact k1/k2 kinds, shared multiplier | RAM dumps during a run with a gap and after a wall hit |

Saving must not be triggered during captures.

## 10. TIRE EXCHANGE (states 6, 7, 8), compared with PCSX2_ref

| State | Drawing |
|---|---|
| 6 rows | 19389 stays with title and label lifted by 16 (sequence 0x303 with the exit of the menu, 0x304 on the way back, 10 frames); 19670: white plates 0x2FE in (18) / 0x2FF out (14), texts 0x31B..0x31D, yellow plates 12..14 blink; none once a row is chosen |
| 7 list | 19671 (0x300, loop 0x301), 19580 (0x20C, texts and light from frame 30, thumb from the start, light and arrows count from there), 19672 (0x302): types 0x9BD + type, level in blue, from frame 60 |
| 8 notice | 19306 (0x8): 0xE87 (side), part name, 0xE88; light and arrows of the list go on under it |

Rows → list and OK → menu are fades inside the screen (40 out, 20 in; the label of the menu is there at once). The row is kept between
visits, the list starts on its first entry. The change is written when state 8 is left, in memory only.
Capture te1, 124 frames, without the film: 45 dB or more except single frames whose lines come from the neighbouring field (33-44).
