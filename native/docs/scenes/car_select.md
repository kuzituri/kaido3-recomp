# PLAYER'S CAR (screen 0x19) and the owned cars

Opened by OK on item 0 of GARAGE. Code: `car_select_state.*` (timeline), `car_select_art.*` (2D), `garage_scene.cpp`
(input, car change), `game/car_tuning.*` (parts and settings), `formats/car_parts.*` (looks).
Labels as in garage_state.h: `Lp` = press label, all numbers are 60 Hz labels.
Cursor moves, car changes and CANCEL on the cars show at Lp; every other part opens or closes from Lp+1 (PCSX2_ref).
Reference: PCSX2_ref recordings of the whole flow, even and odd fields measured apart.

## 1. The list

- `sys+0x387C` = index of the current car, -1 = the special record at 0x3880 (a rival car). `sys+0xE44` = owned cars.
- LEFT / RIGHT go through `min(current, 0) .. count - 1` with wrap. The lower end is read when the screen opens and is set to 0
  by a change, so a rival car cannot be chosen again once the player has left it.
- YES (FUN_00238F40) writes only `sys+0x387C`. **The memory card is not written**; the choice is kept by the next normal save.
  The native build keeps it in memory: `GarageScene::save_`, `HomeArt::save_` of GARAGE and, on the way back, those of HOME.

## 2. States

| State | Input | Goes to |
| --- | --- | --- |
| Cars | LEFT / RIGHT: other car. OK: menu. CANCEL: GARAGE | menu at Lp+27, GARAGE entry at Lp+28 |
| Menu (CHANGE CAR, STATE CAR) | LEFT / RIGHT, OK, CANCEL | popup from Lp, cars at Lp+19 |
| Popup (YES, NO) | UP / DOWN, OK, CANCEL (= NO) | cars (YES) or menu (NO) at Lp+27; YES is fully lit at Lp |

- On the current car CHANGE CAR is off (alpha 0.3) and the cursor starts on STATE CAR.
- GARAGE -> this screen: OK label + 20. The label of the GARAGE item disappears with the press.
- Leaving on another car than the current one puts the current one back on the turntable.
- R1 on the cars opens the car list (section 7).
- STATE CAR opens its pages (section 8).

## 3. Pictures

| Package | Content | Sequences |
| --- | --- | --- |
| 19324 | number box 45, arrows 46, lit dots 4..23, dots 24..43 (44 = one more, off), caps 47 (off) | 0x2D in, 0x2E out, arrows 0x2B (object 2) |
| 19448 | car name, frame = car id | 0x2C, restarts with each car |
| 19427 | R1 CAR LIST; part 1 PLAYER'S CAR, only on the current car | 0xDA loop |
| 19428 | menu: text 8, highlights 4 / 5, icons 6 / 7 | 0xDB in, 0xDC out |
| 19307 | popup, as in TEST RUN; question 0xE3D | 0xA in, 0xB out |
| 19705 | loading ring, title and cover (the GARAGE backdrop) | 0x357 in, 0x359 loop, 0x358 out |

Texts: help 0xE3A (cars), 0xE3B + cursor (menu), label 0xE15 + cursor. The rival car shows "No.--/ --" and no dots.
The ring turns about its position (property 14, degrees).

## 4. Car change

From the press on there is no car and no floor, only the backdrop. The ring starts one label later. When the car is read
(PCSX2_ref: 37 labels for the RS6, 54 for the NSX-R; native: at least 37) the cover fades for 20 labels over the new car, and the
turntable starts again. The native build reads the car on a thread. A normal run shows it as soon
as it is read (1 to 4 labels), comparison runs at label 37 (`scenes/load_waits.h`).

## 5. Parts and settings (`tune_car`)

The game copies the DB record of the car and changes it: FUN_00360600 (engine block of the engine level), FUN_00173630 (parts),
FUN_00174ED0 (settings). The native build does the same on a copy, so every reader of the record works for a tuned car. The effect
of each level comes from the ELF tables at 0x396AC0, the engine block of a level from 0x3DEC30.

Stats block (FUN_00222AF0): weight, displacement, power and torque with their rpm, drive layout, TURBO / NA. Dashes when the DB
hides the numbers (rival cars). Checked: the block of all 20 owned cars of the test save shows the same text as PCSX2_ref.
The driving values of car 247 are unchanged by this code (same physics log over a 29 s drive with full braking).
Checked in TEST RUN against PCSX2_ref with the NSX-R (tuned, no turbo): same buttons, speed within 1 km/h from 0 to 167 km/h, same gears.
Also an FR car (HKS Altezza, wheel speeds from the memory of the game: only the rear wheels slip, speed within 0.2 km/h) and a 4WD car
(Audi RS6, within 1.2 km/h). These things follow the car there: the camera hangs from the mean wheel hub (`CarSpec::hub_drop`), the body matrix of the physics already
holds the rake (do not add `body_pitch_deg` again), and the dials (FUN_001FE510: rev counter by DB+0x3D9, boost meter only with a turbo).

## 6. Looks

