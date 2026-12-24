# SETTING (screen 0x26) and ROM SETTING (screen 0x25), from TUNE UP (0x2C)

Static study only (Ghidra); nothing was seen running except what the user reported from PCSX2 pictures. Marks: FACT (FUN_) = read in code; GUESS = inferred.
`scr` = screen object, `rec` = the screen's copy of the car record, `+0x..` = byte offset in the 0xD8-byte car record of the save.

## 0. Ids
| Screen | Ctor | vtable | update / cancel / OK | instance list |
| --- | --- | --- | --- | --- |
| SETTING 0x26 (TUNE UP row 0) | FUN_002EEB50 | 0x3E2AF0 | FUN_002E5350 / 002E3BA0 / 002E3FC0 | 0x3C5BE0 |
| ROM SETTING 0x25 (row 1) | FUN_002E2750 | 0x3E29D0 | FUN_002DDA20 / 002DBD60 / 002DC070 | 0x3C5BA0 |

TUNE UP OK (FUN_002F6C10, FACT): row 0 -> `FUN_0020B7D0(menu, 0x26)`. Row 1 -> 0x25 with fade arg 1 (40-frame fade) only if `+0xC4 < 2` and DB byte `+0x2E0 != 2` (FUN_0031CDD0); else the OK-only popup. (`+0xC4` = 2 / 3 rival car: this corrects the "tune level" guess of tune_up.md 3.)

## 1. SETTING: common rules
- Record: the current car (`sys+0x387C`; -1 = `sys+0x3880`, else list at `sys+0xD74`), copied to `scr+0x200` (FUN_002EEB50). Work values are s32 in `scr`.
- **Writes (FACT, FUN_002E3FC0): in memory only, on the OK button of a page**: page fields -> `rec`, then the whole record -> sys (FUN_00258410 list / FUN_00258590 special). Skipped when the screen was entered from screen 0x1F or 0x21 (other uses of this screen; 0x1F / 0x21 not studied). No memory-card call seen in these functions (callees not searched).
- **Button row** at the end of each page: LEFT/RIGHT choose `scr+0x990` = 0 OK (msg 0xB60), 1 CANCEL (0xB61), 2 DEFAULT (0xB62). OK: write and go back one level. CANCEL button: go back, discard. DEFAULT: work values only (section 3), stay.
- **CANCEL key (0x20)**: on a list page it does not leave: it moves the cursor to the button row with CANCEL selected (pages with windows jump to the last window); pressed again there it changes nothing. In a value edit it restores the old value and ends the edit. In state 0 it leaves -> screen 0x2C with fade (0x1F / 0x21 if that was the previous screen). In the submenu (state 1) it pops to state 0. In help (0x2B) it closes help.
- State stack `scr+0x34/0xBC`: OK pushes, CANCEL pops.
- Commands: 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL, **0x1000 = R1** (measured for OPTION). Cues (FUN_0020CFD0): 0 OK, 2 CANCEL, 3 move/change, 4 blocked (disabled row, list end).
- **R1** (FUN_002E36F0): opens help (state 0x2B) if the page/row has help (FUN_002E57E0 != -1); CANCEL or OK closes. In gear value edit R1 means +10 instead.
- Value edit: OK on an enabled row enters an edit state for that row (saves the old value at `scr+0xBE0`); OK keeps it (still only in the work value), CANCEL restores. LEFT/RIGHT (FACT: widgets FUN_00215280 / 00215390): step 1, clamped to [min, max], no wrap; blocked = cue 4. **Gear rows differ** (FUN_00213630 / 00213740): step = `(max - min) >> 4` thousandths (`scr+0xA28 + 4*row`, FUN_002E65E0), clamped to [min, max].
- Disabled rows / icons are bit masks: OK = cue 4; whether the cursor skips them depends on the list (6.13).

