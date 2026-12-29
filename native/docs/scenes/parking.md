# GO PASS (screen 0x0B, states 0/1) and the parking area (screen 9): layout spec

Companion of `go_pass.md` (flow, rules) and `ui_engine.md` (packages, parts, sequences). From static reading of the code,
TOC package dumps and `PCSX2_ref` captures. Marks: FACT (code or data), GUESS, OPEN.

Conventions: `19524#85` = part 85 of TOC package 19524. xy = the part's xy in the package (child = group xy + own xy); the
sprite anchor of the part applies on top (`ui_engine.md`). Parts of a package draw in reverse index order. `show/hide` = the
game's part visibility. Sequence lengths are in frames. `scr+X` = screen object field, `sys+X` = profile block.

## 1. Screen 9: overview

vtable 0x3E2400: build 2703F0, redraw 26FE40 (jump table 0x3d9e00), update 2684B0, state-enter 26EE30, in-poll 26E580,
out-poll 26DEB0, OK 266CB0, CANCEL 266B50.

| Field | Meaning |
|---|---|
| +0x1dc / +0x1df / +0x1e0 | course / area 0..4 (A..E) / slot 0..5 |
| +0x1e1 / +0x1e3 | submenu cursor / shift-assist answer (1 = assist) |
| +0x208 / +0x20c / +0x210 | weather / night (`sys+0xd14`) / environment group |

Environment group by course: {0,1}→0, {2,3,4,10}→1, {5,6,7}→2, {8,9,16}→3, others→4; group 5 also exists (§4).

Entry (ctor 271F70): state 0, area 0, slot 0. From screen 0x2b: area/slot restored, state 1. From screen 4: state, area, slot
restored, submenu cursor 2. From a race: area restored, may enter the result states 0x12..0x1d (not covered). From 0x0B the
parked rivals are rebuilt first (22EFF0, `go_pass.md`).

Redraw by state: 0 → map (§2). 1, 2, 3, 6, 0xF (also 4, 0xB) → card view 26AE20 (§3).

## 2. State 0: area map

Draw: 19543, 19524, 19525, help bar msg 0xE8E.

**19543** (frame): bubbles #8 (4 × 48x48 a .2, group (0,312)), #9 16x288 at (8,80) a .6, #10 464x160 at (0,256) a .6, #11 group
(0,224) = three 320-wide strips a .5 (scrolling), shape #12.

**19525** (course): #0 176x112 at (56,88) course name, frame = course+0x13. #1 160x32 at (64,200), frame = course
(length/height picture, GUESS from the picture content of the same frame on 0x0B).

**19524** (map):

| Part | What |
|---|---|
| #0..4 | area letters A..E, 48x48, group (304,112), x = 0,56,112,168,224 |
| #5..64 | pins and marks, group (256,208), see below |
| #75..79 | highlight of the chosen area, 368x144, at (256,208); menu cursor shows one |
| #80,81,83,84 | plan pictures, 368x144, at (256,208) |
| #85 | text at (312,352), msg 0xE8D, arg = number of unbeaten class-0 rivals; only if > 0 |
| #86, #89 | 288x64 at (296,104), letter-row art |
| #87 | legend 112x112 at (120,256) |

Menus: letters = group #88, 5 items; area highlight = group #82, 5 items, sequence 0x1b6; both cursor = area.

**Pins.** For area a = 0..4 and screen column s = 0..5: pin body = #(0xB+12a+s) (32x48), mark = #(5+12a+s) (32x32).
Rival id = `sys+0x5258 + a*0x18 + 4*r`, r = 5−s for a = 0,2,4 and r = s for a = 1,3. Empty slot (32DC90) → both hidden.

| Area | mark group | pin group | pin offsets s=0..5 | mark offsets |
|---|---|---|---|---|
| A | (24,28) | (24,28) | (0,0) step (20,8) | (-14,4) step (20,8) |
| B | (92,16) | (90,16) | step (20,8) | as A |
| C | (108,0) | (108,0) | step (20,6), last (100,32) | (-14,4),(6,10),(26,16),(46,22),(66,28),(86,36) |
| D | (172,-4) | (172,-4) | step (20,6), last (100,30) | as C, last (86,34) |
| E | (184,96) | (184,96) | (0,0) step (22,-10) | (-12,4) step (22,-10) |

