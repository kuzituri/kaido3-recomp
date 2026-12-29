# Information screens of GARAGE (STATE PLAYER, PRIZE INFO)

Opened by OK on an item of the GARAGE row (garage.md 11.2). Code: `info_screens.*`, `info_text.*`, `garage_scene.cpp` (`tick_info`).
Labels as in garage_state.h. `F` = first label of the screen, `Lp` = press label. Reference: PCSX2_ref, both fields.

## 1. Way in and out

| From | What |
| --- | --- |
| OK in GARAGE | fade to black `128 k / 40`, black for 12 labels (18 for PRIZE INFO, `info_open_delay`), F = Lp + 52 (58) |
| F | fade-in `128 (20 - c) / 20` for c = 1..18 as in GARAGE; the entry animation runs under it from F |
| F + 31 | the texts are written; buttons from F + 32 |
| CANCEL (or OK on STATE PLAYER) | fade to black as above, black for 26 labels (`info_close_delay`), then GARAGE from the start: fade-in, entry animation, cursor on the item |

- The numbers of the car (19305) are there from the first label of GARAGE, unlike the way in from HOME.
- The original reads the car again: the ring of 19705 turns from 18 labels before GARAGE, the car is there 42 labels after it, and the
  turntable begins anew. The black times and the reading are waits of the disc: a normal run has neither (`load_waits.h`).
- The layers: backdrop package, the packages of the screen, header 19301, help bar 19241 (with its own bar: there is no help text on
  STATE PLAYER). SELECT / SHORT CUT MENU is in the faded colours.

## 2. Texts (`info_text.*`)

- Two fonts: 19069 (16 lines) and 19068 (22 lines), CLUT banks of 64 bytes from 0x30 (0 black, 4 blue). The widths of the first 131 glyphs
  are in TOC 19073 (s16): from index 263 for 19069 and from 394 for 19068; all later glyphs are 16 / 22 wide. Text box kinds: 17 left, 18 centre,
  20 right.
- Messages carry codes for values (FUN_002064F0):