## 2. States and cursors (FACT: FUN_002E3FC0, 002ED870)
| State | Page | Cursor byte | Rows | Edit states |
| --- | --- | --- | --- | --- |
| 0 | 4 icons: POWERTRAIN, SUSPENSION, ALIGNMENT, OTHERS (msg 0xB4C..0xB4F) | `+0xD1` 0..3 | mask `+0xD4` = 0xF; **8 (OTHERS only)** if `+0xC4 == 3` or DB+0x2E0 == 2 | - |
| 1 | POWERTRAIN submenu: GEAR RATIO 0xB54, INITIAL TORQUE 0xB55, LSD RATIO 0xB56 | `+0xD2` 0..2 | -> 2, 10, 13 | - |
| 2 | GEAR RATIO | `+0x991` 0..7 | gears 1..6, FINAL, buttons (7) | 3..9 |
| 10 | INITIAL TORQUE | `+0x992` 0..2 | FRONT, REAR, buttons | 11, 12 |
| 13 | LSD RATIO | `+0x993` 0..2 | FRONT, REAR, buttons | 14, 15 |
| 16 / 21 | SUSPENSION window 1 / 2 | `+0x994` 0..3 / `+0x995` 0..4 | 4 rows / 4 rows + buttons | 17..20 / 22..25 |
| 26 | ALIGNMENT | `+0x996` 0..4 | TOE F, R, CAMBER F, R, buttons | 27..30 |
| 31 / 36 / 40 | OTHERS windows 1 / 2 / 3 | `+0x997` 0..3 / `+0x998` 0..2 / `+0x999` 0..2 | see 3.5 | 32..35 / 37..39 / 41, 42 |
| 43 | R1 help overlay | - | - | - |

Windows (SUSPENSION, OTHERS) are one long list: those list widgets wrap, and FUN_002E3820 (down) / 002E39D0 (up) turn a wrap into a window change, or at the two ends put the cursor back (cue 4). Other lists: 6.13. OK on the page button writes and returns to the icon row (POWERTRAIN pages: the submenu), cursor kept.
OK on icon OTHERS opens state 31, but state 36 directly when `+0xC4 == 3`.

## 3. Rows
Level = installed part level in the record. All values are s8 unless noted.

### 3.1 GEAR RATIO (needs gearbox, `+0x20` != 0; else every row refuses, page shows 0xBA8/0xBA9 "part needed" text)
Rows 0..5 = gears 1..6 (only `< gear count`), row 6 = FINAL (FUN_002E6570 maps row -> s16 index 1..6, 0). Record s16 `+0x40` final, `+0x42 + 2(g-1)` gear g: **delta in 1/1000** from the stock ratio. Shown = stock*1000 + delta, format msg 0xB8A (FUN_002E65E0).
Limits: final 2.000..8.000. Gear 1 max = base + base/8, others max = base + (prev - base)/3; min = base + (next - base)/3; top gear min = base - base/8. ("base" = stock ratio after parts, per FUN_00360CF0 GUESS.) A car class flagged by FUN_0031CD50 has one gear only.
Extra keys in edit (FUN_002E5350; they test the limit before stepping, so +-10 can pass it by up to 9 until the next LEFT/RIGHT clamps; no other clamp seen): 0x200 -10, 0x1000 (R1) +10, 0x400 -1, 0x2000 +1. Physical names of 0x200/0x400/0x2000: GUESS L1 / L2 / R2.
Per gear a top speed "NNN km/h" (msg 0x406) from stock redline, ratio, final and tyre radius; bank 3 when above the car's limit value (FUN_002EB620; exact inputs open). Row labels msg 0xB8B..0xB91 (1ST..6TH, FINAL). DEFAULT: all deltas 0.

### 3.2 INITIAL TORQUE `+0x52` F, `+0x53` R; LSD RATIO `+0x54` F, `+0x55` R
Need LSD `+0x23` != 0. Range by level: 0 -> fixed 2 (disabled), 1 -> 0..5, 2 -> 0..7, 3 -> 0..10. Rows by drive type DB+0x2F6 (FUN_0031CDB0): 0 FF -> front only; 1, 2, 3 (FR, MR, RR) -> rear only; 4 -> both. DEFAULT 2 / 2. Shown: plain number (msg 0x326), LSD type `0x9AF + +0x22` (1WAY / 1.5WAY / 2WAY) and layout `0x349 + DB+0x2F6`.

### 3.3 SUSPENSION: need suspension `+0x24` = L != 0; range -L..+L (L 0..5); DEFAULT 0
| Window/row | Label | offset F, R | shown |
| --- | --- | --- | --- |
| 1: 0, 1 | SPRING RATE (0xB66) | `+0x5C`, `+0x5D` | number |
| 1: 2, 3 | DAMPER (0xB67) | `+0x5E`, `+0x5F` | number |
| 2: 0, 1 | STABILIZER (0xB68) | `+0x60`, `+0x61` | number |
| 2: 2, 3 | RIDE HEIGHT (0xB69) | `+0x62`, `+0x63` | value*6 mm (msg 0x316) |

FRONT / REAR = msg 0x31C / 0x31D. End words are pictures (msgs 0xB6A.. are not used here).

