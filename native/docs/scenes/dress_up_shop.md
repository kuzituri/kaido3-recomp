# DRESS UP SHOP (screen 8, day SHOP item 4)

Source: static reading only (class vtable 0x3E2260, ctor 0x2649D0, update FUN_00259B50, OK FUN_00258BC0, CANCEL
FUN_002588F0, enter hook FUN_002599C0, leave hook FUN_00259560, on-enter anim 00260990, in-poll 00260120, out 0025F8D0,
draw switch FUN_00261C70). Nothing was captured. FACT = read in code/data. GUESS / OPEN = not settled.
`rec+N` = offset in the 0xD8-byte current-car record, `sys` = save block.

**It is not a parts shop.** It is the car-appearance shop: CUTTING SHEET TUNE (vinyl editor, in this class), STICKER TUNE
(screen 7, separate class) and BODY COLOR CHANGE (screen 6, separate class). Aero, wing, wheels, calipers are sold in
PARTS SHOP (parts_shop.md). **The cutting-sheet editor has no price, no money check and no money write** (FACT: no
access to `sys+0xD70` or the price function in the class). The BODY COLOR CHANGE menu (state 3) **displays a fixed
price of 150 (= 150,000CP)**; its check and charge must be in screen 6 (OPEN). Screen 7 may charge too (OPEN).

## 0. Reuse
| Need | Native |
| --- | --- |
| host screen, fade 40, money header, help bar, OK and YES/NO popups | scenes/day_shop_state, day_shop_art |
| two-group list rows, blinking gold light | scenes/parts_art, parts_shop_art.cpp (PARTS SHOP) |
| stats block (FUN_00222AF0, mode 1 here) | scenes/home_art.cpp `HomeArt::car_block` |
| YES/NO cursor handling, state stack, leave-time writes | scenes/parts_shop_state (same pattern) |
| 3D car, window stickers from `rec+0x6C` | formats/car_parts (`Look::sticker`), scenes/garage3d |

**Biggest gap (GUESS from a text search):** nothing native reads or draws the cutting sheets `rec+0x7C..0xBB`. The sheet
pictures and their placement on the car (consumer of FUN_0020F230 commands 0-6) have not been analysed.

## 1. Entry, exit, packages
- Entry: day SHOP menu item 4 -> screen 8. Disabled for `rec+0xC4` = 2 or 3 (dealers.md 5.3; GUESS it is the menu mask).
- CANCEL in state 0 -> screen 0x27, 40-frame fade (FUN_0020B7D0(0x27,1)).
- Return from screen 6: state 3, cursor0 = 2, colour cursor = value handed back (+0x1E9 of the screen data), stack {0}.
- Return from screen 7: state 0, cursor0 = 1, sticker cursor (0x465) restored.
- State 0 item mask = 7 (all three items enabled).

Instance -> BUILD.TOC (FACT, table 0x3C3BE0, 12 bytes per entry; screen list 0x3C5280):
| inst | TOC | use |
| --- | --- | --- |
| 6, 7 | 19306, 19307 | OK popup, YES/NO popup |
| 0xB2, 0xB3 | 19390, 19391 | backdrop (0xB3 is not referenced by this class) |
| 0xB4 | 19392 | state 0 menu, title DRESS UP SHOP |
| 0xB5 | 19626 | sticker menu (state 2) |
| 0xB9 | 19629 | body colour menu (state 3) |
| 0xBE | 19674 | cutting sheet menu (state 1) |
| 0xBF, 0xC2 | 19675, 19678 | editor frame pieces |
| 0xC0 | 19681 | "L1 SHEET CATEGORY R1" header |
| 0xC1 | 19677 | sheet list panel (11 rows, LAYER 1-5) |
| 0xC3, 0xC4 | 19679, 19680 | side panel, side 0 / side 1 ("COLOR CHANGE" hint) |
| 0xC5, 0xC6 | 19687, 19688 | same for state 7 (no colour hint) |
| 0xC7 | 19682 | "SET STAMP" title (state 6) |
| 0xC8 | 19684 | strip menu (0xB, 0x14) |
| 0xC9 | 19683 | OVERWRITE / REATTACH (0x15); also holds "SELECT SHORT CUT MENU", "CANCEL" art |
| 0xCA | 19685 | HSV colour picker (9) |
| 0xCB | 19686 | full-car view overlay |
| 0x17 | 19703 | ring of 10 dots (loading spinner, GUESS) |