`carparts::look_of()` turns the record into meshes, assembled wing and exhaust, carbon parts and stickers; wheels, tyres, brakes and
the number plate are in `car_setup.*` and `plate.*`. `--dev-car N` starts with owned car N.
The body paints go only to the slots that FUN_00178500 lists (meshes 0, 4..6, 0x33, 0x34, 0x37, 0x38 and the assembled wing); the
other meshes keep their own colour even when a sub-part carries a paint mask, for example the tail lamps of the RS6.
The kind of reflection of a body sub follows its paint mask alone (FUN_00178C60): mask & 0x3C0 = 0 reflects with the destination alpha, also
without a texture (the canards of the FC3S); the other masks reflect with the strength of the paint record.

## 7. Car list and sort menu (`car_pages.*`)

R1 on the cars fades to black (40 labels) and opens the list, whose first label is Lp + 41. No 3D layer is drawn.
OK goes back to the cars with the car under the cursor, CANCEL with the car that was on show; both with the same fade. The
turntable stands still behind the list; another car than before is read again, under the ring.

| Package | Content | Sequences |
| --- | --- | --- |
| 19425 | backdrop | 0xF8 in |
| 19433 | list: 7 lines of 40 from (40,104), cut to y 104..384; line `i`: texts 7+5i, icons 55+5i, highlight 152+i | 0xFC in (30), 0xFE / 0xFF scroll (6), 0x100 blinking of the R1 plate |
| 19434 | sort menu: texts 0..6, highlights 28..34 | 0x101 in (32), 0x102 out (24) |

- Texts, narrow font 19067: maker, type (blue), name, mileage of the record (+0xCC, with commas), price of the record (+0xD4).
- Icons: +0 the car in use, +1 "no paint" (paint -1), +2 / +3 the two paints (colour property 0x19; from the DB rows at +0x1AF4, or the own
  colour of the record for paint -2), +4 drive (picture 0 = 4WD, else DB+0x2F6 + 1). The two sequences run one label ahead of the fade.
- The list opens with the car on show at the top, or lower when the list would end too early.
- Sort (FUN_00325D30, a Shell sort of the links at `sys+0xD74`): FF, FR, MR, 4WD first; mileage or price, highest first; DEFAULT. Equal
  cars go by maker (ranks at 0x3DDB00), car id, paint. The car in use stays the same one, and CANCEL now shows the first car (the rival car while that is
  in use). The order is kept in memory only, as the current car.

Compared with PCSX2_ref, both fields: list, scrolling, pages, sort menu, results of FR, 4WD and RANGE SORT 41 to 61 dB; the way
in and out 35.5 dB or more. The time that the original needs to read a car varies between runs.

## 8. Pages of STATE CAR (`car_sheet_art.cpp`, `CarPages::open_sheet`)

SPEC, EQUIPMENT (four pages, one under the other) and PARTS (the parts in the store) stand side by side. LEFT / RIGHT move by one: the old page
goes out for 20 labels, then the next one comes in for 20. UP / DOWN / L2 / R2 turn the pages of EQUIPMENT (10 labels) or move the cursor of PARTS.
OK and CANCEL fade back to the menu, which comes in again with the cursor on STATE CAR. EQUIPMENT is left out for the rival cars of kind 2 and 3 (record +0xC4).
EQUIPMENT opens on its last page seen, within one visit.

| Package | Content | Sequences |
| --- | --- | --- |
| 19429 | SPEC: values 0..12, labels 13..25 (msg 0xE17+i, bank 4) | 0xDD in, 0xDF out to the left, 0xE0 in from the left |
| 19430 | tabs 2..4 (bank 1 = on) | 0xE1 in |
| 19431 | EQUIPMENT: sheet 235 with 8 blocks 220..227, cut to y 96..358; badges 18 and 47 (`game::parts_match`) | 0xE3 / 0xE5 in, 0xE4 / 0xE6 out, 0xE8..0xEA down, 0xEB..0xED up |
| 19432 | title PARTS | 0xEE in, 0xEF out |
| 19580 | PARTS: 10 lines of 24 from (56,112), cut to y 112..350; texts 29+3i, icons 18+i, "fitted" 7+i, light 93+i | 0x20E in, 0x20F out, 0x210 / 0x211 scroll (6) |

- Part numbers (`game/part_list.*`, table at 0x3DEB00: first number and four digits for each category), the store at `sys+0x4650` (counts) and
  `sys+0x4960` (bits). Stock parts (level 0), ROMs and the categories 0x23 and 0x26 are not on the list.
- "Fitted" compares the number with the parts of the record (FUN_0031AE80); the column is off while the rival car is in use.
- The thumb of the scroll bar of PARTS shows only once the page has come in. The arrows start to blink again with every move.
- Texts stand on whole pixels; a line that begins left of the screen is left out.
- In the menu of the car in use the picture of CHANGE CAR (part 2) is at alpha 0.3, its frame is not.

Compared with PCSX2_ref, both fields, with the NSX-R, the RS6 and the rival car: all pages, moves and scrolls 46 to 53 dB, the first and the last
frames of the fades 36.9 dB or more. D3D12 and Vulkan give the same frames.