### 3.4 ALIGNMENT: need suspension L (`+0x24`); DEFAULT 0
| Row | Label | offset | range | shown |
| --- | --- | --- | --- | --- |
| 0, 1 | TOE (0xB6C) F, R | `+0x58`, `+0x59` | -2L..+2L | the raw value + "mm" (msg 0x316): L = 5 shows -10..+10 (physics step: 0.5 mm) |
| 2, 3 | CAMBER (0xB6D) F, R | `+0x5A`, `+0x5B` | -2L..0 | degrees and minutes, step 0.25 deg: `D = trunc(v/4)`, `M = (abs(v)%4)*15` (msg 0x317); when D = 0 and M != 0, msg 0xBAE ("-0 deg MM'") (FUN_002E8240) |

### 3.5 OTHERS
| State/row | Label (msg) | offset | range | DEFAULT | condition | shown (msg) |
| --- | --- | --- | --- | --- | --- | --- |
| 31/0, 31/1 | BRAKE EFFECT (0xB76) FRONT, REAR | `+0x64`, `+0x65` | 0..10 | 5 | not `+0xC4 == 3` | number (0x326) |
| 31/2 | HAND BRAKE WORK (0xB77) | `+0x66` | -5..+5 | 0 | same | value*10+100 % (0x315) |
| 31/3 | WING ANGLE (0xB78) | `+0x6A` | 0..10 | 0 | rear wing `+0x39` != 0 (and not DB+0x2E0 == 2) | number |
| 36/0 | STEERING ANGLE (0xB79) | `+0x67` | -5..+5 | 0 | always | number (NARROW/WIDE) |
| 36/1 | TORQUE BALANCE (0xB7B) switch ON/OFF (0x31E/0x31F) | `+0x68` = 1 - index (1 = ON) | - | **ON** (index 0, stored 1) | 4WD (DB+0x164 == 3), `+0xC4 != 3`, DB+0x2E0 != 2 | - |
| 36/2 | its slider | `+0x69` 0..20 = rear share in 1/20 | 0..20 | 10 | as 36/1 and switch ON | `100-5v : 5v` (msg 0xB92, args 100-5v and 5v) |
| 40/0 | TRACTION CONTROL (0xB7C) | `+0x56` | 0..10 | 3 | `+0xC4 != 3` | number |
| 40/1 | ABS (0xB7D) | `+0x57` | 0..10 | 7 | `+0xC4 != 3` | number |

Row 40/2 = buttons; OK there writes all nine values of the three windows at once; DEFAULT resets all enabled ones (the slider goes back to 10 only if the switch was ON when DEFAULT was pressed; the switch always becomes ON). Not 4WD: balance rows show msg 0xBAF. Rival (`+0xC4 == 3`): only steering is usable (balance disabled), then window 3 and the buttons; FUN_002E39D0 has no rival test, so UP from window 2 still scrolls to window 1 (all disabled). Special car (DB+0x2E0 == 2, `+0xC4 != 3`): brakes and hand brake (no wing), steering, TCS, ABS; help msg 0xBB1 (rival: 0xBB2).

## 4. Texts
- Name bar box 0xE = `0xB4C + icon` (states 0, 1); state 0 help = `0xB50 + icon`; state 1 rows 0xB54..0xB56 (boxes 0..2 of 19559), help `0xB57 + row`; icon mask -> object 0x11 of 19558 (FUN_002EC0C0). Other pages, help bar (FUN_002E6140, `FUN_00227760`): 0xB93 gear; 0xB58 torque; 0xB59 LSD; 0xB5A springs, 0xB5B dampers, 0xB5C stabilizer, 0xB5D ride height; 0xB5E toe, 0xB5F camber; 0xB7E brake, 0xB7F hand brake, 0xB80 wing, 0xB81 steering, 0xB82 balance, 0xB83 TCS, 0xB84 ABS; button row 0xB63 + choice. During window changes 0x32E (empty).
- R1 help page (instance 0x157, boxes 6 = text, 7 = title): text 0xB94 gear, 0xB95 / 0xB96 torque F/R, 0xB97..0xB9A LSD, 0xB9B..0xB9E suspension, 0xB9F toe, 0xBA0 camber, 0xBA1 brake, 0xBA2 hand brake, 0xBA3 wing, 0xBA4 steering, 0xBA5 balance, 0xBA6 TCS, 0xBA7 ABS; 0xBB3 / 3000 (0xBB8) / 0xBB9 / 0xBBA etc. for rows the drive type does not have. Titles 0xB54..0xB7D as above. Part missing: 0xBA8 (with title) + part name (FUN_00318D20 ids 0x207 gearbox, 0x213/0x217/0x21B LSD, 0x21F suspension) + 0xBA9; wing: 0xBB0 (part 0x260).