## 2. Data the screen edits

### 2.1 Cutting sheets `rec+0x7C`, 0x40 bytes (FACT)
`side[2]`, 0x20 bytes each: `layer[5]` of 6 bytes {u16 hue, u8 sat, u8 val, s16 sheet id}, then +0x1E u8 luster bits
(bit L = layer L glossy), +0x1F unused. id = -1 (0xFFFF) = empty. hue >= 0x168 = "sheet's own colour".
Cleared layer = {hue 0x168, sat 0, val 0, id -1} (FUN_0035CCD0). Physical meaning of side 0 / 1: OPEN (capture).

### 2.2 Working copies in the screen object
| Name here | Offset | Content |
| --- | --- | --- |
| `car` | +0x1F8 | copy of the whole 0xD8 record (so +0x274 = `rec+0x7C`) |
| `entry` | +0x376 | 0x40 bytes: copy of `car` sheets, taken when state 5/6 is entered from state 1 |
| `work` | +0x3B6 | 0x40 bytes: what is being edited |
| `placing` | +0x3F6 | one side (0x20): sheet/preset under the cursor (preview) |
| `backup` | +0x416 | one side: undo for the colour picker and OVERWRITE/REATTACH |

On entering 5 or 6 from 1: entry = work = car sheets, placing cleared, side = 0, layer = 0 (cursor memory reset to
category 0 / id -1 per side and layer). Entering 7 likewise, with work cleared to empty, category page 4 (all 13).

### 2.3 Sheet ids and categories (table 0x3D9170, 14 u16 bounds per side)
Category c of side s = ids [B[c], B[c+1]). Category names = msg 0xC0F + c.
| c | 0 STRIPE | 1 BRUSH | 2 TRIBAL-1 | 3 TRIBAL-2 | 4 FRAME | 5 LIGHTNING | 6 WILD |
| side 0 start | 0 | 14 | 46 | 94 | 126 | 137 | 154 |
| side 1 start | 0 | 14 | 46 | 94 | 142 | 153 | 173 |

| c | 7 PATTERN | 8 RACING | 9 CUSTOM | 10 ART | 11 MAKER-1 | 12 MAKER-2 | end |
| side 0 start | 166 | 174 | 179 | 181 | 305 | 367 | 385 |
| side 1 start | 187 | 195 | 201 | 203 | 335 | 397 | 415 |

- Layers 1-4 offer categories 0..10 (11). Layer 5 (index 4) and state 7 offer 0..12 (13). (FACT)
- ART (10): index i = id - start; on side 0 remap i>10 -> +6, then i>0x1A -> +1, then i>0x39 -> +1. Remapped indices
  0x11..0x3D are locked until the u16 at `sys+0x49CE + 6*k` is nonzero, k = u32 table 0x3D957C[i] (run
  FUN_0032C720(sys+0x49CC,0) first). k for i = 0x11..0x3D: 0,16,49,239,320,321,12,31,66,90,90,115,163,193,223,265,290,
  324,70,98,123,134,173,203,230,248,273,340,71,99,124,144,174,204,231,249,274,299,323,332,349,350,350,351,352.
- MAKER tables 0x3D91B0 (33 u16 per side, index m = maker): range of maker m = [t[m], t[m+1]).
  side 0: 305,315,318,323,327,337,338,345,352,353,355,358,359,361,362,363,365,367,369,370,371,372,373,375,376,377,378,379,380,381,383,384,385
  side 1: 335,345,348,353,357,367,368,375,382,383,385,388,389,391,392,393,395,397,399,400,401,402,403,405,406,407,408,409,410,411,413,414,415
  MAKER-1 shows only the range of the current car's maker (car DB +0x2F5); maker 0x11 or 0x20 -> empty. MAKER-2 =
  whole category 12 (makers 17..31, tuners). State 7 does not filter MAKER-1 by maker.

