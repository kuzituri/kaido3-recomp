# OPTION / GAME OPTION (screen 0x16)

Constructor FUN_002960F0 (vtable 0x3E2790). `scr` = screen object, `sys` = FUN_00313B20(0). Message ids >= 709 are in TOC 19075 (index id - 709).
Marks: FACT (FUN_) = read in the code; GUESS = inferred. Nothing here was seen running.

## 1. Ways in and out (FACT: FUN_002960F0, FUN_00292030)

| Item | Rule |
| --- | --- |
| In | from HOME (0x0C / 0x0D, icon OPTION) or the mode select (GAME OPTION). Previous screen -> `scr+0x260` (the return target). Cursor on item 0, state 0 |
| Back from screen 0x01 | previous screen 1: target = `FUN_0020DAB0()+0x208`, cursor `scr+0x1F9` = `+0x204` (stays on LOAD / SAVE), both volumes applied again from `sys` |
| CANCEL in state 0, target 0x0C / 0x0D | recomputed: `sys[0] == 0` -> 0x0F; else `sys+0xD14 != 0` -> 0x0D, else 0x0C |
| CANCEL, target 0x21 | `sys+0x210F0` (s16) == 0 -> 0x0F, else 0x21 |
| CANCEL, any other target >= 0 | that screen |
| Fade | FUN_0020B7D0(menu, target, **1**) = the 40-frame fade-out (home.md). No page out-animation is waited for (FUN_00294710, `scr+0x258` = 1) |
| LOAD / SAVE | FUN_0020B7D0(menu, 1, **0**) |

Nothing else in the screen depends on where it was opened from.

## 2. Input and cues

Commands (mode_select.md 4.6): 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL, **0x1000 = DEFAULT** (FACT: effect, FUN_00292B70; which button it is: GUESS, not identified).
The focused row's widget gets a command first, then its parents (FUN_0023D0F0). Input handler FUN_00292B70; OK FUN_00292230; CANCEL FUN_00292030; DEFAULT FUN_002919E0; per vsync FUN_00291EB0; leave hook (writes) FUN_00292560.

| Event | Cue FUN_0020CFD0(n) |
| --- | --- |
| cursor or value moved, with or without wrap | 3 (GUESS: argument lost in the decompile; same rule as garage.md 11.3) |
| move blocked (slider at 0 or 15) | 4 |
| key without a meaning for the widget | none |
| OK | 0, except OK ignored in state 7; refused in state 6 = 4 |
| CANCEL | 2 in every state, also where it does nothing |
| DEFAULT in states 1, 2, 4, 6, 8 | 0 |

OK pushes the state left (stack `scr+0x40`, depth `scr+0xC0`); CANCEL pops one. Every cursor starts at 0 (reset when state 0 is left), except `scr+0x1F9` which is kept.

## 3. States

| State | Page | Cursor (byte) | Move / change | OK | CANCEL |
| --- | --- | --- | --- | --- | --- |
| 0 | top menu, 7 items | `0x1F9` 0..6 | **LEFT/RIGHT**, wraps; no UP/DOWN | 0..3 -> states 1, 2, 3, 8; 4, 5 -> screen 1; 6 -> 9 | leave (section 1) |
| 1 | GAME CONFIG | `0x1FA` 0..9 | UP/DOWN wraps; LEFT/RIGHT value, wraps | write, -> 0 | discard, -> 0 |
| 2 | SOUND CONFIG | `0x205` 0..2 | UP/DOWN wraps; LEFT/RIGHT: sliders clamp, WINDOW wraps | write, -> 0 | restore volumes, -> 0 |
| 3 | KEY CONFIG: device | `0x213` 0..2 | UP/DOWN wraps | device 0 -> 4, 1 -> 5, 2 -> 6 | -> 0 |
| 4 | CONTROLLER (2 rows) | `0x214` 0..1 | UP/DOWN; LEFT/RIGHT ON/OFF | -> 6 (writes nothing yet) | -> 3 |
| 5 | GT FORCE menu | `0x217` 0..1 | UP/DOWN, skips disabled | 0 -> 6, 1 -> 7 | -> 3 |
| 6 | button assignment | rows `0x234` (pad 1), `0x238` (pad 2) | UP/DOWN row, LEFT/RIGHT button; each pad moves its own column | write; device 0, 2 -> 3, device 1 -> 5. Refused (cue 4) while `scr+0x248` != 0 (same button twice) | discard, -> previous |
| 7 | wheel calibration dialog | - | - | ignored | ignored |
| 8 | VIEW CONFIG | `0x21C` 0..1 | UP/DOWN; LEFT/RIGHT value, wraps | write, -> 0 | discard, -> 0 |
| 9 | YES / NO "reset all?" | `0x250`, starts 0 = **YES** | UP/DOWN | YES -> 10, NO -> 0 | only moves the cursor to NO |
| 10 | notice "reset done" (one OK) | - | - | **applies ALL DEFAULT**, -> 0 | state does not change |