## 5. Physics consumers (native)
| Record | Effect | Native |
| --- | --- | --- |
| +0x40, +0x42.. | final / gear ratios += delta/1000 | game/car_tuning.cpp:254-259 (apply_settings) |
| +0x52..0x55 | LSD preload (*8), lock (*0.25, coast by `+0x22`) | car_tuning.cpp:260-270 |
| +0x56 | TCS on if != 0, slip limit 1 - 0.09 v | game/car_physics.cpp:281-284 |
| +0x57 | brake fields 0x110 / 0x120 = v*0.1; ABS on if != 0 | car_tuning.cpp:253-254; car_physics.cpp:285 |
| +0x58..0x5B | toe / camber | car_physics.cpp:119 via CarTune (garage_scene.cpp:890); wheels drawn: formats/car_setup.cpp:199-204 |
| +0x5C..0x61 | springs, stabilizers (+2 % of sum per step), damping (1.1486983^v) | car_tuning.cpp:234-242 |
| +0x62, +0x63 | ride height 6 mm per step | car_tuning.cpp:243-248; model: car_setup.cpp:195 |
| +0x64, +0x65 | brake force (v-5)*0.1+1 | car_tuning.cpp:250-251 |
| +0x66 | hand brake, 1.1486983^v | car_tuning.cpp:252 |
| +0x67 | steering lock DB+0x270 *= 1.1486983^v | car_tuning.cpp:271 |
| +0x68, +0x69 | 4WD front share = 1 - v/20 | car_physics.cpp:266 (garage_scene.cpp:890) |
| +0x6A | rear downforce (with wing) | car_tuning.cpp:233 |
| +0x6B (ROM) | torque curve shifted by v*100 rpm | car_tuning.cpp:293 (power_band, FUN_001871F0) |

Every offset written by 0x26 is consumed. Not checked: the other callers of `load_spec` (race) pass the same CarTune fields.

## 6. Drawing SETTING (redraw dispatcher FUN_002EE890, table 0x3DC2D0)

**Numbers.** "p" = part index as `pk.py` prints it = the object number in the code = the text box number. All hex in the code; **decimal below**. Positions are relative to the parent group. Properties: 2 = x, 3 = y, 12/13 = scale x/y, 15 = alpha, 23 = CLUT bank. show / hide = FUN_00222260 / 002222B0. "mask(g, m)" = FUN_002217C0: child i of group g gets alpha 1.0 if bit i of m is set, else 0.3. A blink = FUN_002227C0: a one-object sequence retargeted to that object, looped (seq 0 and 0x149: alpha 1 -> 0.3 in 30; 0x2B: 1 -> 0.2 -> 1 in 120).

### 6.1 Packages and sequences
| Inst / TOC | Content | In (length; waited) | Out / other |
| --- | --- | --- | --- |
| 0x152 / 19557 | backdrop, all states except 43 | 0x1EA (40), only on screen entry: p6 alpha 0->0.2, p7 (y 288->272) ->0.6, p8 (y 224->192) ->1, p9 ->0.8, over frames 20..40 | 0x1EB loop (140): arrow parts p0..p3 sweep x -24..664 |
| 0x153 / 19558 | title, name bar, 4 icons (states 0, 1) | 0x1EC (29): pop frames p10..p13 scale 0->1 starting at 0/4/8/12, bank 0->7 after; icon group p17 alpha 22..29. 0x1ED (29): p15, p16 alpha | 0x1EE (17) icons out; 0x1EF (10) p15, p16 out |
| 0x154 / 19559 | POWERTRAIN submenu (state 1) | 0x1F0 (22): p24..p26 scale x 0->1 at 0/4/8; p29 alpha | 0x1F1 (16) |
| 0x155 / 19560 | gear | 0x1F2 (26) | 0x1F3 (10) |
| 0x158 / 19562; 0x159 / 19610 | torque; LSD | 0x1F7 (28); 0x281 (28) | 0x1F8; 0x282 (10) |
| 0x15C / 19565 | suspension | 0x1FD (22) | 0x1FE (10); window scroll 0x1FF / 0x200 |
| 0x15D / 19566 | alignment | 0x201 (32) | 0x202 (10) |
| 0x15E / 19567 | others | 0x203 (36) | 0x204 (10); scroll 0x205, 0x206, 0x27F, 0x280 |
| 0x156 / 19561 | p0 only: the "R1 HELP" sprite 80 x 16 at (544, 360) | 0x1F4 (20) fade | 0x1F5 (10); loop 0x1F6 (48): bank 0->7->0 |
| 0x157 / 19727 | help overlay | 0x398 (40) | 0x399 (10); loop 0x39A (140) |