Group xy are relative to (256,208). Colour: pin CLUT bank (property 0x17) and frame; mark frame (default 0x14).

| Rival | Pin / mark |
|---|---|
| class 0, wins (s16 `sys+0x49ce+6*id`) = 0 | bank 0, mark hidden (exception: mark 2 shows frame 0x16) |
| class 0, wins ≥ 1 | pin bank 1, mark shown ("conquered") |
| class 1, 2, 3 (sponsor, story, boss) | pin frame 7, mark shown |

Class-0 pin frame by rival mark byte (+0x17D): 0 or other → 0; 1 → 1 while the team leader is unbeaten, else 0; 2 → 1 while
own wins = 0, else 0; 3 → 5; 4 → 4; 5 → 2; 6, 7, 0xA..0xF → 7; 8 → 3; 9 → 6. Marks 3, 6, 7, 9..0xF use mark frame 0x15.

**Sequences.** 1b3 (19543 entry, 60): frame parts fade/slide, #11 x −320→0 in 40. 1b4 (loop, 140): four dots cross x −24→664.
1b5 (19524 entry, 60): map fades in 20..60. 1b6 (menu blink, 60): a 1→.3→1. 1b7 (19525 entry, 20): fade.
In-poll waits slot 0 of 19543, 19524, 19525 (only 19524, 19525 when coming back from states 1/2). Out-poll waits the menus.

**Input.** OK → cursor = first occupied slot, 3D arguments 1,2,3 sent, state 1. CANCEL → screen 0x0B.

## 3. Card view (states 1, 2, 3, 6, 0xF)

Order of 26AE20 (inner function 268DF0 first):
1. (sponsor) 19528; (team, mark 1/2) 19531 then 19530; then the card 19526;
2. state 3 only: talk 19445 (drawn above the card);
3. 19536 (mark banner), 19527 (area bar), state 6: 19532 (submenu);
4. help bar: none in states 1/2/3; 0xE92+cursor in state 6.

States 1 and 2 are the same page; L2/R2 toggles between them (re-runs the entry).

### 3.1 Area bar, 19527

| Part | xy, size | Note |
|---|---|---|
| #5 | (472,48) 144x16 | "xxx PA", frame = course+4 |
| #6 | (124,384) 176x32 a .8 | backing |
| #7 / #8 | (24,392) / (296,394) 128x16 | "L2 / R2 NEXT AREA" |
| #9 | (136,388), 5 × 24x24, x step 32 | A..E, menu cursor = area |

#6..8 shown only in states 1/2. L2 (pad 0x400) / R2 (0x2000): area ∓1, wraps 0..4; slot = first occupied; camera jumps (§4).
Left/right moves one slot inside the area, empty ones too, and stops at both ends (SEEN pe4, pe5). At an empty slot there is no card,
no banner and no R1 line, OK is grey, OK and R1 do nothing. An area without a rival opens at the slot kept from before. The cars are
read again when the rivals of the area have changed (a beaten rival leaves).

### 3.2 Card, 19526

Two copies (A = group #22 art + #10 texts; B = #23 + #11) alternate: the card menu (object +0x4c, 6 items, slide sequences
0x1b9 / 0x1ba, 16 frames) animates the change of slot. Entry 0x1b8 (20 frames fade). Copy A positions:

| Part (copy B = +5) | xy | What |
|---|---|---|
| #16 (#21) | (472,108), 304x104, centred anchor | body |
| #12 (#17) | (344,64) 96x32 | sponsor tag (class 1 only) |
| #13 (#18) | (512,136) 112x16 | "CONQUEST!" |
| #14 (#19) | (336,68) 40x40 | battle kind badge |
| #15 (#20) | (368,64) 64x40 a .6 | "BATTLE" |
| #2 (#7) | (504,70), width 96, right aligned | name, msg id+0x43F |
| #3 (#8) | (408,92), width 192, right aligned | nickname, msg id+0x6C0 |
| #4 (#9) | (344,116), width 256 | stake |
| #0 / #1 | (344,92) / (408,93) | sponsor only: msg 0xF22 and its number |
| #24 | (336,152) 136x16 | "R1 RIVAL DATA": states 1/2, class 0 with a rival |

Badge frame by battle kind (rival +0x30) 0..7: 8, 4, 9, 6, 7, 10, 5, 0xB.