State 7: leaving state 5 starts it (FUN_00295E70); it ends by itself when the wheel reports done (FUN_00295D60) and returns to 5.

## 4. Rows

### 4.1 State 0 (FUN_002944E0)
Item name = message 0xA9F + i in text box 0x18 of 19655; help = 0xAA6 + i: GAME CONFIG, SOUND CONFIG, KEY CONFIG, VIEW CONFIG, LOAD SYSTEM DATA, SAVE SYSTEM DATA, ALL DEFAULT.

### 4.2 GAME CONFIG (FUN_00294110; write FUN_00292560). Help = 0xABC + row. All s32 except row 9
| Row | Label msg | `sys` | Values (widget index 0, 1, 2) | Stored |
| --- | --- | --- | --- | --- |
| 0 VIBRATION | 0xAAD | +0x21D64 | ON (0x31E), OFF (0x31F) | **1, 0** |
| 1 COURSE PICT | 0xAAE | +0x21D58 | ON, OFF | 1, 0 |
| 2 COURSE GUIDE | 0xAAF | +0x21D54 | ON, OFF | 1, 0 |
| 3 COURSE BAR | 0xAB0 | +0x21D50 | ON, OFF | 1, 0 |
| 4 METER | 0xAB1 | +0x21D60 | ON, OFF | 1, 0 |
| 5 CAUTION BAR | 0xAB2 | +0x21D4C | ON, OFF | 1, 0 |
| 6 BACK MIRROR | 0xAB3 | +0x21D44 | ON, OFF | 1, 0 |
| 7 GHOST | 0xAB4 | +0x21D5C | ON, OFF | 1, 0 |
| 8 MISSION | 0xAB5 | +0x21D40 | AT (0xAB7), MT (0xAB8) | AT = 1, MT = 0 |
| 9 CA SIGN | 0xAB6 | +0x21D48 u8 | MAN (0xAB9), WOMAN (0xABA), SE (0xABB) | 0, 1, 2 |

Vibration: no test pulse was seen in the functions read (GUESS: none).

### 4.3 SOUND CONFIG (FUN_00293DF0). Help = 0xAD4 + row
| Row | Label | Value | `sys` | Write |
| --- | --- | --- | --- | --- |
| 0 BGM VOLUME | 0xACF | 0..15, step 1 | +0x21D6C u8 | to `sys` every vsync in state 2; FUN_001D76E0(v) when it moved |
| 1 S.E. VOLUME | 0xAD0 | 0..15 | +0x21D6D u8 | same, FUN_001D7450(v) |
| 2 WINDOW | 0xAD1 | CLOSE (0xAD2), OPEN (0xAD3) | +0x21D70 s32 | 0 = CLOSE, 1 = OPEN, on OK only |

CANCEL puts both volumes back to the values held when state 0 was left (`scr+0x211`, `+0x212`). Volume curve: see sound.md.

### 4.4 VIEW CONFIG (FUN_00292F70). Help = 0xACA + row. Written on OK
| Row | Label | Values | `sys` | Default |
| --- | --- | --- | --- | --- |
| 0 VIEW | 0xAC7 | DRIVER'S (0xACD), BEHIND (0xACE) | +0x21D68 u8 0, 1 | 0 |
| 1 VIEW POINT | 0xAC8 | 5 steps shown as 1..5 (number format = message 0x326) | +0x21D69 u8 0..4 | 2 |