- Call order: states 0/1: 19557, then 19559 (state 1 only), then 19558 (in **both** states: in state 1 the title and name bar stay, the icons are gone). Pages: page, 19557, 19561. Draw layers of the parts decide stacking; draw 19557 as the backdrop (GUESS). The top status header is FUN_00227C50, the bottom help bar FUN_00227760 (common to the menus). 19733 / 19555 (0x14A / 0x4F) are drawn only when the screen came from 0x21 / 0x1F.
- Page change (FACT, FUN_002ED870 / 002ED260 / 002EC460): the old page plays its out sequence (10; submenu 16; icons 17) with 19561's 0x1F5 when going back to state 0/1; then the new state starts its in sequence (page + 0x1F4). Input is locked, and the cursor widget is not updated, until the awaited sequences end. Page texts appear only when steady (FUN_0020B6D0), except during a window scroll, where SUSPENSION / OTHERS keep drawing them. A page in plays only when entered from the icon row (suspension, alignment, others) or the submenu (gear, torque, LSD), not on a window change or edit.
- Title and name bar of 19558: tracks 0..3 are loaded with 0x1EC, 0x1ED, 0x1EE, 0x1EF on every entry of state 0. State 0 -> 1 or a page steps only track 2 (0x1EE, icons); the steps found are for tracks 0 and 2 only, so where 0x1ED / 0x1EF are advanced is not known (pictures: title and name bar are already there while the icons pop in; 0x1EF not seen).
- Screen entry: black-to-page comes from the sequences above (all start at alpha 0); 40 frames (0x1EA) before input. Leaving from state 0: no out sequence, only the menu's screen fade (GUESS).

### 6.2 Text
Font, alignment and box size come from each package box: kind 17 = left (titles, help), 18 = centred (buttons, submenu, ON/OFF), 20 = right (values, speeds) (as native `scenes/info_text.cpp` places them). Bank given by code (FUN_00222150 third argument): **3 = red heading, 4 = blue row label, 1 = white button label**; numbers (FUN_00222080) keep the default. Disabled = the group's alpha 0.3 (mask), not another bank. Selection is shown by the row light, not by text colour. Page titles ("GEAR RATIO", "SUSPENSION", ...), scale numbers and end words (MILD/STRONG, SOFT/HARD, LOW/HIGH, OUT/IN, NEGATIVE/POSITIVE, NARROW/WIDE, OFF/STRONG, DOWN/UP) are pictures in the packages.

### 6.3 Common parts of the value pages
- **Row light** (FUN_00221590 group, FUN_00220E50 every steady frame): only child = cursor index is shown, blinking with seq 0; button row = rows + choice 0..2. Restarts when the cursor moves. Hidden on page leave. In an edit state it is not stepped (stands still).
- **Edit state**: the row's knob blinks (seq 0) and the row's "range light" part (alpha 0.5 group) is shown; all range lights are hidden otherwise. It covers min..max of the row, so on a full-scale row it is the whole bar. **Conflict:** in PCSX2 pictures the lit area blinks; in the code only the knob gets a sequence. Follow the pictures and compare captures.
- **Knobs**: each row has a knob (work value) and a pale **saved knob** (value in `rec`, group alpha 0.4) placed by the same x formula; the knob covers it when equal. Visible width of these parts is 8 px per scale 1, so knob x = position - 4. A range light has x = knob x(min) and scale x = (x(max) - x(min)) / 8 + 1.
- Bar origin: screen x = 224 + local x (group at 32 + 192). Full scale is 360 px (gear: 356 per 8.0).
- **R1 HELP** (19561): drawn when FUN_002E57E0 != -1: cursor on a value row. Hidden on the button row and in edit states.
- Help bar message: section 4. While not steady (including window scroll) the value pages show 0x32E (empty).

### 6.4 States 0 and 1
- 19558: box p14 (k17, (32,169)) = `0xB4C + icon`; title p15; name bar p16; icons p2..p5 (group p17 at (32,200), 72 px apart), mask(p17, `scr+0xD4`); cursor light p6..p9 (group p18, child = `scr+0xD1`, seq 0).
- 19559: boxes p0..p2 (centred, at (32, 205 / 237 / 269)) = 0xB54..0xB56, set in state 1; row plates p24..p26; row light = group p28 (children p12..p14, index `scr+0xD2`).
- Help bar: `0xB50 + icon`; state 1 `0xB57 + row`.