| Class | Card content |
|---|---|
| 0 normal, wins ≥ 1 | CONQUEST shown, stake = CP amount (rival +4) |
| 0 normal, wins = 0 | CONQUEST hidden, stake = prize (234E90 type: 1 part name via msg 0x401; 2/3 car name; 4/5 CP) |
| 1 sponsor | tag shown, sponsor name (319FD0), #0, #1 |
| 2 story | badge frame 7, name/nickname as class 0, stake = part name |
| 3 boss | name msg 0x408, or 0x409 with number (n − n/0x15)+1, max 9999; 19536 frame 9/10 |

**19536**, one 352x48 at (24,336): class 0 with mark, frame by mark 2..0xF = 0xD, 0, 8, 0xC, 9, 10, 0xB, 1, 5, 6, 7, 4, 3, 2.
Marks 0, 1: hidden. Entry 0x1c1 (15 frames).

**Team** (mark 1 or 2, only while the leader is unbeaten): 19531 80x80 at (336,200), frame = team id (rival +0x174); 19530:
member names msg member+0x43F (rows at (504,208) step 24), a beaten tag per member with wins ≠ 0, title msg team+0x8F9 at
(376,172). Sequences 19531: 0x1c1/0x1c2; 19530: 0x1bf/0x1c0.

**Sponsor** logo 19528 120x32 at (344,116), frame = sponsor index; sequences 0x1bb (25, in), 0x1bc (2, out).

Hover effects (FACT): class 0 raises the rival's status byte `sys+0x49d0+6*id` to 2; sponsor sets its bit at `sys+0xce4c`;
boss sets `sys+0x5840` = 1. R1 (pad 0x1000) → state 4, rival data page (19529; class 0 only; layout not covered).

In-poll of state 1 (from 0) waits slot 0 of 19526, 19530, 19531. Input then opens.

OK in states 1/2: class 0, 2, 3 → state 3. Sponsor → screen 0x2b while < 16 sponsors are beaten (`sys+0xce54` bits), else
state 5 (message 0xE99).

### 3.3 Talk (state 3), 19445

| Part | xy | What |
|---|---|---|
| #2 | (24,88) 288x328 a .7 | silhouette, frame = rival byte +0x17C + 1; boss: (value % 0xB)+1 |
| #1 | (176,224) 448x136 a .8 | balloon |
| #0 | (196,276), box 396x66 | text |

Message: class 0 with wins = 0 → 0x1683+id; wins ≥ 1 → 0x17EB+id. Boss: 0x407 (as dumped, a placeholder string).
Sponsor: chosen by 268B20 from the sponsor result (bases near 0x27E1 / 0x2825, OPEN). No separate "lost" line in this state.

Sequences 0x12f (in, 30: balloon scales up in 10..20, silhouette fades to .7), 0x130 (out, 20). In-poll waits 19445.
OK → state 6.

The talk stays visible in states 3, 6 and 0xF (captures gp1); it is not drawn in states 1/2.

### 3.4 Submenu (state 6), 19532

| Part | xy | What |
|---|---|---|
| #12 | (328,160): caps 32x32, #1 sx 8.8, a .8 | label bar |
| #11 | (416,169), width 192 | label msg 0xE8F+cursor |
| #13 | (400,200), 3 × 64x64, x step 72 | icons: battle, profile, course info |
| #14 / #15 | 80x80, x step 72; shadows offset (32,32) | cursor highlight / shadow |

Menu: group #14, 3 items. Disabled icons drawn at .3. Help msg 0xE92+cursor. Sequences 0x1c3 (25), 0x1c4 (17, out).
Enable mask: battle and course info = 5, plus profile (2) for class 0. Class 0 with mark 1 whose leader is unbeaten: mask 6
and cursor on profile; otherwise cursor 0. Cursor 2 → screen 4 (course info). 1 → state 0xB (profile, 19533, not covered).

Battle (cursor 0), in order: unbeaten team member behind an unbeaten leader → state 3; stake > CP (`sys+0xd70`) → message
state 8 (dialog 19306 + number); part stake → 35C540 check, confirm state 0xD; car stake → 9 if `sys+0x3878` equals
s16 `sys+0xe44` else confirm 0xC → 0xE; CP stake → state 0xF. Confirm states set the YES/NO byte +0x1e8.