Both values pick preview picture: object 0x1E of 19660 gets UV frame 8 + VIEW POINT.

### 4.5 KEY CONFIG
State 3: CONTROLLER (0xAD8), GT FORCE (0xAD9), GT FORCE PRO (0xADA); help 0xADB + i; object 0x1E of 19656 = frame 6 + i.
State 4 (FUN_002938F0; help 0xAE0 + row). Loaded from player 1; written to **both** players (second at +0x58), only on OK in state 6 with device 0:

| Row | Label | `sys` (P1, s32) | ON / OFF stored | Default |
| --- | --- | --- | --- | --- |
| 0 RIGHT ANALOG STICK | 0xADE | +0x21DC8 | 1 / 0 | OFF |
| 1 D/A SET UP | 0xADF | +0x21DC4 | 1 / 0 | ON |

State 5 (FUN_002936F0): KEY CONFIG (0xAE2), CALIBRATION (0xAE3, alpha 0.3 and skipped unless the wheel is ready: FUN_00295F60, object 1 of 19662). Help 0xADB + device on row 0, 0xAE4 on row 1.

State 6 (FUN_00293460 draw, FUN_00293240 marks, FUN_00291670 load, FUN_00292560 store). Help 0xAF2, or 0xAF3 while a duplicate exists. Two columns (pad 1, pad 2).
Saved map: 26 bytes per device and player, **index = physical input slot, byte = function id** (0x1A = none). P1 at `sys`+0x21D74 (controller), +0x21D8E (GT FORCE), +0x21DA8 (PRO); P2 = +0x58.
Work copy: one **button code** per row and player (`scr+0x21F + 10*p + row`, 10 = none).

| Device | Rows: label (function id) | Allowed codes | Slots loaded |
| --- | --- | --- | --- |
| 0 controller, 10 rows, labels 0xAE7 + row | ACCEL(8), BRAKE(9), SIDE BRAKE(13), SHIFT UP(11), SHIFT DOWN(10), BACK(7), VIEW CHANGE(6), BACK VIEW(15), PASSING(12), LIGHT ON/OFF(14) | 0..9; ACCEL and BRAKE not 6, 9 | 6..15 |
| 1 GT FORCE, 9 rows, labels 0xAE9 + row | SIDE BRAKE(13), SHIFT UP(11), SHIFT DOWN(10), BACK(7), VIEW CHANGE(6), BACK VIEW(15), PASSING(12), LIGHT(14), PAUSE(1) | 10..16 (10 = none) | 0..15 |
| 2 GT FORCE PRO, 8 rows | as device 1 without LIGHT and PAUSE | 0..6 | 0..15 |

| Code -> slot (FUN_00290F00) | Slot -> code when loading (FUN_002910D0) |
| --- | --- |
| device 0, 2: code 0..9 -> slot 6, 9, 7, 8, 10, 12, 14, 11, 13, 15 | the inverse |
| device 1: 10 -> none, 11 -> 6, 12 -> 7, 13 -> 0, 14 -> 1, 15 -> 10, 16 -> 11 | slot 0, 1, 6, 7, 10, 11 -> 13, 14, 11, 12, 15, 16; slot 9 -> 10 |

The button picture of a row is UV frame 0x12 + code (objects 2 + row for pad 1, 0xC + row for pad 2; duplicates also show 0x48 + row / 0x66 + row). Which physical button a slot is: not decoded (GUESS: the pictures tell).
Store: each assigned function goes to its code's slot, the same function is removed (0x1A) from every other slot (FUN_00292560).
Defaults (FUN_0022C190 + FUN_00157230): slot i = function i, except GT FORCE slots 0, 1, 6, 7 = 6, 13, 1, 7 and PRO slots 8, 9 = 0x1A.