### 2.4 Sheet names (FUN_0025A4D0, FACT for ids; digit origin GUESS = index + 1)
- Categories 0..9: msg 0xC1C + c with the index in the category as number ("STRIPE{n}"). Empty entry: 0xC61 NO SHEET.
- ART: split the remapped index into 20 groups of sizes (0x3D8D90)
  11,6,1,5,9,1,1,1,10,13,4,1,27,1,1,1,1,6,4,28. Group g, sub-index j: g=0 -> msg 0xC2A+j (11 course names);
  g=1..3 -> 0xC26, 0xC35, 0xC36; g=4 -> 0xC37 SLASHER (side 1, j=3: 0xC62); g=5..7 -> 0xC38..0xC3A; g=8 -> 0xC3B;
  g=9 -> 0xC3C; g=10 -> 0xC3D R OF S (side 1, j=0: 0xC63); g=11..19 -> 0xC6D..0xC75. Two-number names ("1-1") and
  the index skips inside groups 4, 8, 10, 12: OPEN (copy the arithmetic of FUN_0025A4D0 when implementing).
- MAKER-1/2, series numbers and the ART sub-numbers: FUN_0025A4D0, ported in `game/dress_up.cpp` (`sheet_name`). Maker 22 = C-WEST and DRFT.
- category (L1/R1): state 5 -> NO SHEET; state 7 -> first id of the category.
- layer (state 5): an attached layer opens on its sheet and category; an empty one on the category remembered for that
  side+layer, cursor on NO SHEET.
- side (L2/R2): the screen swaps a saved {layer, category, id, preset} with the other side's (FUN_002644B0): state 5
  restores that side's last layer (attached sheet, else NO SHEET in the saved category); 6 the saved preset; 7 its
  category and id.
Cues: OK 0, CANCEL 2, disabled item 4 (states 2, 0xB, 0x14, 0xC, 0x16). Key repeat is the standard one.

## 4. States
The stack stores (state, flag) on forward steps; CANCEL pops one unless noted. In YES/NO states CANCEL only sets the
cursor to NO (states 0xA, 0xE..0x13, 0x18..0x1B). "Fade" = 40 frames. Help = help-bar message; "-" = hidden.

### 4.1 Menus
| State | Shown | OK | CANCEL | Help / labels |
| --- | --- | --- | --- | --- |
| 0 | CUTTING SHEET TUNE / STICKER TUNE / BODY COLOR CHANGE, car figures | 0 -> 1. 1: no sponsor sticker owned (bits 0..0x27 at `sys+0xCE54` all 0) -> 4, else screen 7 (fade). 2 -> 3 | screen 0x27 | label 0xBE8+c, help 0xBEB+c |
| 1 | STAMP ON / SET STAMP ON / INSPECT SHEET / INSPECT BODY | -> 5 / 6 / 7 / 8, fade | 0 | items 0xBEE+i, help 0xBF2+c, label 0xBE8 |
| 2 | 2 items: SPONSOR STICKER / STRIP (STRIP at alpha 0.3 unless one of 16 slots of `rec+0x6C`, order table 0x3DF260, is used). Third row (object 0x1A) hidden, OTHER STICKER unused | screen 7 | 0 | items 0xC77+i, help 0xC7A+c. **No path into state 2 was found** |
| 3 | DEALER / MAZIORA / OPTIONAL COLOR, price box 150,000CP | screen 6 (colour kind = cursor, and the fade: GUESS, call arguments lost) | 0 | item = msg 0xC82+i + 0x32E + 0xC8B, help 0xC85+c; price: FUN_00221C80(0xB9, box 36, 150, 0, 4) next to PRICE art (part 37) |
| 4 | popup 6: "no stickers held" 0xC64 | 0 | 0 | |

