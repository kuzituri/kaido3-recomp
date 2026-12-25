# NEW GAME / ADVANCE NEW GAME: from mode select to the first HOME

Static analysis (no emulator run). FACT = read in the decompiled code, ELF or disc data; GUESS = inferred; OPEN = not followed.
`sys` = payload of `BISLPM-66022-SYS.00` (FORMATS.md 8b).

## 1. Conditions and chain (FACT)

| Item (CONQUEST sub menu) | Shown / enabled | OK |
|---|---|---|
| NEW GAME (msg 0xA24), `scr+0xCE` = 1 | always | FUN_0023DD80 -> FUN_0020B7D0(menu, 0x00): no warning popup, even when a game exists |
| ADVANCE NEW GAME (0xA25), `scr+0xCE` = 2 | (`sys+0xCD4` & 4) or `sys+4` != 0 (home.md 2.4) | the same |

Chain: screen 0x00 (name entry) -> RAM initialised -> film `02_CNQOP.PSS` -> day HOME (screen 0x0C) -> welcome popup (NEW GAME only: ADVANCE marks it as shown, 3.4).

No memory-card call on this path: the callers of the card job FUN_0033F380 (0x1D8A40, 0x310D80, 0x3132B4, 0x313988, 0x369484, 0x36AD8C) do not include the name entry or the init functions. The save is not written; the old file stays until the player saves.

## 2. Screen 0x00, name entry

Ctor FUN_00320B50, vtable 0x3E2DB0 (update 322D00, draw states 3220F0, state enter 321F00, per-frame 3218D0, OK 322500, CANCEL 3223F0). Packages 0x2B..0x2D = TOC 19376..19378 (12-picture keyboard with End / Bs). `mode` = 2 for ADVANCE (`FUN_0020DAB0()+0xCE`).

### 2.1 Keyboard (FACT)

| Cursor row `+0xD8` | Cells (column `+0xDC`, 0..12) |
|---|---|
| 0, 1 | 'A'..'Z' |
| 2, 3 | 'a'..'z' |
| 4 | 0..9 '0'..'9', 10 '-', 11 '_', 12 delete |
| 5 | End |

- Start: row 0, column 0. Name buffer `+0xED`, length `+0xE0`, max 10; when full only delete works.
- START moves to End (measured; no blink restart when already there).
- LEFT / RIGHT wrap inside the row; UP / DOWN wrap through all six rows and keep the column, also across End (measured).
- CANCEL (cue 2): delete one character; with an empty name -> screen 0x0F (mode select).
- OK on End: confirm state. With an empty name the default `K_taro` (ELF 0x3C6848, cells 0x3DDAE0) is filled in first.
- Cues: cursor move 3, blocked move 4, OK 0, CANCEL 2.

### 2.2 Confirm (state 1)

Msg 0xA26 このアカウント名でよろしいでしょうか?, YES 0x2C7 / NO 0x2C8, cursor byte `+0xD4` (0 = YES at first entry; it keeps its value afterwards). CANCEL puts it on NO; OK on NO returns to the keyboard; OK on YES starts the game (section 3), queues the film (ring at 0x4FEBD8: type 1, film index 2 = `\MOV\MV0\02_CNQOP.PSS`, the same record KAIDO THEATER writes), then FUN_0020B7D0(menu, 0x35) with the return screen `mgr+0x6C` = 0x0C.
GUESS: the film is skipped with START like the theater films.

## 3. RAM writes

### 3.1 Common clear: FUN_0023B970(sys) (also run at boot by FUN_00313B90)