### 4.6 DEFAULT and ALL DEFAULT (FACT: FUN_002919E0, FUN_00157230 and FUN_001571D0 / 1F0 / 200 / 160)
No DEFAULT row exists. Command 0x1000 changes the work copies of the page only (CANCEL still discards): state 1 all ON / AT / MAN; state 2 volumes 15 / 15 (applied at once), WINDOW CLOSE; state 4 as the table; state 6 the current device's map of that pad (pad 2 has its own button); state 8 DRIVER'S, point 3.
Messages 0xAC6 / 0xACC ("reset the settings of this page") exist; no code path read shows them (GUESS: the button hint is a picture).
ALL DEFAULT (OK in state 10) writes all of the above into `sys` for both players and applies the volumes.
This screen has no screen-position row and none of the functions read touches `sys+0xCE0` (manual rank).

## 5. LOAD and SAVE
OK on item 4 / 5 calls screen 1 with `scr+0x1F9` = 4 (load request) / 5 (save request, FUN_00369180). SAVE is ported too (save_system_data.md). Both keep state 0 on the stack. `FUN_0020DAB0()+0x204/+0x208` are read by the screen 1 constructor (section 11.1); where OPTION fills them was not read (GUESS: the screen switch).

## 6. Packages, draw order, sequences

Instance id -> TOC (table 0x3C3BE0, 12 bytes per id; loaded list at 0x3C56F0, FUN_00295C90).

| Id | TOC | Use | In / out sequence (length) |
| --- | --- | --- | --- |
| 0x186 | 19654 | backdrop and title | 0x2EB once (60), then 0x2EC loop (152); only on entry; skipped to the end when back from screen 1 |
| 0x187 | 19655 | top menu | 0x321 (41) in, 0x322 (41, second in track), 0x323 (17) out |
| 0x189 | 19657 | common layer of states 1..8 | none started here |
| 0x190 | 19735 | hint on states 1, 2, 4, 8 | 0x3A7 loop (66) |
| 0x18A | 19658 | GAME CONFIG | 0x324 (20) / 0x325 (16) |
| 0x18B | 19659 | SOUND CONFIG | 0x326 (22) / 0x327 (12) |
| 0x18C | 19660 | VIEW CONFIG | 0x329 (22) / 0x32A (14); 0x3A7 |
| 0x188 | 19656 | KEY CONFIG device | 0x32B (20) / 0x32C (14) |
| 0x18D | 19661 | CONTROLLER | 0x32D (20) / 0x32E (14) |
| 0x18E | 19662 | GT FORCE menu | 0x32F (14) / 0x330 (14) |
| 0x18F | 19663 | button assignment | 0x331 (20) / 0x332 (16); loops 0x3A7 (slot 3), 0x3A5 (slot 4, 66) |
| 6, 7 | 19306, 19307 | dialogs: notice (states 7, 10), YES / NO (state 9) | dialog engine (FUN_0021CDA0 / 0021D2C0) |
| 0, 19241 | 19301, help bar | header and help (FUN_00227760) | GUESS: as on other menus |

Sequence numbers are motion-bank entries (TOC 19297); they are not the message ids with the same value.
Order each frame (FUN_00295960): 19654; 19657 (states 1..8); 19735 (1, 2, 4, 8); the page; a dialog on top.
State enter FUN_00295000 starts the "in" sequences, FUN_00294BC0 waits for them, FUN_00294710 waits for the "out" sequence of the page left.
Page texts, highlight and hint are refreshed only when the menu is steady (FUN_0020B6D0 != 0), i.e. after the in-animation.

## 7. Text boxes, highlight, sliders

Box numbers are per instance; kind, font and position come from the package. Alpha is the package's.

| Page | Boxes |
| --- | --- |
| 19658 | row r (0..8): value A 3r, value B 3r+1, label 3r+2; CA SIGN 0x1B, 0x1C, 0x1D, label 0x1E |
| 19659 | 0 BGM number, 1 label, 2 S.E. number, 3 label, 4 CLOSE, 5 OPEN, 6 label |
| 19660 | 0 VIEW, 1 DRIVER'S, 2 BEHIND, 3 VIEW POINT, 4..8 digits 1..5 |
| 19656 / 19661 / 19662 | 0..2 names / row r: 3r, 3r+1, 3r+2 label / 0, 1 |
| 19663 | row labels from box 0x2A |