### 6.5 State 2..9 GEAR RATIO (19560)
Row i = 0..6 (1ST..6TH, FINAL), 32 px apart from y 96 (FINAL is child 6).
| Item | Part(s) |
| --- | --- |
| label (msg 0xB8B+i, bank 4) / ratio (0xB8A, value/1000) | p 2i / p 2i+1 |
| speed (0x406, args: number bank 3 if over the limit else 0, km/h value, "km/h" bank 4), rows 0..5 | p 17+i (group p34) |
| OK, CANCEL, DEFAULT (0x318..0x31A, bank 1) | p14, p15, p16 |
| knob / saved knob / range light | p 35+i / p 42+i / p 49+i |
| text rows mask / row light | group p130: m = 0xFF (gearbox) or 0x80, plus 0x700 / group p132 (rows p82..p88, buttons p89..p91) |

- knob x = `ratio_work/1000 * 44.5 - 4`; saved x = `(stock + rec delta)/1000 * 44.5 - 4`; range light x = `min/1000 * 44.5 - 4`, scale x = `(max - min)/1000 * 356/64 + 1`. (Check: 2.750 -> screen x 342, as in the pictures.)
- Rows i >= gear count (not FINAL): texts not set; knob, saved knob and range light hidden (the plate stays).
- No gearbox: labels / numbers at alpha 0.3, buttons normal, help page shows the "part needed" text.

### 6.6 States 10..12 INITIAL TORQUE (19562) and 13..15 LSD RATIO (19610)
| Item | Torque | LSD |
| --- | --- | --- |
| red heading (bank 3) | p3 = 0xB55 | p15 = 0xB56 |
| FRONT / REAR label (0x31C / 0x31D, bank 4) | p4 / p6 | p0 / p2 |
| value F / R (0x326) | p5 / p7 | p1 / p3 |
| buttons | p8..p10 | p4..p6 |
| knob F, R / saved / range light | p16, p17 / p18, p19 / p20, p21 | same numbers |
| rows mask: m = `scr+0xA98` (torque), `scr+0xAC0` (LSD) | group p71, m\|0x18 | group p69, m\|0x18 |
| saved knobs mask / row light group | p23, m / p73 (p38..p42) | same |

- x = `36*v - 4` for knob, saved (rec +0x52..0x55) and range min; scale x = `(n-1)*4.5 + 1`, n = number of values in the range.
- Badges top right (group p76, pictures bank 4): box p62 = `0x9AF + rec+0x22` (1WAY / 1.5WAY / 2WAY), box p63 = `0x349 + DB+0x2F6` (FF..4WD).
- Plates, scale pictures and end words: group p74 (rows p57, p58); button plates p59..p61; title p77.

### 6.7 States 16..25 SUSPENSION (19565)
One 8-row list in group **p186**, whose y = 0 (window 1) or -344 (window 2): 0x1FF scrolls 0 -> -344, 0x200 back, 10 frames each, no other change. p185 (arrows) and p187 (title) do not move.
| Item | rows 0..7 (SPRING F, R, DAMPER F, R, STABILIZER F, R, RIDE HEIGHT F, R) |
| --- | --- |
| red headings 0xB66..0xB69 (bank 3) | p14..p17 |
| FRONT / REAR labels | p18, p20, p22, p24, p26, p28, p30, p32 (even row F, odd R) |
| values (0x326; rows 6, 7 = v*6 with 0x316 "mm") | p19, p21, ... p33 |
| buttons | p34..p36 |
| knob / saved / range light | p48..p55 / p56..p63 / p64..p71 |
| rows mask / row light group | p180: (`scr+0xA9C` \| `scr+0xAA0`<<4 \| 0x700) / p182 (rows p100..p107, buttons p108..p110) |

- x = `36*(v+5) - 4`; scale x = `(n-1)*4.5 + 1`.
- Row light index: window 1 = `scr+0x994`; window 2 = `scr+0x995` + 4 (buttons 8 + choice).

### 6.8 States 26..30 ALIGNMENT (19566)
| Item | rows 0..3 (TOE F, R, CAMBER F, R) |
| --- | --- |
| headings 0xB6C, 0xB6D | p5, p6 |
| labels F, R, F, R | p7, p9, p11, p13 |
| values | p8, p10 (0x316: the raw value + "mm"); p12, p14 (camber, 3.4) |
| buttons | p15..p17 |
| knob / saved / range light | p25..p28 / p29..p32 / p33..p36 |
| rows mask / row light group | p101: `scr+0xAA4` \| 0x60 / p103 (p57..p60, buttons p61..p63) |