| Offset | Value |
|---|---|
| +0, +4, +8 | 0 |
| +0x0C..0x16 (name) | 0 |
| +0x17..0x1A (nickname words) | 0x14 each |
| +0x1C..0xC87 (statistics) | 0 (FUN_00352DC0, length 0xC6C) |
| +0xC88..0xCCF | 0 |
| +0xCD0, +0xCD1 | 0x14 |
| +0xCD4, +0xCD8 (weather), +0xCDC (dolls owned) | 0 |
| +0xCE0 (doll) | 4 |
| +0xCE4..0xD0F | 0 |
| +0xD10 (day) | 1 |
| +0xD14 (0 day / 1 night) | 0 |
| +0xD18..0xD6B, +0xD6C (fans) | 0 |
| +0xD70 (CP / 1000) | 2000 |
| +0xD74.. car list | 0x32 free nodes; +0xE38/0xE3E/0xE40/0xE42 = -1; +0xE3C, +0xE44 = 0 |
| +0x3878 / +0x387C | 0x32 / 0 |
| +0x3880 (car record) | FUN_0032D930: FUN_00186080 (OPEN), byte +0xC4 = 0, words +0xC8..0xD4 = 0; s16 +0x395A = 0; 3-node list at +0x3958 |
| +0x3BBC..0x3C27 | 0 |
| +0x3C28 | FUN_00325020: s16 sequence 1,0,2,1,3,2,4,3,5,4,6,5,-1,6,0,-1,-1,-1,0 (list links) |
| +0x4254..0x426F (market timers) | 0 (FUN_00325020) |
| +0x4270..0x4289 | list reset |
| +0x45EC..0x464F (owned parts) | 0 |
| +0x4650 | FUN_0035C550: bytes +0..0x30D and words +0x310..0x373 = 0 |
| +0x49C4, +0x49C8 | 0 |
| +0x49CC (0x165 x 6 course records), +0x5254 | 0 |
| +0x5258..0x52CF | 30 words = -1 (FUN_0032DBC0) |
| +0x52D0..0x566B (33 lineups of 7 words) | -1 (FUN_0032DB30) |
| +0x566C (story rival) | FUN_0032BAF0: +0..2 = 0, +3 = 0x15, +4..7 = 0, +8..10 = 0xFF, +0xB = 0, s16 +0xC = 1, s16 +0xE = 0x1BF, word +0x10 = 0xFFFFF, +0x14 = 0, car record at +0x18 (FUN_0032D930) |
| +0x575C | FUN_0032B570: car record, +0xD8..0xDA = 0, +0xDB = 4, words +0xDC..0xE4 = 0 |
| +0x6AB4..0x6ADF | 0 |
| +0x6AE0..0x8E97 | 0 (FUN_00340820, 0x23B8 bytes) |
| +0x8E98..0x8EA7 | 0 |
| +0x8EA8, +0xAE74 (two mail boxes, stride 0x1FCC) | 0x77-node lists emptied |
| +0xCE40 (popups shown), +0xCE44..0xCE5B (sponsors) | 0 |
| +0xCE5C..0xD043 | 0 (FUN_003531C0, 0x1E8 bytes) |
| +0xD044..0xD0B4 | 0 |
| +0xD0B8 (event queue) | emptied |

Not touched: +0xD4C4, +0x210F0, +0x21D40 (options), +0x21E24.

### 3.2 NEW GAME: FUN_0023A5D0(sys, name), in order

1. FUN_0023B970.
2. Name (11 bytes) -> +0x0C; `sys[0]` = 1.
3. FUN_002374D0 (unlock rules, all bits), FUN_00237C70 (used-car market, **RNG**), FUN_002378F0, FUN_0022E6B0 for 11 courses x 3 slots (**RNG**), FUN_0022E9C0 (**RNG**, day_night.md 3.1; `+0x49C4` is what the rules left).
4. Event queue reset; FUN_0032B030(sys+0x575C, sys+0x45EC) (**RNG**: builds a car record there; with its counter `+0xDC` = 0: car from table 0x3DDD60[rand%14], byte +0xD8 = 4, value +0xE0 = rand%2000+3000, +0xDB = 3 or 4, random course +0xD9, random look bytes); push one event of type 9 (day HOME then allows only SHOP, OPTION, END GAME).

### 3.3 Starting money (NEW only; screen code after FUN_0023A5D0)

`+0xD70` is set from the **first three keyboard cells** (row r, column c; unused positions are (4, 12)), in units of 1,000 CP:

    CP = (((13*r0 + c0) & 1) + 1) * 1000
       + B * 100          B = (c1 + 52) % 3 + 8  if r1 == 4 and c1 > 10, else (13*r1 + c1) % 3 + 7
       + ((13*r2 + c2) % 10) * 10       (cap 999999999)