Colour bank of a choice: **3 = selected, 0 = not** (FUN_00222150 / 00221E90). Labels use the box's own colour.

Show = FUN_00222260, hide = FUN_002222B0 (object flag 8).

| Page | Cursor-row object (shown for the row) | Selected-value marks | Highlight set-up FUN_00221590 (first object, count) |
| --- | --- | --- | --- |
| 19655 | - | - | 0x1B, 7 |
| 19658 | 0x6F + row | 0x29 + 2*row + value (CA SIGN 0x3B..0x3D) | 0xA2, 10 |
| 19659 | 0x46 + row | WINDOW 0x10 / 0x11 | 0x56, 3 |
| 19660 | 0x25 + row | VIEW 0x0B / 0x0C; VIEW POINT 0x0D + v | 0x30, 2 |
| 19656 / 19661 / 19662 | - / 0x1C + row / 0x10 + row | - / 8, 9 and 10, 11 / - | 0x1C, 3 / 0x27, 2 / 0x1B, 2 |
| 19663 | 0x84 + row (pad 1), 0xA2 + row (pad 2); 0xD7, 0xD8 per pad | - | 0xD7 and 0xD8, 10 each |

The highlight is selected with FUN_00220E50(list, index, 4) and runs per frame by FUN_00220CE0. Page title picture: object 1 of 19658 / 19659 / 19660 = UV frame 1 / 3 / 4.

**Volume sliders** (FUN_00293B70; BGM: knob object 0x33, group 0x37, segments from 0x15; S.E.: 0x35, 0x38, 0x24):
property 0x17 of the knob object = value; property 0xF (alpha) of the group and segments = 1.0; segment count = parts of group 0x37 / 0x38.
Show all segments, then hide those with index < value - 1 (value 0 and 1: none), and loop sequence 0x328 (30) on segment max(value - 1, 0).
GUESS: hidden segments uncover the lit bar underneath. When the cursor row is a volume with value > 0, FUN_00222720 steps a further sequence.

## 8. Tables in the executable
| Address | Content |
| --- | --- |
| 0x3C3BE0 | instance id -> TOC |
| 0x3C56F0 | s16 list of the screen's instances, ends with -2: 0..9, 0x25..0x27, 0xF7, 0xF1..0xF6, 0x143, 0x186..0x18F, 0x196, 0x190 |
| 0x3C68A8 | command -> widget method |

All texts are messages; the key tables are code (section 4.5).

## 9. Open
- Calibration (FUN_00145D20 / 00146400 / 00147940) beyond start and end; wheel detection.
- Cue argument for moves (see section 2).
- Text box kinds, positions and alpha: read from the packages; not listed here.
- How the race uses `sys+0x21D40..0x21D70` and the key maps (only the offsets and meanings above are from this screen).

## 10. Measured in PCSX2_ref (native `option_*`, all compared pictures 42 dB or better)
- Command 0x1000 (DEFAULT) is R1. OK = cross / circle, CANCEL = triangle / square.
- The backdrop starts once, when the screen opens: 0x2EB (60) and the loop 0x2EC (153 frames) together; the menu takes input after these 60 frames, later (back from a page) after its own 41.
- A page change: the old page plays its out sequence, 2 frames later the new page is there (hard cut, also of 19657 and the help text). The menu plays 0x321 and 0x322 each time it comes back.
- The help bar with its text is open all the time; in the dialogs it is open without a text. Texts, golden lights and the bright row bar appear at the end of the in sequence.
- The blink (sequence 0) restarts when the cursor moves, not when a value changes or with DEFAULT.
- Golden lights: menu 19655 parts 9..15; device list 19656 groups 12..14; 19658 parts 41..61; 19659 groups 18, 19 and parts 16, 17; 19660 parts 11..17; 19661 parts 8..11.
- Dialogs: question 0xAE5 in 19307 (sequences 0xA / 0xB), notice 0xAE6 in 19306 (sequences 8 / 9, text box part 17).
- Sprites of kind 4 repeat their picture at its own size (19658 parts 73, 76: 8 x 32 = 256, although the sprite says 254).
- First picture 62 frames after OK in HOME (load time of the PS2, varies by some frames from run to run); back in HOME 40 + 22 frames after CANCEL.