- TOE (display 1 mm per step, scale -10..+10): x = `18*(v+10) - 4`, scale x = `(n-1)*2.25 + 1`. CAMBER (scale -2 deg 30..0): x = `36*(v+10) - 4`, scale x = `(n-1)*4.5 + 1`. Title p106, plates p104, button plates p105.

### 6.9 States 31..42 OTHERS (19567)
One strip in group **p204**: y = 0 / -320 / -624 for windows 1 / 2 / 3; 0x205 (0 -> -320), 0x206 (back), 0x27F (-320 -> -624), 0x280 (back), 10 frames. Arrows p203 and title p205 do not move.
| Row (state) | Heading (bank 3) | Label / value box | Knob / saved / range | x of value v |
| --- | --- | --- | --- | --- |
| 0, 1 (32, 33) brake F, R | p20 0xB76 | p27, p29 / p28, p30 (0x326) | p56, p57 / p65, p66 / p75, p76 | 36v - 4 |
| 2 (34) hand brake | p21 0xB77 | value p31 (0x315, v*10+100) | p58 / p67 / p77 | 36(v+5) - 4 |
| 3 (35) wing | p22 0xB78 | p32 | p59 / p68 / p78 | 36v - 4 |
| 4 (37) steering | p23 0xB79 | p33 | p60 / p69 / p79 | 36(v+5) - 4 |
| 5 (38) balance switch | p24 0xB7B | ON p34 (0x31E), OFF p35 (0x31F) | see below | - |
| 6 (39) balance share | - | p36 (0xB92) | p62 / p72 / p80 | 9v |
| 7 (41) TCS | p25 0xB7C | p37 | p63 / p73 / p81 | 36v - 4 |
| 8 (42) ABS | p26 0xB7D | p38 | p64 / p74 / p82 | 36v - 4 |
| buttons | - | p39..p41 | - | - |

- Rows mask: group p198, m = `scr+0xD8` \| `scr+0xDC`<<4 \| `scr+0xE0`<<7 \| 0xE00 (windows: 4 + 3 + 2 rows; then buttons). A missing wing or an OFF balance gives a grey value; the wing row and the balance share row can be chosen but OK does nothing (pictures).
- Row light group p200: children p113..p117, p118, p119..p121, buttons p122..p124; index = `scr+0x997` / `scr+0x998`+4 / `scr+0x999`+7 (buttons 9 + choice).
- Range lights: brake F, R have x = knob x(min), scale x = `(n-1)*4.5 + 1`. Hand brake, wing, steering, TCS, ABS: **no x write** (package x = 0, the bar origin) and scale x = `36*(min+off) + 4.5*(n-1)`, off = 5 for hand brake / steering, else 0 = 45 (360 px) for their fixed full ranges. Share: the same with `4.5*(n-1)/2` (45).
- Balance share: the knob part is a 16 px sprite scaled 22.5 = an orange bar 180 px wide at x = 9v (v 0..20); v = 10 spans the middle. Text args: `100-5v`, `5v` (FACT, call at 0x2E7214).
- Switch: marks p70 (ON) / p71 (OFF) in group p84: alpha set 1.0 and only the current one shown (`scr+0xBB4` 0 = ON, 1 = OFF), in window 2 or during a change. Edit state 38: highlight group p61 (children p54, p55; child = choice, seq 0x149).
- Brake-rear saved knob (p66) is placed from the **front** saved byte (rec +0x64), as decompiled.

### 6.10 Window arrows (SUSPENSION p185: p0 up (320,104), p1 down (320,336); OTHERS p203 likewise)
The group blinks with seq 0x2B (restarted on each frame that has an input event, `scr+0xC0`). Hidden during page in / out.
| State | p0 up / p1 down |
| --- | --- |
| SUSPENSION 16 / 21 | hidden / shown; shown / hidden |
| SUSPENSION edit states | whole group hidden |
| OTHERS 31 / 40 | hidden / shown; shown / hidden |
| OTHERS 36 | p1 shown, p0 **not written**: hidden when coming from window 1, shown when coming from window 3 |
| OTHERS edit states | unchanged (arrows stay) |