### 3.5 Shift assist (states 0xF, 0x10, 0x11)

Dialog 19307 over the card view: #35 text box (56,144) 528x96 msg 0x343; #36 YES/NO at (256,253) and (256,285) (msg 0x2C7,
0x2C8). Open sequence 0xa, close 0xb: the same popup as TEST RUN.

* Cursor row = 1 − (scr+0x1e3); 0 = YES. Default is NO unless `sys+0x21D40` = 1 (OPTION "MISSION" AT).
* Asked before every battle. Options are masked by 31CCD0 on the player's car: if car data +0x1A0 > 0, only YES can be
  chosen; otherwise both (FACT of the test; GUESS that the field marks an automatic-only car).
* 0xF comes after CP or part stakes (states 6, 0xD), 0x10 after a car stake (0xE); 0x11 GUESS: the remaining paths.
* OK: 31CEC0(area), race description by class (271E30 → normal 2715D0, boss 2704C0, story 270B70, sponsor 2711F0); the
  answer goes into the player's car option in that description. Then screen 0x35 or 0x34 (`go_pass.md`).

CANCEL (266B50): states 0xD/0xE set the answer to "no"; 0x12..0x1d ignore it; otherwise pop the state history (stack at
scr+0x3c, depth +0xbc). CANCEL while the state is 0 leaves for screen 0x0B.

## 4. Parking 3D (not a turntable)

Screen manager background type 3 (vtable 0x3E3180), used by screen 9 in all ordinary states. **All cars of the area stand at
once at fixed places; changing the rival moves the camera.** Nothing rotates. Changing area reloads; until environment and
cars are ready the loading ring is drawn (20A910, the same ring as elsewhere), then 3675C0 draws the scene.

Commands sent by the screen (20F230; handled by 364B40): 1 group, 2 night, 3 weather, 4 area, 6..11 car record of slot 0..5
(0 = empty), 0xD camera to slot (animated), 0xE camera to slot (jump).

**Environment pack**: TOC = 18735 + group*20 + night*10 + min(weather,1)*5 + area (groups 0..3); group 4: 18735+80+area;
group 5: 18735+85. A group of 7 sub-entries:

| # | Content |
|---|---|
| 0 | model (magic "0IVX") |
| 1 | TIM2 textures |
| 2 | lamp list, 32 bytes each (empty by day); up to 3 nearest within 30 m light each car (35FA00) |
| 3 | 6864 bytes, OPEN |
| 4 | 6 cameras, 32 bytes: eye xyz, target xyz, two lens floats (50, 41.421) |
| 5 | 64 bytes: light direction + 3 colours (OPEN: exact use) |
| 6 | 6 car places, 24 bytes: position xyz, colour multiplier rgb |

The environment is a model, not a picture. Check values (18735): car places x step 3.08 from (−0.008, 0.02, −0.017);
eyes x 0.49 → 13.08 (y 1.55, z 6.59); multiplier 1,1,1 by day, about (.25,.255,.246) at night (18745). Group 4 differs.

* Car: the normal car model, yaw −π/2 (GUESS: about the vertical axis), translated to its place.
* Camera: index = slot. fov in degrees = 57.29578 * 122E20(f6, f7) (f6 = 50, f7 = 41.421; 122E20 GUESS atan2, giving
  50.36°; verify against a capture), passed to 155580 with eye and target. Slot change: 10-frame interpolation, mode 5 (curve OPEN). Area change and
  first view: jump.
* Lighting table by pointer at 0x3ca880, index 35F910: group*12 + night*6 + weather (groups 0..3), 0x30 group 4, 0x31
  group 5; per area 13 words: two ints (post effect, GUESS), flag, light direction xyz, four floats, three RGB colours.
  Weather 4 adds rain sound; weather 3 disables an effect (OPEN). Car draw setup 3641F0 uses env values .5/.9 when night = 0
  and weather = 0, else .7/1.0.

## 5. Screen 0x0B (GO PASS), states 0 and 1

ctor 277800, redraw 277480, update 2796C0, state-enter 2769A0, in-poll 276420, out-poll 275FC0, OK 278290, CANCEL 2780D0.
Fields: +0x1f0 course, +0x1f1 submenu cursor, +0x1f4 night (0/1), +0x1f8 enabled icons.