### 4.2 Editor
| State | Shown | OK | CANCEL | Other keys |
| --- | --- | --- | --- | --- |
| 5 STAMP ON | layers, category, sheet list "n / total", both side panels, 3D preview | NO SHEET: clear work[side][layer]. Sheet with no colour: copy it to work[side][layer]. Colourable: -> 9 (stays in 5 for the first two) | -> 0x13 (abort?) | 0x80 -> 0xB; 0x40 -> finish (4.4) |
| 6 SET STAMP ON | preset list, preview | side empty: apply preset (clear=1), stay. Else -> 0x15 | -> 0x1B | 0x80 -> 0x14; 0x40 -> finish |
| 7 INSPECT SHEET | browse sheets, nothing is attached | -> 1, fade | -> 1, fade | L1/R1, L2/R2 |
| 8 INSPECT BODY | 3D car, free camera | -> 1, fade | -> 1, fade | camera (6) |

Colourable (FUN_00263910): categories 0..9 yes; ART only index > 10; MAKER-1/2 no. In 5/6, object 8 of the side panel
("COLOR CHANGE") takes picture 2 (O) if the sheet under the cursor is colourable, else 3 (X). Object 7 (object 3 in
state 7), a 160x48 badge, is shown by a second rule, FUN_00263A20: categories 0..9, ART remapped index 11..16 or 0x3E
(state 6: any layer of the preset); its picture is OPEN.

### 4.3 Colour picker, strip menus, presets
| State | Shown | OK | CANCEL |
| --- | --- | --- | --- |
| 9 | picker: H, S, V bars + numbers (msg 0x326 "n"), DEFAULT | on DEFAULT: H,S,V = sheet default, stay. Else work[side][layer] = previewed {hue,sat,val,id}, back to 5 | back to 5; layer restored from backup |
| 0xA | YES/NO 0xC08 "change the sheet colour?" (default YES). **No path into it found** | | |
| 0xB | STRIP / STRIP ALL / INITIALIZE / INITIALIZE ALL; enabled: STRIP if the layer has a sheet, STRIP ALL if the side has one, the two INITIALIZE always. Cursor = first enabled | -> 0xE / 0xF / 0x10 / 0x11 | 5 |
| 0xE | YES/NO 0xC09 (strip LAYER n) | YES: clear work[side][layer] | |
| 0xF / 0x18 | YES/NO 0xC0A (strip all layers) | YES: clear all 5 layers of the side | |
| 0x10 | YES/NO 0xC0B (revert layer n) | YES: work[side][layer] = entry[side][layer] | |
| 0x11 / 0x19 | YES/NO 0xC0C (revert all) | YES: work[side] = entry[side] (all 0x1F bytes) | |
| 0x14 | STRIP ALL / INITIALIZE ALL | -> 0x18 / 0x19 | 6 |
| 0x15 | OVERWRITE / REATTACH, box text 0xC05+c; live preview | keep the previewed result, back to 6 | back to 6; side restored from backup |

- Help: 0xB: 0xBFB+c; 0x14: 0xBFC+2c. Items 0xBF7..0xBFA (0x14: 0xBF8, 0xBFA). 0x15 rows 0xC03, 0xC04.
- YES or NO in 0xE..0x11, 0x18, 0x19 returns to the strip menu (0xB / 0x14). YES/NO default: NO.
- Entering 9 from 5: backup[layer] = work[side][layer]; H/S/V = the attached colour if the same sheet is already there
  with hue < 360, else the sheet's default (3D command 4/5); hue >= 360 shows as 0.
- While in 9, each draw writes {H,S,V,id} to placing[0] (preview) and, once the default colour is known, also to
  work[side][layer] (hence the backup).