GUESS on reading the decompiler's subtraction `D70 - D70` as "start from 0". Prediction to verify: `K_taro` -> 1850 (1,850,000 CP).

### 3.4 ADVANCE NEW GAME: FUN_0023A3D0(sys, name)

1. Keep `+0xD74..0x3877` (car list and records) on the stack.
2. FUN_0023A5D0 (which runs 0023B970 again).
3. `+4` = 1; `+0xD70` = 200000 (200,000,000 CP).
4. Restore the car list, +0xE3C..0xE44 and the car records (+0xE48, 0x2A30 bytes).
5. `+0xCDC` |= 0xF (all dolls); `+0xCE40` |= bits 0..5 and 17 (those popups count as shown).

Apart from the items above, only what FUN_0023B970 does not touch survives (+0xD4C4, +0x210F0, options +0x21D40, +0x21E24; the same for NEW GAME). The keyboard money formula is not applied. A type-9 event is queued here too (OPEN: what the restricted menu means when cars are kept).

## 4. First HOME and the screens behind it

| Step | Detail |
|---|---|
| Day HOME ctor | FUN_002370C0 queues type-10 popups: welcome is message index 0 (day_night.md 4.6). NEW only: ADVANCE has preset `+0xCE40` bit 0 |
| Cursor | OPEN: the constructor has no override for the type-9 mask, so by its table the cursor would be on GARAGE (disabled); capture what is highlighted |
| Menu | SHOP (-> screen 0x27), OPTION, END GAME (day_night.md 4.3) |
| SHOP 0x27 (ctor FUN_002F3D40; OK in FUN_002F1C00, item `+0xCE`) | 0 -> 0x14, 1 -> 0x2E, 2 -> 0x2D, 3 -> 0x18, 4 -> 8. For items 0 and 3 a pending event record (FUN_00353110) opens a popup first |
| 0x14, 0x2D, 0x2E | new-car flows (number_plate.md 3: the plate editor follows; then back to 0x27, or to 0x0C). GUESS: which is new and which used-car dealer |
| 0x1F | entered from screen 0x1B (FUN_002C5C40); not on the new-game path as far as followed |

OPEN: the dealer screens themselves (buying the first car, where the type-9 event is removed).

## 5. The native version

- Built: name entry (name_entry.*), the film, the day HOME without a car (icon mask, popups: event_popup.*), 3.1, 3.2 steps 1, 2, 4, 3.3 (checked: `K_taro` gives 1850, on screen 1,850,000 CP) and 3.4, in memory only.
- Highlights blink with sequence 0. The question's sequences: 0x62 (30), then 0x64 (19); back 0x65, then 0x61. Letters: part 105 frame = cell, part 104 frame = cell + 0x40; they stand 40 apart, centred on x = 320. The underline loop 0x63 starts when the keyboard is ready.
- On the first day the cursor is on SHOP (measured).
- Loads: 24 labels black before the film, 125 after it, 19 back to the mode select.
- Compared with PCSX2_ref: 42 dB or better at rest, films 46 dB or better, except the last picture row of the name entry (row 447 repeats the colour of row 0 in the original as on the LOAD page: the even field is 32.7 dB with it).
- 3.2 step 3 (unlock rules, used-car market, line-ups, wandering rivals) is built (`game/day_*.cpp`, day_advance.md); the first car is bought in the NEW CAR DEALER (dealers.md).
- Not built: FUN_0032B030. ADVANCE NEW GAME runs, but is not compared.

## 6. Captures (PCSX2_ref only)

The path only changes RAM (no card write); the user allowed NEW GAME on PCSX2_ref with SAVE_OK checked before and after. Never open SAVE afterwards.

| Shot | Path |
|---|---|
| Keyboard | title -> mode select -> CONQUEST -> DOWN to NEW GAME -> OK (from HOME: end_game.md NO path first) |
| Default name and confirm | move to End, OK (dialog), capture |
| Film and first HOME | OK on YES; START to skip; capture popup pages and the icon row; CP on screen checks 3.3 |