The film is drawn first (20EEC0(course, night), background type 1), then:

| State | Draw order | Help bar |
|---|---|---|
| 0 course select | 19387, 19388, 19386 | 0xE7E |
| 1 submenu | 19387, 19386, 19389 | 0xE83+cursor |

### 5.1 State 0

**19386** (names). Part pairs are old/new copies (the second at x+176 or +248, alpha 0):

| Parts | xy | Frame |
|---|---|---|
| #2 / #3 176x112 | (56,88) | course+0x13 (name) |
| #4 / #5 160x32 | (64,200) | course (length and height: a picture, no text) |
| #6 / #7 248x112 | (392,272) | course+0x28 (sign plate) |
| #8 (#0,#1) 32x32 | (40,136), (248,136) | left/right arrows |

First copy takes the card menu's previous course, second the cursor. A change runs 0x92 (right) / 0x93 (left), 11 frames.
Arrows #8 are hidden while the page is entering, leaving or sliding; idle they blink with 0x2b (slot 2, loop, 120:
a 1 → .2 → 1).

**19388** (map). Map picture = group #22, 256x176 at (40,216), two layers a .5 and .2 (offset (2,3)), always drawn. Marker =
part #course (0..18), 32x32, inside group #21 at (40,216); only the current course is shown, none while moving. Position =
(40,216) + the part xy (from the package; 19 entries, e.g. course 0 → (184,352)). Pulse 0x98 (loop, 60: scale 0→3 in 30
frames while fading), restarted on each change.

**19387** (frame, drawn over the film): #8 bubbles, #9 240x304 at (288,128), #10 80x16 sy 8 at (288,0), #11 16x288 at
(8,80), #12 plate 464x160 a .6 at (0,256), #13 three strips a .5 at (0,224), shapes #14..16. In 0x94 shape #15 fades 1 → 0
in frames 40..60 (GUESS: the cover that reveals the film).

Entry: 19387 0x94 (60, in) and 0x95 (140, loop); 19386 0x90 (70, in; 0x91, 20, is the fade out); 19388 0x96 (50, in),
0x98 (loop); 0x97 (20) is its fade out. 19387 entry is not
replayed when coming back from state 1. Left/right: `go_pass.md`, screen 0x0B (course selector over the unlocked bits, wrapping).

OK: if course < 11 and it was not visited (bit course of `sys+0x49c8`), set the bit, queue a type-0x17 event and go to
screen 0x35 (intro, value 0xb); else state 1. CANCEL: previous screen.

### 5.2 State 1

**19389**: #15 "GO PASS" 192x32 at (32,240) a .8; #16 label bar at (0,272) (caps + #1 sx 7.5, a .8); #14 label text at
(32,281), msg 0xE7F+cursor; #17 four 64x64 icons at (32+72i, 312); #18 highlights / #19 shadows 80x80. Menu: group #18.
Sequences 0x99 (42, in), 0x9b (17, out). 0x303 (slot 3) moves label text, GO PASS picture and label bar up 16 px in 10
frames, 0x304 (slot 4) back down (GUESS: to and from state 6). State 3 jumps 0x94 / 0x9b to their end (222680, GUESS).