- Physical buttons (from the pictures of the page): code 0..9 = triangle, square, circle, cross, L1, L2, L3, R1, R2, R3 (slots 6, 9, 7, 8, 10, 12, 14, 11, 13, 15).
- State 6: button pictures, "1P" / "2P" and the device title stand from the first frame on; both DEFAULT hints blink together with 0x3A7.
- From the mode select (GAME OPTION): first picture 57 frames after OK, back 40 + 12 frames after CANCEL, with the cursor on GAME OPTION.

Not in the native version: state 7 (calibration, needs a wheel). GT FORCE pages are built from the packages and not compared with a picture.

## 11. LOAD (screen 0x01, read only)

Static analysis (no emulator run). FACT / GUESS / OPEN as marked.

### 11.1 Entry (FACT)
OPTION item 4 -> screen 0x01 with `scr+0x1F9` = 4. Ctor FUN_00369180: previous screen 0x16 -> job `{op = 1 (read), file 0 = BISLPM-66022-SYS.00, destination = sys (FUN_00313B20(0)), size 0x21E28}`, started by FUN_0033F380. (Other previous screens: -1 = boot, op 0; 0x2F = car data; the rest take op and file from `*0x500220+0x19` = FUN_0031CE30.) The constructor stores `FUN_0020DAB0()+0x1F9` / `+0x260` into its own `+0x204` / `+0x208`.
The state byte is read with FUN_00313D60(job); each new state is shown at least 1 frame, state 5 at least 60 (FUN_00313C60).

### 11.2 States and messages on this path (FACT: FUN_003694B0, 0x33D580, 0x33E110, 0x33DB20, 0x33DA00)

| State | Msg | Text | Buttons | Next |
|---|---|---|---|---|
| 2 | 0x40F (empty) | card being detected | | 5; no card -> 9 |
| 5, 6, 7 | 0x413, 0x414, 0x415 | checking the card, do not remove | | 0x0D, or an error |
| 8 | 0x416 | LOAD failed (failure while in state 7) | OK | leave |
| 9 | 0x417 | no card in slot 1 | OK | leave |
| 0x0A / 0x0B | 0x418 | the file does not exist | OK | leave |
| 0x1A | 0x428 | the file is broken (slot marked broken) | OK | leave |
| 0x24 | 0x43E | the file is broken (card status 3) | OK | leave |
| 0x0D | 0x41A | LOAD <file> from the card? | YES / NO, cursor **NO** | YES -> 0x12; NO -> leave |
| 0x12 | 0x420 | loading, do not remove | | 0x13, 0x1B or 0x14 |
| 0x13 | 0x421 | LOAD finished | OK | leave |
| 0x1B | 0x429 | LOAD failed, the file is broken: **size or CRC mismatch** (FUN_0033CE40 sets no success flag, FUN_0033DB20) | OK | leave |
| 0x14 | 0x422 | LOAD failed: card read error (FUN_0033DA00) | OK | leave |