### 6.11 State 43 help (19727, FUN_002E5D30)
- While help is steady the redraw dispatcher ignores state 43: the page, 19557 and 19561 are **not drawn**; only 19727, the top header and the help bar **without text**. During 0x398 / 0x399 the dispatcher substitutes the page state (FUN_002EE890), so the page is drawn under the fading overlay, with its texts.
- p8 "HELP" picture (56,96); p7 title box (56,128) = item name (`scr+0xBDC`, bank 4); p6 help text (56,152), box 528 x 220, message of section 4; backdrop p9..p12 and group p0..p3 (arrow loop 0x39A).
- 0x398: p8 ->0.5, p9 ->0.2, p10..p12 as 19557's p7..p9 (0.6, 1, 0.8), shape p13 scale 0 ->1 in frames 0..10; 40 frames. Texts when steady. Close: 0x399 (10), then the page returns with its row.
- Missing part: p6 = 0xBA8 (with title) + part name + 0xBA9 (wing: 0xBB0); balance on a non-4WD: 0xBAF.

### 6.12 Masks (ctor FUN_002EEB50; drive type = DB+0x2F6, L = part level)
| Mask | Bits |
| --- | --- |
| state 0 `+0xD4` | 0xF, or 8 (rival / special car) |
| torque `+0xA98`, LSD `+0xAC0` | 1 FF, 2 FR / MR / RR, 3 4WD, plus 4; LSD level 0: rows cleared (4) |
| suspension `+0xA9C` / `+0xAA0` | 0xF / 0x1F; no part: 0 / 0x10 |
| alignment `+0xAA4` | 0x1F; no part 0x10 |
| others `+0xD8` | brakes, hand 7, +8 with wing; special car 7; rival 0 |
| others `+0xDC` | 1 (steering), +2 (switch) if 4WD and not rival / special; +4 (share) while the switch is ON (updated each frame, FUN_002E5350) |
| others `+0xE0` | 4, +3 unless rival |

Ranges are stored per row as {value, max+1, min}: suspension -L..L, toe -2L..2L, camber -2L..0; torque / LSD max by level (3.2), level 0 = the single value 2.

### 6.13 Cursor widgets (FACT from their step functions)
| List | Behaviour |
| --- | --- |
| icon row, submenu (FUN_00217D30) | wraps, skips masked items |
| gear rows (FUN_00217090 -> 00214D90) | skips masked rows, **no wrap** |
| torque, LSD, alignment (FUN_00216880) | **clamped** (no wrap, no mask skip): a greyed row can be reached, OK refused |
| SUSPENSION, OTHERS windows (FUN_00216C60) | modulo wrap (turned into window changes), no mask skip in the step function |

A page with every row disabled keeps cursor row 0 (row light on the greyed row); gear without gearbox probably starts on OK (mask 0x780, walker moves to the first set bit: GUESS). The wing row is not skipped (section 8).

## 7. ROM SETTING (screen 0x25)
See `rom_setting.md`.

## 8. Measured in PCSX2_ref (2026-12-24, native matches: all pictures of the pages and changes >= 35 dB)
- Times (original loads; only with `--load-waits on`): OK on TUNE UP -> 40 fade out, 35 black, then SETTING with a 20 fade in. First cursor, name and input 42 after the first picture (icons 29 + 13). CANCEL -> 40 fade out, 27 black, TUNE UP again.
- TUNE UP **always** reads the car again after SETTING (also without a change): the loading ring for about 67, then the car with the turntable at its start (this wait varies by about 10 between runs).
- The title "SETTING" and the name bar are there at once, also when a page goes back: 0x1ED (title fade, end 0.8) is not seen, the title stays at 0.5.
- Help bar: icons and submenu show the text of the new state at once; value pages show it only when steady.
- Window scroll: 12 from the key to the steady window (sequence 10). CANCEL in the first window of OTHERS makes two scrolls (0 -> 1 -> 2, 24). "R1 HELP" stays until the end of the scroll.
- The two arrows blink with 0x2B object **2** (120 long, 1 -> 0.2 -> 1).
- Help page: the page fades over the old one with two shadows above the help bar; when steady the help bar is closed (line at y 412, no room for text).
- OTHERS: the wing row can be reached without a wing. Only its number is grey, OK does nothing. The share row is the same with the switch OFF. While the switch is edited only the ON / OFF mark blinks, not the row light.
- The choice in the button row (OK / CANCEL / DEFAULT) is kept when the cursor leaves the row; a second CANCEL on it does not restart the blink.
- A ride height written with OK is seen on the car in TUNE UP.

## 9. Open
1. Key auto-repeat of the value edits; wrap of the button row.
2. Screens 0x1F / 0x21 that also open 0x26.
3. The rows of a rival car and of the special car were not compared (no such car in the save used).