| Code | Meaning |
| --- | --- |
| FFFF / FFFE | end / line break |
| FFFD n (plain text), FFFD (with values: next value) | CLUT bank |
| FFFC | alpha, same rule |
| FFFB | next value is a message put in here (-2 = the player's name, `sys+0xC`, ASCII) |
| FFFA - n | next value, n digits wide, filled with spaces (n = 0: as long as it is) |
| FFF0 - n | next value is a double, n decimals |
| FFE6 - n | n digits wide, filled with zeros |
| FFDC - n | CLUT bank n (0..5) |

- A text starts on a whole pixel line (its y is rounded). One whose x lies outside of 0..640 is left out as a whole (seen while a page slides).
- Amounts (FUN_00221C80): units of 1,000 CP; messages 0x320 (0), 0x322, 0x323, 0x324 by the number of groups, points between them.

## 3. STATE PLAYER (screen 0x29, FUN_002F6990)

Packages 19425 (backdrop, sequence 0xF8) and 19435 (title, bar, rows, sequence 0x132). The two out sequences (0xF9, 0x133) are not seen: the
screen only fades. OK and CANCEL both leave, with their own sounds.
15 rows, 18 lines apart (FUN_002F6050): value in part i (right-aligned, black), name = message 0xE3F + i in part 15 + i (blue).

| Row | Value | Message |
| --- | --- | --- |
| 0 | name `sys+0xC` | - |
| 1 | nickname, words 0x650 + `+0x17`, 0x688 + `+0x18` | 0x35E |
| 2 | day d = `+0xD10` - 1: month d / 28 % 12 + 1, week d / 7 % 4 + 1 | 0xE4F |
| 3 | won `+0x24`, lost `+0x26` (s16, at most 9999) | 0xE53 |
| 4 | highest speed `+0xC80` (f32, at most 999) | 0xE50 |
| 5 | highest CA points `+0xC74` (at most 99999) | 0x3B1 |
| 6, 7, 8 | money `+0xD70`, earned `+0xC78`, paid `+0xC7C` | amounts |
| 9 | distance `+0xC84` (f32 km, at most 999999) | 0x2F4 |
| 10 | time played: `+0x21E24` / 3600 minutes (at most 999 hours) | 0xE54 |
| 11, 12 | cars `+0xE44`, places in the garage `+0x3878` | 0xE4E |
| 13 | fans `+0xD6C` | 0xE52 |
| 14 | prizes: bits 0..39 of `+0xD03C` | 0xE51 |

Measured against PCSX2_ref: the screen, its fades and its entry 48 to 58 dB, GARAGE after it 41 to 51 dB.

## 4. PRIZE INFO (screen 0x1B, FUN_002C5940)

Code: `prize_info.*`, `prize_model.*`, `list_view.h`, `input/pad_repeat.h`. Packages 19397 (backdrop), 19398 (list), 19399 (plates of a prize),
19400 (NOT OWNED). 40 prizes; the record of prize n is at `+0xCE5C + 12 n` {u8 from a rival (0) or a cup (1), u32 id at +4, u32 day at +8}, the
bit that it is owned at `+0xD03C`.

### 4.1 List

- 9 lines, 32 apart, cut off at y 96 and 376. Entry sequence 0x198 (26 labels), exit 0x199 (14), then 2 empty labels before the other page.
- UP / DOWN act at once, again after 27 vsyncs and then every 7. On the first and the last line the list scrolls by one line in 6 labels
  (0x19E, 0x19F); there is one line more while it moves. R2 / L2 turn a page. OK opens the prize, CANCEL leaves.
- Name 0x9C6 + n, `?` text 0x3F0 when it is not owned, number 0x3F1.
- The arrows of the lists are one picture of an arrow to the left, turned by the angle in the part (+0x38 of a sprite).

### 4.2 Page of a prize

- Entry 0x19A (20), exit 0x19B (10). LEFT / RIGHT go around the 40 prizes: 0x19D / 0x19C, 20 labels, the texts change at 10. The arrows begin to
  blink anew after the turn.
- OK and CANCEL go back to the list, which keeps its window.

### 4.3 Model

- Order: backdrop, 3D layer (as in GARAGE: the 3D target through the three-line copy), ring, plates and texts.
- Package 18821 + n: model, pictures, and the path of the camera: ten channels (field of view, three angles of the up vector, eye, target) with
  one key for every frame. After the last frame the model turns by -0.004363323 rad per frame (FUN_00362270).
- Lights 0x3CAA30: directions (-20,-20,-20), (20,0,10), (0,0,10) with 1.0, 0.5, 0.5; the ambient light 0.4 is multiplied by the value at +0x10 of
  the sub-part, which is 0 for nearly all of them.
- Flag 0x80000 of a sub-part: the picture of the reflection comes from the package (bank +0x75, block +0x76). vi09 with
  `& 0x340 == 0x140` is the VU1 program 0x14C0: uv from the normal, the colour of the material, no light.
- The model is read when the page begins or 10 labels after LEFT / RIGHT. The backdrop covers the 3D layer with the ring on it; the camera already
  moves under it, and the cover goes in 20 labels (sequence 0x358). The ring and the waits are there in comparison runs only.

Measured against PCSX2_ref, both fields: list, scrolling, pages and the prizes 1 and 40 at 36 to 51 dB, every frame that was taken. GARAGE after it
comes 4 labels later in the original in one of the runs (time of the disc), the picture is the same (48 dB).

## 5. COURSE INFO (screen 0x04, FUN_0024A640)

Code: `course_info.*`, `course_map.*`, the film from `course_preview.h`. Packages 19622 (tiles, backdrop, texts of the list), 19623 to 19625,
19652 (cover with the ring). Five pages: LONG / SHORT tiles, course list, direction, map by SECTION, map by CA AREA.

### 5.1 Pages

- Tiles to list and direction to map go through black; list to direction and back do not. OK and CANCEL on the map both go back to the direction
  page; the direction is kept.
- List and direction show the film of the course by day (tune_up.md 9.4). LENGTH and HEIGHT are sums over the sections: tables of the ELF at 0x3DCEF0
  (LONG) and 0x3DD250 (SHORT, two entries for each course).
- Names on the map: message 0x2C9 + number of the map (kanji), 0x2DE + number (latin).
- The arrows of the list are gone while it moves.

- The plan of a GYMKHANA level is a sixth page (`Page::kGymkhana`), opened from there only: gymkhana.md 7.

### 5.2 Map

- One package for each course: road (one sub-part for each section, for the outline and for the CA areas), ground with grid and shadow, marks of start
  and goal, their places, one camera for each section and one for the whole course.
- Order: ground, road, marks, and then the shadow of the ground, which is translucent.
- LEFT / RIGHT change the section, the camera moves in 15 frames. RIGHT from FULL shows section 9 first for DOWNHILL. L1 / R1 change the tab, for the
  SHORT courses too. A CA area that is not known in the save has the colour of a closed one.
- Cover 19652: sequences 0x2E6 (in), 0x2E8 (turning), 0x2E7 (out, 30 labels). It grows when the tab changes and turns already when the page comes out
  of the black. The waits are there in comparison runs only.

Measured against PCSX2_ref, both fields: tiles, texts, maps, camera moves and the way back at 36 to 51 dB. The time that the original needs to read a page
changes from run to run (up to 61 labels between two runs of the same inputs), so pages and films were compared at the same time since their own
beginning: films 49 to 51 dB in the even field, 37 to 47 dB in the odd one. D3D12 and Vulkan give the same pixels.

## 6. RIVAL INFO (screen 0x24, FUN_002DA380)

Code: `rival_info.*`; the car of the rival is drawn by `GarageScene::draw_rival`. Packages 19397 (backdrop), 19401 (list), 19402 (sort menu), 19403 and
19404 (one rival), 19488 (profile), 19400 (rival that is not known yet).

### 6.1 Data

- Table of the 357 rivals: BUILD.TOC entry 3101, 0x184 bytes each: +0x30 kind of battle, +0x34 bit 29 direction, +0x48 course, +0x4C setup of the car,
  +0x170 car, +0x174 team (-1 = none), +0x17D mark. `RivalTable::record` makes the 0xD8 bytes of a car of the save from the setup (FUN_003273F0).
- Results in the save: sys + 0x49CC + 6 * rival: s16 losses, s16 wins, u8 status (2 and more = known, 3 and more = honor).
- Messages: 0x43F name, 0x6C0 nickname, 0x8F9 team, 0x124E profile.

### 6.2 Pages

- The list starts in the order of the numbers. The sort menu (R1) sorts the order that is there, with a shell sort. The comparison for a course is no
  strict order, so the same sort has to be used to get the same list.
- After OK in the sort menu the picture fades in 40 labels, with the rows of the menu moved by one line (a slip of the original), and the list starts at
  the top. CANCEL goes back to the list as it was.
- LEFT and RIGHT on the page of a rival go through the order of the list, around its ends. The car is asked for 10 labels after the press.
- OK is off (help bar pale) for a rival who has not been beaten, and on the profile below status 3. From status 3 on, the original asks there whether to
  take the car, which writes the save: not done, OK is refused.
- The turntable starts with each car and goes on under the profile. GARAGE loads the car of the player again when the screen has shown another one.

### 6.3 Measured against PCSX2_ref

Both fields: list, sort menu and all the orders tried (one course and the five others with a fixed rule) 42 to 49 dB, page of a rival and profile 36 to 52 dB,
cars 40 to 46 dB at the same time since their own appearance (the time of a load changes from run to run, by up to 23 labels). Stops at a button press
hold two pictures at once and were not counted. D3D12 and Vulkan: the same but for 1 to 5 pixels of the car in some frames, by one step of 255.
Not compared: a rival that is not known (the save knows all of them).

## 7. SPONSOR INFO (screen 0x28, FUN_002F5C10)

Code: `sponsor_info.*`. Packages 19449 (backdrop), 19451 (four logos, the frame of the sprite is the number of the sponsor), 19512 (panel).

- Contracts: save sys + 0xCE54, one bit for each of the 40 sponsors, at most 16. Money: BUILD.TOC entry 3126, 0x28 bytes each, +4 in units of 1,000 CP.
  Names: message 0x8D1 + sponsor.
- Entry 50 labels, then texts and input. LEFT / RIGHT go around the ends when there are three contracts or more; logos move for 6 labels, names for 11,
  and a press during that time does nothing. The money changes with the end of the names.
- The curves of the moves need the tangents of the keys (`play_seq(..., tangents)`).
- OK asks in the original whether to end the contract, which writes the save: not done, OK is refused. Without any contract the original shows a message
  in a dialog; here the page stays empty (the save has 16 contracts, so there is nothing to compare with).

Measured against PCSX2_ref, both fields: 40 to 48 dB, moves included; the way back to GARAGE 42 to 51 dB at the same time since its own beginning.