- Messages are 16 px font text (TOC 19069 GUESS; the port's boot screen uses 19068), with `<fffb>` = file name text and `<fffa>` = slot number; per-message argument code at PTR_003DEF00[msg-0x411].
- "Leave" = state 4 -> state 1: the screen calls FUN_0033EFC0 with its auto-exit argument set, so the question 0x411 (end LOAD?) is skipped (FACT: FUN_0036A4F0 passes 1 as the fifth argument; FUN_0033EFC0 then turns state 4 into 1).
- Confirm mask of the job: 0x1000180 (translated pad bits). The YES/NO cursor (job+0x6C, 1 = YES) moves with the masks 0x400004 / 0x800008 / 0x2000240 (GUESS: the d-pad). Cues in the screen: OK 0, cancel 2 / 4, move 3.

### 11.3 What is replaced in RAM (FACT: FUN_0033CE40)
1. The file is read into a temporary buffer of 0x21E28 bytes (138,792 = the whole payload).
2. The size in the file header must match; CRC16 (table 0x3C79C0, init 0xFFFF, MSB first) over the payload must equal the header word +0xC, 0x2000 bytes per frame.
3. Only then the buffer is copied over `sys`, 0x2000 bytes per frame.

So all of `sys` is replaced (profile, cars, day, mail, options at +0x21D40, ...); a failed load leaves it untouched. GUESS: no fix-up pass afterwards (none seen; the lists use indices).

### 11.4 Return
State 1 and the job closed -> FUN_0020B7D0(menu, 0x16, 0) (no fade-out) with cue 0. OPTION restores its cursor from the saved values, applies both volumes from the new `sys` (section 5 / entry), and keeps its own way back (`FUN_0020DAB0()+0x208`). GUESS: the HOME reached on leaving OPTION is the one OPTION was opened from, even if the loaded day/night differs.

### 11.5 Screen resources
List of screen 1: common instances + 0x186..0x190 (TOC 19654..19663, 19735) and 0x196 (TOC 19669, the dialog panel; text object 0x40, YES 0x2C7, NO 0x2C8, OK 0x318; button frames 0x18 / 0x19 / 0x1A).

### 11.6 Port and captures
The port has the boot form of this screen only (load_scene.*: TOC 19654 / 19669, font 19068). Missing: the dialog states, YES/NO, reading the card file on request with CRC check, replacing the profile in memory, the return to OPTION.
Captures (PCSX2_ref; LOAD only reads): OPTION, cursor on LOAD (item 4), OK -> wait for 0x0D; NO first (check the highlight), then again with YES -> 0x12 / 0x13. Never choose item 5 (SAVE). OPEN: layout and timing of the dialog, the exact cue of each step.

### 11.7 Layout and motion (package read; times measured in PCSX2_ref)
Panel 19669, font 19068 (22 px lines). Parts of its root:

| Part | What |
| --- | --- |
| 68 | the panel (children 60 dots, 61 title picture, 62 frame, 63 backdrop); sequence 0x2FA in (panel 0..15), 0x2FB out (panel 10..24); both 30 long |
| 61 | title: frame = its own (20) for LOAD |
| 67 | the button plates: children 24 (YES, y 0), 25 (NO, y 32), 26 (OK, y 8) |
| 66 | the golden lights over them: children 12 (YES), 13 (NO), 14 (OK); alpha blinks like the light of the menu |
| 65 | the button texts: boxes 0 (YES 0x2C7), 1 (NO 0x2C8), 2 (OK 0x318), Latin font, centred |
| 64 | the message box: x 56, y 142, 528 x 132; lines centred, the block of lines centred vertically |
| 60 | the six dots, only while loading (state 0x12): sequence 0x396 once (30, fades them in), 0x2FD loop (150). Properties 76, 92, 108 of a shape (parts 28, 30, 32, 34, 36, 38) = red, green, blue 0..255 of the whole shape |

- The backdrop 19654 goes on without a break; the title and the bar of OPTION and the help bar are not there while the panel is.
- `<fffb>` = the name of the file (message 0x432), `<fffa>` = the digit 1.
- OK on LOAD: the light and the item name go, the menu plays its out sequence; 2 labels later OPTION and the help bar are gone and the panel plays 0x2FA. The text appears when 0x2FA has ended.
- The checking text (0x413) stays about 35 labels after the panel is open, then the question (0x41A), NO lit.
- NO: text, buttons and light go at once, 0x2FB plays, then OPTION comes back as from one of its pages: menu in sequence, cursor on LOAD, help bar at once.
- YES: the loading text (0x420) with the dots, about 55 labels; then 0x421 with OK. OK leaves as NO does.
- No fades to black anywhere. The panel does not close between its messages; the buttons change with the message.
- Compared: 40 dB or better without the last picture row. Row 447 shows the colour of row 0 in the original (its copy reads past the picture; no help bar covers it here); the native picture goes on to the bottom.