| Cursor | OK (278290) | Enabled |
|---|---|---|
| 0 | state 2, or state 4 if 353110 ≠ 0 (state 2's OK then stores the course and goes to screen 2) | course < 11 and day |
| 1 | store course (31CE60), screen 9 ("ENTER PARKING") | always |
| 2 | state 3 (its OK goes to screen 0x1A) | always |
| 3 | store course, state 6 | player car record byte +0xC4 = 0 |

Disabled icons .3. `go_pass.md` names the states.

**Input opens** (in-poll 276420; instance order inferred from the lookup order, GUESS): state 0 waits slot 0 of 19386, on a
fresh entry also 19387 and 19388. State 1: fresh entry waits slot 0 of 19387, 19388, 19386, 19389; back from state 6 waits
19389 slots 0 and 4; otherwise 19389 slot 0. Out (275FC0): state 1 waits 19389 slots 1 and 3 (GUESS). Cues: `go_pass.md`.

### 5.3 Film

* Night flag +0x1f4 selects day/night. Course → film index (20EEC0): 0..10 → 0,4,2,1,9,7,8,6,10,3,5; 11..16 unchanged;
  17↔18 swapped; others → 2.
* It occupies the right side, about x 352..640 from y 48 down under the help bar: 288x400, GUESS the TEST RUN films
  `MOV/MV2/<name>_D/_N.PSS`. The map markers of courses 0, 1, 8, 9, 10 sit where `kNames[course]` of `course_preview.h`
  says (GUESS: so the port indexes `kNames` by course id and must not apply the remap above, which is the game's own
  film-index space). Check against a capture.

## 6. Reuse in the port

| Need | Existing code | Reuse |
|---|---|---|
| 19386 names, arrows; 19388 map; sequences 0x90..0x98; popup 19307 | `scenes/test_run_art.{h,cpp}` | as is in logic (same packages and ids); factor the draw out. 19387 frame and 19389 submenu are new |
| Film | `scenes/course_preview.h` (`CoursePreview`, `_D`/`_N`, 288x400, 30 fps, threaded) | decoder loop as is; `update()` is tied to the TEST RUN view, needs a small interface for (course, night, position) |
| Shift-assist question | `test_run_art.cpp` (msg 0x343, YES/NO), `test_run_state.cpp` | popup as is; default and mask per §3.5 |
| Rival records, wins, status | `scenes/rival_info.{h,cpp}` `RivalTable` | as is |
| Loading ring | `car_select_art.h` | as is |
| Environment model ("0IVX") | the tag is described in `FORMATS.md` §10 (cars, rooms) | check that loader first |
| Car model loading and draw | `garage3d.{h,cpp}`, `garage_scene.cpp` | car draw reusable; six cars at once is new |
| Turntable, garage camera | `rival_info`, `garage_scene` | **not** used by screen 9 |
| Course info (submenu item 3) | `scenes/course_info.{h,cpp}` | as is |

New: the environment pack loader (OPEN how much of the "0IVX" reader carries over), fixed cameras
with 10-frame moves, lamp lights, and the pin map.

## 7. OPEN

* 19529 (rival data, state 4), 19533 (profile, 0xB), result states 0x12..0x1d, boss/story/sponsor variants in detail.
* Environment sub-entries 3 and 5, weather effects, camera curve, exact fov.
* Slot left/right rule on screen 9; cue ids follow `go_pass.md`
  (0 OK, 2 cancel, 3 move, 4 refused).
* Pixel check: positions come from package data and were only spot-checked against gp1 captures.

## 6. Native state

Files `parking_state`, `parking_art` (2D and `Parking3D`), hosted by `garage_scene`; HOME by night -> GO PASS -> parking -> battle -> result ->
parking works. Results (CP, wins, SP mean, parked list) change in memory only. Other stakes, rival data, profile, CATEGORY RACE,
PRACTICE: practice.md. TIRE EXCHANGE: go_pass.md 10.

- Items in packages 19389, 19532 and 19221 come as icons, yellow plates (cursor only), shadows, e.g. 19532: 2..4, 5..7, 8..10.
- 19387: the film lies between shape 16 (ground) and shape 15 (cover that fades).
- Camera: field of view from top to bottom = atan2(f7, f6) = 39.64 degrees (SEEN: lamp post and car of a capture fall on the same pixels).
  The order of the arguments in section 4 is the other way round.
- Car: yaw +pi/2 in the matrices of the port (front to the camera), its place is on the ground, so the body is lifted by its ride height.
- **Scene table 0x3CA880** (index as in section 4, 0x150 bytes per scene; FACT, 0x364500, 0x363FE0, 0x35EF30): 5 areas of 0x34 bytes {darkening of the
  reflection map / 128, second value for view 3, flag, direction to the light xyz, four floats, colours: ambient, light, light from above}; +0x104 exponent
  and +0x108 strength of the glare in the map; +0x10C three records of 0x14 bytes {draw distance, background, fog colour, fog near, fog far} for the main view, the
  reflection map and another view. The cars take their light from it, darkened by the place. Sub-entry 5 of the pack is not used by the port (use OPEN).
- Byte 3 of the header word +0x08 of a part: bit 0 = main view, bit 3 = reflection map. The sky dome (0x08......) is only in the map. Shadows on the
  ground: ALPHA 0x42 (Cd - Cs As). Trees: TEST GREATER 0x40 or GEQUAL 0x40, raw alpha of the picture.
- Sub-entry 2: street lamps as in the class packages of a course (race_courses.md): glow picture, and shadows of the cars away from the three nearest.
- Light of the headlights on the ground (FUN_001833C4), for every parked car: mesh 5 of TOC 18 with picture 4, flat on the ground, 20 m x 12 m x the reach
  of the lamps (0x3D42C0: 0.7 .. 1.0 by level), from 2 m ahead of the body origin, colour 0.3, alpha 0.4, added. It is not the beam of a race (TOC 2867).
- Headlight glow (FUN_00182BE0): mesh and picture 0..3 of TOC 18 by the HEAD LIGHT level (record +0x3D), palette 0 for level 0, else its
  colour (+0x3E) + 1 (FUN_003617C0). Its size also
  follows the focal length (FUN_00180420).
- Reflection map: as in a race (race_start.md 28), mirrored, darkened, then the glare half sphere added: one spot for the light of the scene and
  one for the light from above, both x (1 - ambient). The lights of the cars are x (place - ambient), not below 0 (FACT, RAM of PCSX2_ref).
  The glass never closes with the distance, seats are seen through it. Only the headlights are on, not the tail lamps; the small front lamps
  (record +0x3F) are left out by FUN_003617C0.
- Parking area at night against PCSX2_ref (pe6, frames 3690 .. 5110, whole screen, both rows): 36.7 to 38.4 dB. Rims are a few levels too bright. D3D12 = Vulkan.
- The submenu is gone under the shift-assist question (SEEN); its leave animation starts with the question (GUESS).
- Against PCSX2_ref: submenu 35.3 dB, shift-assist question 37.7 dB, rival card 35.7 dB (whole screen). D3D12 = Vulkan.
- Texture coordinates count in the size of TEX0 (TW, TH), which can be larger than the picture: CLAMP repeats the region ((v & mask) | place). The port
  fills the whole sheet with the picture (`tile_picture`). FACT (benches and painted lines were stretched before).

## Rival data (state 4, R1) and rival profile (state 0xB)

Implemented in `ParkingArt::rival_sheet`; compared with PCSX2_ref: profile 38.37 dB, rival data 36.83 dB.

- 19529 rival data: motions 0x1BD in / 0x1BE out; 19533 profile: 0x1C5 in / 0x1C6 out.
- The rows and messages are those of RIVAL INFORMATION (`InfoArt::profile`); the heading of 19529 is 0x333 + hillclimb, its first label 0xE42.
- In 19529 the wins and losses take one place less than in 19533 and the slash is white (measured; the message was not found).
- 19533: the words of the balloon are not drawn; UP/DOWN move the text one line, four lines show. Part 44 (emblem) is hidden for a rival without a team (GUESS).
- COURSE DATA (submenu item 2) opens screen 4 (FUN_0024A640) with previous screen 9: the map page of COURSE INFORMATION for the race
  against this rival. **FACT**
  - Battle kind (record +0x30) 1 or 6: CA map page, others: SECTION map page. Start and goal: record +0x2C / +0x2E; start <= goal is HILLCLIMB.
  - LEFT / RIGHT go through FULL and the sections between start and goal (courses 11..: FULL only, refused sound). L1 / R1 do nothing.
    Parts 23, 24 of 19625 are hidden and only the plate of the page (21 or 22) is there.
  - OK and CANCEL both leave, with the 40-frame fade, back to the submenu with the cursor on item 2. CANCEL there goes straight to the card
    (submenu and talk leave together, 20 frames), not to the talk.
  - Rival kinds 2 / 3 (ids 0x1BF.. / 0x20F..): SECTION map, start 9, goal 0. Record +0x48 = 0x14: plan of GYMKHANA level +0x20 (from 1),
    gymkhana.md 7. From the code, never compared.
  - Native against PCSX2_ref (gp6, whole screen, even rows): map page 49 to 50 dB, opening 43 to 52, closing 47 to 51, back to the card 35 to 38.
    Coming back the original reads the cars again: 6 frames of black more, then for 41 frames the ring over a shade from black (top) to
    grey 64 (bottom, 448), which fades with 0x358. Only with load waits (comparison); a normal run shows the cars at once. 35.8 to 49 dB.
