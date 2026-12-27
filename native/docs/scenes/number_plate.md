# TUNE UP: NUMBER PLATE (screen 0x15)

Static analysis only. FACT = seen in code or data, GUESS = inference; statements not marked GUESS or OPEN are FACT. Screen frame, fades, popups, UI packages, motion bank and message
functions: see parts_library.md, rom_setting.md, setting.md, tune_up.md.

The player picks a plate type, flash design or not, and six characters. **No memory-card write** (the car record is changed in RAM only;
no call to the card function from this screen's code; indirect calls not followed).

## 1. Entry, exit, resources

| Item | Value (FACT) |
|---|---|
| From | TUNE UP (0x2C) row 3 (name msg 0xB17 "NUMBER PLATE"), 40-frame fade. Refused only when `rec+0xC4 >= 3`: TUNE UP popup, msg 0xB1F ("RIVAL CAR ...") |
| Back | screen 0x2C with a 40-frame fade |
| Ctor / vtable | `FUN_00347FB0` / 0x3E2F80 |
| Methods | build 34C1E0, leave hook 34CB80, update 34CFC0, redraw 34C110 (state 0 -> 349860, 1 -> 3495D0, 2/3 -> 349200), state-enter 34B970, in-poll 34B550, out-poll 34B1E0, OK 34C720, CANCEL 34C290 |
| Instances | common, 0x143, and 0x125..0x12A = TOC 19518..19523 |
| 3D | screen kind 2 (GARAGE layer) selected, but no redraw function calls the 3D hooks: **no car is drawn** (capture to confirm). The plate here is 2D UI |

## 2. Data

| Car record offset | Meaning |
|---|---|
| `+0x08` | model id (decides the car class) |
| `+0xBC` u8 | plate type |
| `+0xBD..+0xC2` | six glyph codes |
| `+0xC4` u8 | car kind; >= 3 is refused |

The screen works on a copy of the current car record (commit copy at `scr+0x2D8`, so plate type = `scr+0x394`). Record init (`FUN_00186080` -> 0x35C960): type 0 (no plate), six glyphs 10 (blank).
`FUN_003273F0` copies type and glyphs from a preset car data record.

Car class (`scr+0xC3`, from the model id): 2 = ids 1, 0x81 (MIDGET, CARRY); 1 = ids 2,3,4,6,0x17,0x65,0x66,0x82..0x84,0x86 (other kei cars);
0 = all others.

| Class | Start state | Type cursor start | Selectable types (locked) |
|---|---|---|---|
| 0 | 0 type list | 3 (fixed, not the car's current type) | mask {2,3,7,8} |
| 1 | 1 flash choice | 4 | type 4 only |
| 2 | 2 character entry | 1 | type 1 only |

Unlock (full list): `sys+0x08 == 1` or any of bits 0..2 of `sys+0xCD4`. Then every car starts in state 0 with cursor 3 and mask =
types 1..4, 7..17 (0x3FFFF without bits 0, 5, 6).
* `sys+0x08` is set by a button-sequence matcher (`FUN_00229A70`, then cue 5) on HOME-type screens: a cheat-code flag (FACT; home.md guesses
  "first-visit stinger", which is wrong).
* `sys+0xCD4` bits 0..2 are set by `FUN_00233A90` for event reward kinds 11, 10, 12 (GUESS: event rewards).

## 3. State machine

Cues: OK 0, CANCEL 2, move 3, refused / no change 4. Menu state = `scr+0xC0` at start. State changes have no fade.

| State | Cursor | Keys | OK | CANCEL |
|---|---|---|---|---|
| 0 type list | `scr+0xC1` | LEFT/RIGHT over the mask, wraps (`FUN_00217D30`) | type 3 or 4 -> 1; else -> 2 (cursor to row 0 col 0) | from 0x2C: back to TUNE UP. From 0x1F/0x2D/0x2E/0x14: refused (cue 4) |
| 1 flash choice | `scr+0xC2` 0 FLASH DESIGN, 1 NO FLASH DESIGN | LEFT/RIGHT, wraps | -> 2 | pop (class 1 locked from 0x2C: back to TUNE UP; same case from 0x2D/0x2E/0x14: refused). Type 5 -> 3, 6 -> 4 |
| 2 characters | row `scr+0xC8` 0..4, column `scr+0xCC` | UP/DOWN rows wrap, LEFT/RIGHT wrap (13 columns, row 3 has 11); pad command 0x40 jumps to row 4 | type the key / delete / END -> 3 | section 3.1 |
| 3 confirm popup | `scr+0xC4` 0 YES, 1 NO | UP/DOWN, wraps | YES: leave (section 4). NO: back to 2 | only moves the cursor to NO (no state change) |

`scr+0xC4` is 0 from the ctor and is not reset when state 3 is entered: after a NO, the next popup opens on NO.
The column is shared by all rows (clamped to 10 on row 3).

### 3.1 Character entry

| Row | Keys -> glyph code |
|---|---|
| 0, 1 (26 cells) | A..Z -> 12..37 |
| 2, cols 0..9 / 10..12 | digits 0..9 -> 0..9 / symbols 48..50 |
| 3, cols 0..8 / 9 / 10 | symbols 51..59 / blank (10) / delete |
| 4 | END button |

(Code of a cell: index = col + 13*row; index < 26: index+12; < 36: index-26; < 48: index+12; else 10. `FUN_00347ED0`.)

* Position `scr+0xD0` starts at 0; the glyphs start from the record. Typing writes `glyph[pos]` and advances. At position 5 it writes
  `glyph[5]` and jumps to END (position stays 5).
* Delete (and CANCEL while position > 0): blank `glyph[current position]`, then step back.
* CANCEL at position 0: blank `glyph[0]`, then leave the state (class 2 locked: from 0x2C back to TUNE UP, from 0x2D/0x2E/0x14 refused).
* An empty or partial plate is accepted.

## 4. Commit (leave hook 34CB80, only when leaving state 3 towards another screen)

1. Type remap from cursor and flash choice: type 3 -> 5 (flash) or 3; type 4 -> 6 (flash) or 4; others unchanged.
2. Write type and glyphs into the working record, then store the whole 0xD8 car record back (list at `sys+0xD74` when `sys+0x387C != -1`,
   else `sys+0x3880`). Net change: `rec+0xBC..0xC2`. No cost, no other effect. CANCEL and NO store nothing.

Destination after YES, by previous screen: 0x2C -> 0x2C; 0x1F -> 0x1F (only the screen's own plate copy is updated); 0x2D -> 0x27;
0x2E / 0x14 -> 0x27 or 0x0C depending on a pending event record. 0x2D/0x2E/0x14 are new-car flows (the screen edits the last owned car);
these entries are not fully studied.

## 5. Layout

All states: help line below; header only when `scr+0x39C != 0`.

| State | Instances drawn, in call order (TOC) | Help msg | Redraw also steps |
|---|---|---|---|
| 0 | 0x125 (19518), 0x126 (19519), 0x127 (19520) | 0xDD4 | 0x125 slot 3 (loop), 0x126 slot 2 |
| 1 | 0x125, 0x126, 0x127, 0x129 (19522) | 0xDD5 (flash) / 0xDD6 (no flash) | 0x125 slot 3 |
| 2 | 0x125, 0x126, 0x128 (19521): keyboard over the plate row | 0xDD7 | 0x125 slot 3 |
| 3 | popup 0x12A (19523), then as state 2 | question 0xDD8, 0x2C7 YES, 0x2C8 NO | 0x125 slot 3 |

Help and question texts are Japanese. In state 3 the popup draw call comes first; its on-screen layer order needs a capture.

| Package | Content |
|---|---|
| 19518 | p4 240x224 at (200,88) a 0.5; groups 0 (y 216, a 0.2), 1 (y 236, a 0.3); shape p7 |
| 19519 | group 0 (24,248): arrows p0, p1 32x32 at x 0 / 560. Group 5 (48,136): four plate slots (groups 10..13) at x 58, 264, 474, 650, scale .68, **1**, .68, .68 = previous, current, next, extra (used while moving, see below). Blink object 0xE |
| 19520 | p0 416x32 at (24,352) a 0.5 |
| 19521 | keyboard: group 0 (64,184) 512x160 board; group 1 keys p2..p51, 32x32, step 40, 13 per row (row 3: 11), p52 END 96x40 at (208,160); group 2 row bars a 0.5; group 3 (228,146) six 32x8 caret marks, step 32; group 4 (328,122) six 480x280 character sprites, x -84..76 step 32 |
| 19522 | two 112x112 frames; text boxes p5 at (96,272) msg 0xDDB "FLASH DESIGN", p4 at (320,272) msg 0xDDC "NO FLASH DESIGN" |
| 19523 | question box p33, YES p34 (256,261), NO p35 (256,293) |

Plate slots of 19519 (previous / current / next / extra):

| Object (size) | Gets | Objects |
|---|---|---|
| plate, 208x112 | picture of the type (`FUN_00349150`) | 3 / 5 / 7 / 9 |
| overlay, 192x64 at (12,10), fixed picture 1 | CLUT bank of the type (`FUN_003490C0`) | 2 / 4 / 6 / 8 |

* Plate picture per type (`FUN_00349150`, table 0x3DE6B0): types 1..6 -> 5, 4, 6, 7, 6, 7; types 7..17 -> type + 1.
* CLUT bank per type (`FUN_003490C0`, table 0x3DE660): types 1..17 -> 3,0,1,2,1,2,2,2,0,0,0,2,2,2,0,0,2.
* State 0 carousel (`FUN_0021FE30`, init `FUN_002202A0`, 18 entries). Offsets count allowed (masked) types and wrap. Objects are
  plate / overlay pairs 3/2, 5/4, 7/6, 9/8:

| Carousel | Base type | 3/2 | 5/4 | 7/6 | 9/8 | Motion |
|---|---|---|---|---|---|---|
| at rest | type cursor `scr+0xC1` | -1 | 0 | +1 | not set | - |
| moving to next | item before the move (widget +0x90; flag +0x98) | -1 | 0 | +1 | +2 | 0x1AA |
| moving to previous | same (flag +0x94) | -1 | 0 | +1 | -2 | 0x1A9 |
* State 2: key highlight = object col + 13*row (0x32 for END) (`FUN_00220E50`, object 0x47); caret on object 0x49 at the position;
  six character sprites in object group 0x4A: picture from glyph g (`FUN_00347E70`): g < 10 -> g; 12..37 -> g-2; 10, 11 and 38..47 -> 48;
  g >= 48 -> g-12. Bank = the type's bank.
* State 1: the current slot shows the type under the type cursor (object 5 picture, 4 bank); highlight object 6 of 19522.

## 6. Motion

Leaving the screen has no exit animation: the out-poll steps only for changes between states of this screen, so only the fade runs.

Slots per instance: 0x125: 0=0x1A0, 1=0x1A1, 2=0x1A2, 3=0x1A5 (loop), 4=0x1A3. 0x126: 0=0x1A6, 1=0x1A8, 2=0x2B (looping blink of object 0xE, 120 frames, `FUN_002227C0`), 3=0x1A7, 4=0x2AC,
5=0x2AD, 6=0x2AE, 7=0x2AA, 8=0x2AB. 0x127: 0=0x1AB, 1=0x1AC. 0x128: 0..3=0x1AD..0x1B0, 4=0x2C9, 5=0x2CA.
0x129: 0=0x1B1, 1=0x1B2. 0x12A: 0=0x2A8, 1=0x2A9.

State-enter (34B970), slots assigned. "First" = no previous state (screen entry).

| State | First only | Always | By previous state |
|---|---|---|---|
| 0 | 0x125: 0..3 | 0x126: 0,1,5,6,7,8, blink object 0xE (seq 0x2B); 0x127: 0,1; 0x128: 4,5; carousel init | - |
| 1 | 0x125: 0..3 | 0x126: 0,1,3,4,5,6,7,8, blink; 0x129: 0,1; highlight on 0x129 | - |
| 2 | 0x125: 0..3; 0x128: 4,5 | 0x127: 0,1; 0x126: 0,1,5..8, blink; 0x125: 2,4; 0x128: 0..3; key and caret highlights | from 1: 0x126 5,6 again; from 0: 7,8 again |
| 3 | - | 0x12A: 0,1; highlight | - |

The blink is hidden when the mask is empty (`scr+0x1FC == 0`, the locked classes 1 and 2).

In-poll (34B550), slots stepped until done:

| Entering | From 0 | From 1 | From 2 | From 3 | First |
|---|---|---|---|---|---|
| 0 | - | 0x125:2, 0x126:0 | 0x125:2, 0x126:0, 0x127:0 | - | 0x125:0, 0x126:0, 0x127:0 |
| 1 | 0x129:0, 0x126:3 | - | 0x129:0, 0x127:0, 0x126:5 | - | 0x125:0, 0x129:0, 0x127:0, 0x126:3 |
| 2 | 0x128:4, 0x128:2, 0x126:7 | 0x128:0, 0x128:2 | - | nothing | 0x125:0, 0x128:4, 0x128:2, 0x126:7 |
| 3 | 0x12A:0 for any previous state | | | | |

State 0 shows object 0xE of 0x126 when its in-poll is done.

Out-poll (34B1E0):

| Leaving | To 0 | To 1 | To 2 | To 3 |
|---|---|---|---|---|
| 0 | - | 0x126:1; hide 0xE | 0x126:1, 0x127:1; hide 0xE | - |
| 1 | 0x129:1, 0x126:4 | - | 0x129:1, 0x126:6, 0x127:1 | - |
| 2 | 0x128:5, 0x128:3, 0x126:8 | 0x128:1, 0x128:3 | - | nothing |
| 3 | - | - | 0x12A:1 | - |

Lengths:

| Sequence | Length | Use |
|---|---|---|
| 0x1A0 / 0x1A1 / 0x1A2 / 0x1A3 | 30 / 20 / 20 / 10 | 19518 |
| 0x1A5 | 76 | 19518, looping |
| 0x1A6 / 0x1A8 | 20 / 10 | 19519 |
| 0x1A7 / 0x2AC | 15 / 10 | 19519 in state 1 |
| 0x1A9 / 0x1AA | 11 / 11 | carousel move to previous / next |
| 0x1AB / 0x1AC | 41 / 20 | 19520 |
| 0x1AD..0x1B0 | 15, 10, 15, 10 | keyboard |
| 0x1B1 / 0x1B2 | 19 / 19 | 19522 |
| 0x2A8 / 0x2A9 | 24 / 24 | popup |
| 0x2AA / 0x2AB / 0x2AD / 0x2AE | 15 / 10 / 15 / 10 | 19519 |
| 0x2C9 / 0x2CA | 15 / 10 | keyboard instance slots 4 / 5 |
| 0x377 | 15 | caret highlight |

## 7. Plate picture on the car

* Table 0x397220, 0x20 bytes per type 0..17: `{base picture TOC, font TOC, palette, min glyph index, x0, y0, cell w, cell h}`.
  All rows use a 4-bit 128x64 block (car bank 0 block 2), cells 20x32 from (4,16). Rows 5 and 6 are the flash designs (other base picture and font).
  Rows 10..17 exist (the port's `kPlateTypes = 10` stops at 9).
* Built by `FUN_003617C0` (car appearance descriptor: type at +0x0C, glyphs at +0x74) -> `FUN_0017BA00` -> `0017A720` / `0017C190`.
  With its flag argument 0, types 5 and 6 are drawn as 3 and 4.
* GARAGE (`FUN_00365CA0`): flag 1 when any of bits 2..4 of the layer flags (`+0x64`) is set; race (`FUN_0013A0D0`): flag 1 when byte +7 of the car's
  0xFB0-byte race entry is 1 (GUESS: comes from TEST RUN `scr+0x1F9`). So flash designs show only in some lighting conditions (GUESS: night / rain).
* A changed type or glyph makes the GARAGE layer rebuild the car (FACT, compare in `FUN_00365CA0`).

## 8. Status of the port, facts from PCSX2_ref

Ported: `plate_state.*`, `plate_art.*`, `formats/plate.*` (18 types, flash designs). The car is made again on the way back to TUNE UP.

* No 3D car behind the screen. The title "NUMBER PLATE EDIT" (19520) is there in states 0 and 1 only.
* RIGHT plays 0x1A9 (the plates move to the left), LEFT 0x1AA. The plate row is cut to the columns 48..604.
* The arrows blink from the entry on (also while the row moves); a move starts the blink again.
* The popup lies over the keyboard, below header and help bar; the help text of state 2 stays. Its texts stay while the screen fades.
* State 2 shows 0x1A2 of 19518 at its end at once (no fade of the arc).

## 9. OPEN

* Which pad button is command 0x40 (jump to END).
* Where a player's new car gets a plate type (record init gives none); the flag bits of the flash designs in GARAGE (in races: at night, compared with PCSX2_ref).
* Entries from screens 0x1F, 0x2D, 0x2E, 0x14.