- Colour in placing, state 5: {the sheet's default colour as returned by command 5, id}; a non-colourable sheet is
  attached with that value. State 6: {hue 0x168, 0, 0} for every preset layer.
- Entering 0x15: backup = work[side]; then apply(placing, clear = cursor) to work[side]. Each cursor move restores the
  backup and applies again. OVERWRITE = 0 (keep uncovered layers), REATTACH = 1.

### 4.4 Finish (0x40 in 5 or 6)
| State | Shown | OK | CANCEL |
| --- | --- | --- | --- |
| 0xC (from 5) / 0x16 (from 6) | popup 7: question 0xC0D, buttons 0xBFF NORMAL / 0xC00 LUSTER (msgs 0xC01 / 0xC02 describe them but no code seen uses them) | disabled -> cue 4; else set luster, **write car**, -> 0xD / 0x17 (fade) | back to editor |
| 0xD / 0x17 | full car view (as state 8) | -> 0x12 / 0x1A | back to editor 5 / 6 (fade) |
| 0x12 / 0x1A | YES/NO 0xC0E "attach the sheet to the body?" (0xC76 if no sheet at all), default NO | YES -> state 1 (fade). NO -> editor 5 / 6 (fade) | cursor to NO |
| 0x13 / 0x1B | YES/NO 0xC07 "abort sheet work?", default NO | YES: if car sheets != entry, restore entry and write; -> state 1 (fade). NO -> editor. The compare (FUN_00263D60) looks at the layers only, so a luster-only change stays | cursor to NO |

- If `work` has no sheet at all, 0x40 skips 0xC/0x16: clear luster bits, write car, go to 0xD/0x17.
- LUSTER is allowed if there is at least one sheet and none of category 11 (MAKER-1). Cursor starts on LUSTER if a
  luster bit (layer 0 of side 0) is already set and allowed, else NORMAL.
- LUSTER sets bits 0..4 of +0x1E on both sides; NORMAL clears them.
- **The record is written before the final question.** NO in 0x12/0x1A, or CANCEL in 0xD/0x17, returns to the editor
  with the car already changed; only "abort -> YES" restores the entry sheets.

## 5. Save writes and money
- Writes happen on OK in 0xC/0x16, on 0x40 with an empty work, and on abort-YES: `car` sheets (0x40 bytes at
  `rec+0x7C`) = work (or entry), then the whole 0xD8 record to the current car (FUN_00258410(sys+0xD74, car,
  sys+0x387C); FUN_00258590(sys+0x3880, car) when `sys+0x387C` = -1).
- No money, stock, counter or event-flag write. No memory-card access: memory only (FACT: no save call in the class).
- Screens 6 / 7 write `rec` colour / `rec+0x6C` slots and possibly money: OPEN, separate specs.

## 6. 3D preview (FUN_0020F230)
| When | Commands (in order) |
| --- | --- |
| editor 5/6/7 every draw (FUN_0025BD90) | (7,p)(9,p) [(8,p)(10,p) in 5/6 only]; (6,9); (2,side); (3,layer); (1,placing); (0,work); FUN_0020F0E0 |
| query default colour | (4,layer); (5,&out{u16 hue, u8 sat, u8 val}); hue >= 360 = no recolour |
| states 8, 0xD, 0x12, 0x17, 0x1A | (1,current record copy); (2,3); (8,held); (7,1); FUN_0020F0E0. Entry into 8 also (5); render view id 6 |

- FUN_0020F230(cmd, arg) only forwards to slot 8 of the view object at `global+0x88`, and only when its mode byte
  +0x8C is 2 (FACT). That object's class was not analysed, so the meaning of each command number here is OPEN.
- p = 16-byte blocks (side 0: 0x3D8CF0, 0x3D8D50, 0x3D8D00; side 1: 0x3D8D20, 0x3D8D70, 0x3D8D30; state 7:
  0x3D8D10 then 0x3D8D50 / 0x3D8D40 then 0x3D8D70). All zero in the ELF and no code found that writes them (only this
  draw references them): zero vectors (GUESS).
- `held` (+0x460) bits 1,2,4,8 = pad bits 0x100000..0x800000 (GUESS right stick / camera), states 8, 0xD, 0x17 only.
- Camera, placement and preview layout: OPEN (captures).

## 7. UI per state
Sequences from on-enter (slot 0/1 = in, 2 = out, 9 = loop, 10 = extra). Lengths in labels, TOC 19297.
Input waits for the in sequences of the new state; a transition plays the old state's slot 2 first.

| State | inst: slot seq(len) |
| --- | --- |
| 0 | 0xB2: 0 0x71(30), 9 0x72(76); 0xB4: 0 0x75(25), 1 0x76(25), 2 0x77(17). Coming from 1-3 only 0xB4 animates |
| 1 | 0xBE: 0x78(22), 2: 0x79(20) |
| 2 / 3 | 0xB5: 0x2AF(18), 0x2B0(20) / 0xB9: 0x2BC(22), 0x2BD(20) |
| 5, 6 | 0xBF: 0x307(40), 9 0x308(76); 0xC0: 0x309(20), side option 0x30A/0x30B(10); 0xC1: 0 0x30C(40), 4 0x30F(6), 5 0x310(6), 9 0x311(100), list scroll 0x30D/0x30E(6); 0xC2: 0x312(20), 2 0x313(10); 0xC3: 0x314(30), 2 0x315(10), 10 0x316(12); 0xC4: 0x317(30), 2 0x318(10), 10 0x319(12); 6 also 0xC7: 0x31A(20) |
| 7 | as 5 without 0xC2; panels 0xC5: 0x392(20), 0x393(10); 0xC6: 0x394(20), 0x395(10) |
| 8, 0xD, 0x17 | 0xCB: 0x8F(60) |
| 9 | 0xCA: 0x31F(20), 2 0x320(10) |
| 0xB, 0x14 | 0xC8: 0x31D(22), 2 0x31E(20) |
| 0x15 | 0xC9: 0x31B(20), 2 0x31C(12) |
| 4; other dialogs | popup 6 (open FUN_0021D2C0 / close 0021C220); popup 7 |

Boxes and groups (part numbers from the package trees. Gold group = 2nd argument of
FUN_00221590, FACT; white group = the next one by the list-package rule, GUESS; content of boxes not listed is OPEN):
| TOC | text parts | gold / white groups | other |
| --- | --- | --- | --- |
| 19392 | 11 = label | - | 12 title, 13 label bar, 14 icons (mask), 15 gold cards, 16 frames (GUESS, like 19335) |
| 19674 (state 1) | 0..3 = items | 37 / 38 | 36 = rows |
| 19626 (state 2) | 0..2 | 28 / 29 | |
| 19629 (state 3) | 0..2 (3 unused) | 39 / 40 | 36 text, 37 PRICE art (not used by any code seen) |
| 19684 (strip menu) | 0..3 (0x14 uses 0, 1) | 38 / 39 | |
| 19683 (0x15) | 0, 1 = rows, 18 = description | 25 / 26 | |
| 19681 | box 0 = "n / total" (msg 0xC60), box 1 = category name (0xC0F+c) | - | in state 5 the total counts NO SHEET, the last row |
| 19677 (sheet list) | 4..14 = 11 rows | 49 / OPEN | 59 list container, 60, 61 layer strip, 62 |
| 19685 (picker) | 3, 4, 5 = H/S/V numbers (msg 0x326) | 23 / OPEN | labels H/S/V and DEFAULT are picture art |

Sheet list details (19677):
- Layer strip, objects 0x33..0x38: picture k = LAYER k+1. Idle: object 0x33+j = (layer+j)%5, j = 0..4. While the
  list's scroll counter 0x39 runs: j = 0..5 -> (layer+4+j)%5. While counter 0x38 runs: 0x33..0x36 = layer+1..+4,
  0x37 and 0x38 = layer (all %5). Which counter is LEFT and which RIGHT: OPEN.
- Arrow object 0x39: state 5 only. Object 0x3A: state 5 and 7 when count > visible rows, always in state 6.

Out animations (slot 2, FUN_0025F8D0) play only for: 0 -> 1/2/3 (0xB4); 1/2/3 -> 0; 5/6 -> 9/0x15/0xB/0x14 (0xC2
only); 9 -> 5; 0xB/0x14 -> 5/6; leaving 0x15; popup 6 leaving 4; popup 7 on closing a dialog.

Help bar and money header (FACT from the draw functions):
| States | Help bar | Money header |
| --- | --- | --- |
| 0, 1, 2, 3, 4 | yes | yes (4: drawn as state 0) |
| 5, 6, 0xC, 0x13, 0x16, 0x1B | not drawn | no |
| 7 | hidden (-1) | no |
| 0xB, 0x14 (and their dialogs) | yes, strip help | no |
| 9, 0xA, 0x15 | no | no |
| 8, 0xD, 0x12, 0x17, 0x1A | hidden (-1) | yes |

Draw order in states 0..3: backdrop 0xB2, menu, car block (FUN_00222AF0(car, 1, 0x30E)), help (FUN_00227760), money
header (FUN_00227C50).
Picker (FUN_0025D690): slider markers 0, 1, 2 at x = H*248/360, S*248>>8, V*248>>8. The gradient of object 7 runs
S = 0..255 and of object 8 V = 0..255 (the other two components current), written into the vertex colours.

## 8. OPEN and the capture that settles each
1. Which physical buttons are 0x40 / 0x80 (and L2/R2): press START, SELECT, L2, R2 in state 5.
2. Side 0 / 1 meaning, preview camera per side and layer, preview layout: capture 5 with a sheet on each side.
3. Sheet rendering on the car (not analysed at all): static reading of FUN_0020F230 commands 0-6, then captures of one
   sheet per category, a recoloured one, LUSTER.
4. Box positions, list scrolling, where the car block sits: captures of 0, 1, 3, 5, 6, 9, 0xB, 0xC, 0xD.
5. (done) Digits of sheet names and the maker sub-series: FUN_0025A4D0.
6. States 2 and 0xA seem unreachable: confirm that OK on STICKER TUNE goes straight to screen 7.
7. Screens 6 (body colour) and 7 (sticker): prices and writes; separate analysis.
8. Badge object 7/3 of the side panels and the scroll direction of the layer strip: captures of 5 and 7.

## 9. Proposed captures (PCSX2_ref, memory only, do not save)
From day HOME: move to SHOP, OK; RIGHT x4 to DRESS UP SHOP; OK. Current car must have `rec+0xC4` not 2/3.
1. State 0: wait 3 s; RIGHT, RIGHT (labels), LEFT, LEFT.
2. OK (state 1); DOWN x3, UP x3.
3. OK (5): wait; DOWN x3; R1; R1; L1; RIGHT (layer 2); LEFT; R2; L2.
4. DOWN to a STRIPE, OK (9): DOWN, RIGHT x10, DOWN, DOWN, DOWN (DEFAULT), OK; UP x3; OK (back to 5).
5. SELECT, then START in turn (identifies 0x80 / 0x40). Strip menu: OK on STRIP, NO.
6. START (0xC): DOWN, UP, OK (0xD view, move sticks), OK (0x12), NO. CANCEL (0x13), YES.
7. State 1: DOWN, OK (6): DOWN x2, OK; OK again (0x15): DOWN; CANCEL; CANCEL; YES.
8. State 1: INSPECT SHEET (R1 through all categories on layer page), CANCEL, INSPECT BODY, CANCEL, CANCEL.
9. State 0: BODY COLOR CHANGE -> OK (3), DOWN x2, CANCEL; STICKER TUNE -> OK (popup or screen 7).

## 10. Seen on the real screen (wins over the rest)
Car: any owned car with `rec+0xC4` other than 2/3 (item 4 of the SHOP menu is greyed otherwise).
- **0x40 = START ("STAMP", finish), 0x80 = SELECT ("STAMP MENU")**; L2 = side 0, R2 = side 1. Side 0 = bonnet, side 1 = both body sides.
- State 0: opens on CUTTING SHEET TUNE; OK in state 1 / 3 as in 4.1. State 3 shows PRICE 150,000CP right of the label bar.
- The editor preview is flat, there is no 3D car: side 0 two square boxes side by side (left = sheet under the cursor, right = work),
  side 1 two wide boxes one above the other. A yellow arrow from the first to the second. Each attach plays option 0x316 / 0x319 (frame and
  arrow flash). States 6 and 7 the same; state 7 has one box only, centred, the badge under it.
- Badge "ART FACTORY GRAPHICS" at the upper left corner of the first box: STRIPE, BRUSH and presets have it, ART 1 (HAKONE) and NO SHEET do not.
- Sheet list: 10 rows. More than 10 entries: cyclic view, NO SHEET is the entry before the first, it opens with the cursor on the first row
  (rows: NO SHEET, 1, 2, ...). 10 or fewer: rows 1..n, then NO SHEET, the cursor on that row, empty rows below. DOWN on the last row scrolls
  by one row and the cursor stays on that row; UP moves the cursor first (list_view.h, `cyclic`).
- Counter "n/total": total counts NO SHEET, NO SHEET is the last ("15/15"), first sheet "1/15". State 7 has no NO SHEET ("1/14"). State 6 has no counter.
- An E disc stands left of the counter and left of the row of the sheet that is attached to this side + layer.
- LAYER row: the selected layer is the leftmost tab, the others follow in ring order. RIGHT = next.
- L1 on category 0 of layer 5 goes to MAKER-2, once more MAKER-1, once more ART (125 of 125 with NO SHEET on this save).
- Category name on screen comes from the message ("TRIVAL-1").
- Names: "TRIVAL1-1" = category 2 index 0, "STRIPE1" = index 0, "SET1" = preset 0; ART 0.. = HAKONE, HIROSHIMA, HARUNA, AKAGI,
  OMOTE-ROKKO, URA-ROKKO, SHIGAKUSATSU, NIKKO, ZAO; MAKER-1 of ALFA ROMEO "ALFA ROMEO1-1", "ALFA ROMEO1-2"; MAKER-2: 5ZIGEN1, 5ZIGEN2, ADVAN,
  ALPINE, BOMEX, BLITZ, C-WEST, DRFT, ENDLESS (no number when a maker has one sheet).
- State 9: the help pad picture at the bottom goes away, the picker is at the bottom right; cursor starts on H; H/S/V of STRIPE1 = 300/149/152.
- State 0xB: title STAMP MENU, the editor behind it is darkened blue, help bar at the bottom. After YES on STRIP the menu comes back with STRIP
  and STRIP ALL greyed and the cursor on the first enabled row (INITIALIZE). The cursor can stand on greyed rows (cue 4 on OK).
- State 0xC: popup with NORMAL / LUSTER, the editor stays visible (help pad too). 0xD: "O or X STAMP" top right, CHANGE VIEW pad picture bottom right,
  header with money, empty help bar; loading ring until the car is there, the car turns like in the GARAGE.
- 0x12 dialog text over the car; YES leads to state 1 with the cursor on the item that was used.
- State 0x15: OVERWRITE / REATTACH at the bottom left, description to the right, in place of the pad picture.

## 11. Native state (compared with PCSX2_ref)
- Editor, picker, strip menus, popups, SET STAMP, INSPECT SHEET: 37..53 dB; the car with its sheets 41..45 dB (reflection = room picture 5, table 0x3CAAC0 entry 3).
- Picker: group 24 = dark frames, group 23 = light frame of the cursor row (sequence 0x2C1), its marker blinks with sequence 0. The S and V bars are 256 x 8.
- Strip menus: the cursor wraps; back from a dialog it stays, or goes to the first enabled row when its own is greyed now.
- 19675, 19679, 19680 (layers 14, 15) are drawn into the full-height stage and go through the vertical filter of the field copy; the figures of states 0..4 are package 19304.
- The 0x3D8CF0 boxes of section 6 are initialised data (cutting_sheets.md 4.2).
