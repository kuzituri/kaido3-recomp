# PARTS LIBRARY (screen 0x17), from TUNE UP (0x2C)

Static study only (Ghidra + package data); never seen running. Marks: FACT (FUN_) = read in code/data, GUESS = inferred, OPEN = unknown.
Shared rules (cues, package helpers, mask alpha 1.0 / 0.3, text kinds, help bar, popups, fade) are those of setting.md 1 and 6; part ids, categories, stock, names: rom_setting.md 3.1 and car_select.md 8 (`game/part_list.*`).
`scr` = screen object, `rec` = its copy of the 0xD8-byte car record (`scr+0x2A4`). `rec+0xC4` (rival kind) is not `scr+0xC4` (entry mode).

**Result in one line:** fit store parts to the current car (EQUIPMENT), delete spare parts from the store (SCRAP PARTS, **no money is gained**), return fitted parts to the store (TAKE OFF PARTS). RAM only: record and store; no memory-card call seen.

## 0. Code, entry, exit
ctor FUN_002A5400 (vtable 0x3E27D0, factory FUN_0020DCA0 case 0x17); update 0029C7F0, OK 0029B660, CANCEL 0029B4F0, popup-OK 0029B090, **leave-state hook 0029BDB0** (vtable +0x14), enter-state 002A3100, redraw 002A4F80, in/out polls 002A2720 / 002A2020. (FACT)

- `scr+0xC4` = 0 only when the previous screen is 0x1F (another reuse with a passed-in record; states 4, 5 and part of the rules differ; **not documented**). From TUNE UP it is 1; all below assumes that.
- `scr+0xC8` = TUNE UP sub-menu cursor (`TUNE UP scr+0xCE`): 0 EQUIPMENT (start state 0), 1 SCRAP PARTS (state 0x15), 2 TAKE OFF PARTS (state 0x18). (FACT)
- TUNE UP refuses (popup, FUN_002F6C10): EQUIPMENT if `rec+0xC4` is 2 or 3 (msg 0xDE3); SCRAP if the store bit set is empty (0xB20); TAKE OFF if nothing is removable (installed parts minus level-0 ids minus category 4) or `rec+0xC4` 2/3 (0xDE4). OK -> 0x17 with 40-frame fade.
- Leaving: CANCEL with an empty state stack -> the previous screen (TUNE UP). TUNE UP then re-enters its sub menu with the same row (tune_up.md "Initial cursor").
- Cursor at entry: category `scr+0xCA` = 0, row `scr+0xD8` = 0. List cursors reset to 0 whenever state 0 or 1 is left (FUN_0029BDB0).

## 1. Keys and widgets
Commands: 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL, 0x1000 = R1, 0x400 / 0x2000 = L2 / R2 (GUESS). Cues: OK 0, CANCEL 2, move 3, blocked 4.

| Cursor | States | Rule |
| --- | --- | --- |
| category icons `scr+0xCA` | 0, 0x18 | FUN_00217D30: LEFT/RIGHT, wraps, skips masked. Each move replays the page's entry sequence; OK/CANCEL are ignored until it ends, LEFT/RIGHT still work (FUN_0029C7F0) |
| rows `scr+0xD8` | 1, 0x19 | UP/DOWN, step 1, **clamp, no wrap, dimmed rows are not skipped** (FUN_00215C50 / 00215D70); OK on a dimmed row = cue 4 |
| lists (`+0x10C`, `+0x118`, `+0x128`, `+0x134` + top) | 6-0x11 | UP/DOWN, clamp, no wrap (FUN_00213D40 / 00213E50). State 0xE has the base widget (vtable 0x3E1820): directions OPEN (probably LEFT/RIGHT) |
| YES/NO `scr+0x168` | 0xB, 0x16, 0x1C (0x12) | UP/DOWN, 0 = YES, **preset YES**; CANCEL only moves it to NO. As setting/rom dialogs they wrap (FUN_00217A70); 0x12 clamps (FUN_00217510) |
| scrap list `+0x14C` / top `+0x158` | 0x15 | the CAR PARTS list (FUN_002193C0); L2/R2 page it (FUN_002191F0 / 00219160) |
| scrap quantity `scr+0x15C` | 0x16 | LEFT/RIGHT -1/+1, clamp 0..(spares-1); shown +1; arrows hidden at the ends |

Other keys: R1 in state 1 with category 0 or 1 opens help (state 3). R1 in states 0xE / 0xF cycles the preview view (`scr+0x148` 0..2, camera 0x0F + n). Every other state ignores R1.

**State stack** (`scr+0x3C`, depth `scr+0xBC`): entries {state, fade flag}; OK pushes, CANCEL pops one. Flag 1 = the step uses the 40-frame fade, in both directions (FUN_0020C0C0): state 1 -> any list or preview page, 0 -> 0xD, and back (0xC/0x13 -> 1/0, 0x17 -> 0x15, 0x1D -> 0x19/0x1A). Entry sequences replay only when `scr+0x298` (that flag) is set or on icon moves. CANCEL in 2, 0x13, 0xC, 0x14, 0x17, 0x1A, 0x1D acts like OK. CANCEL in help (3) does nothing (cue 4). Confirm NO pops one.

## 2. Categories
Icons msg 0xD4E+n: ENGINE, TURBO, POWER TUNE, POWER TRAIN, BODY TUNE, TIRE, WHEEL, DRESS UP TUNE; TAKE OFF adds 8 = ALL (0xD56). Category ids are the part-list categories; kind name msg = 0x966+cat (FUN_00319CF0).

| n | Rows (`scr+0xD8`) -> category (FUN_0029ADD0) | Record bytes (current part) | Page package |
| --- | --- | --- | --- |
| 0 | 3 rows: 1, 2, 3 (engine A/B/C) | pairs +0x0B, +0x0D, +0x0F (kind +0x0A) | 19339 |
| 1 | 4 rows: 5 turbo kit, 6, 7, 8 | +0x12; +0x13, +0x15, +0x17 | 19341 |
| 2 | 3 rows: 9 muffler, 0xC, 0xD ROM | +0x19..; +0x1E; +0x1F | 19342 |
| 3 | 5 rows: 0xE gearbox, 0xF, 0x10 LSD, 0x14 suspension, 0x15 | +0x20; +0x21; +0x22/23; +0x24; +0x25 | 19343 |
| 4 | 2 rows: 0x16, 0x17 | +0x27; +0x28 | 19344 |
| 5 | 3 rows: both / front / rear tyre (cat 0x18; types 0x19..0x1C) | front +0x29.., rear +0x2D.. | 19611 |
| 6 | wheels (cat 0x27). EQUIPMENT: page only as hover preview (front, rear). TAKE OFF rows: both / front / rear | +0x2B (id), +0x2C (offset); rear +0x2F, +0x30 | 19346 (TAKE OFF 19612) |
| 7 | EQUIPMENT 8 rows: 0x1D..0x22, 0x24, 0x25. TAKE OFF 10 rows: 0x1D..0x26 | 0x1D +0x31, 0x1E +0x32, 0x1F +0x33, 0x20 +0x34, 0x21 +0x35, 0x22 +0x37, 0x23 +0x38, 0x24 +0x39, 0x25 +0x3D, 0x26 +0x3F | 19347 |

(FACT: rows and FUN_00186B50 byte offsets; names of cats 0xF, 0x15..0x17, 0x1D.. come from 0x966+cat.)

Header of each page: current part names in the value boxes (FUN_002A16A0..002A0420). Extras: ENGINE shows the engine-set badge (FUN_0035EAF0 on `+0x0A`) and TURBO the turbo-set badge (FUN_0035E840 on `+0x12`): result 2 -> sprite id 8, 1 -> id 9, else hidden. (Msg 0xD57 for a car without turbo exists but the category is masked, so TUNE UP never shows it.) **In states 0 / 0x18 the page of the hovered icon is already drawn** under the icon row (FUN_002A1890).

**Category mask** (`scr+0xCC`): 0xFF (TAKE OFF 0x1FF), bit 1 cleared when the car has neither factory turbo (DB+0x2C5) nor bolt-on (`rec+0x11` = 1) (FUN_0032CB90).
**Row mask** (`scr+0xE8`, FUN_0029A5A0; dim 0.3 = no). For cats 0x1D, 0x22, 0x23, 0x26 the installed part does not count.
- EQUIPMENT: n=6 all; n=5 row enabled if that side's candidate set is non-empty; others: (store + installed + dress-up filter, see 4.1) minus level-0 ids is non-empty.
- TAKE OFF: n=5: rows 1/2 if the side's tyre level byte != 0, row 0 if either; n=6: same with wheel byte; others: the installed part is removable (FUN_001860E0).

## 3. States
Help = bar msg (`FUN_00227760`). Popups: instance 6 (OK only, 19306) / 7 (YES/NO, 19307).

### 3.1 EQUIPMENT
| State | Page | OK | Help |
| --- | --- | --- | --- |
| 0 | 8 icons | n=6 -> 0xD (fade); else -> 1 | 0xDE5+n |
| 1 | rows | dim row: cue 4. FUN_0031B080(cat) false -> 2 (0x27 always passes, so wheels are never refused). Else n=5 -> 7; n=2 row 0 -> 0x10; n=7: cats 0x1D,0x22,0x23,0x26 -> 0xA, 0x24 -> 6, 0x20 -> 9, else -> 7; all other -> 6 | 0xDED; n=5: 0xDEF+row |
| 2 | popup "cannot fit" (0xDEE, arg kind name) | back | 0x32E |
| 3 | R1 help overlay; pages: n=0 9 pages, n=1 7 | next page, after last: back | 0x32E |
| 6 | part list (tyres: level list) | cat 0x15 with a non-level-0 part on a car with DB+0x114 or +0x124 != 0 -> 9; 0x24 -> 8; cats 6-8 with part level > `rec+0x12` -> 0x14; else 0xB | 0xDF6 (0x24: 0xE01) |
| 7 | tyres: 4 types (0x19..0x1C); others: option list | tyres: dim type: cue 4, else -> 6. 0x25 non-level-0 and 0x24 -> 9; else 0xB | 9: 0xDFA; 0x24: 0xDFD; 0x1E/0x1F: 0xDFF; else 0xE01 |
| 8 | option (0x24 install point) | 0x24 -> 7; else 0xB | 0x24: 0xDFC |
| 9 | option (colour etc.) | -> 0xB | 0x15: 0xDFB; 0x25: 0xE02; 0x24: 0xDFE; 0x20: 0xE00 |
| 0xA | 3D preview of dress-up cats 0x1D/22/23/26: **no list**, the part is the first id of the candidate set (same for 0x21's part) | -> 0xB | 0x32E |
| 0xB / 0x12 | confirm (YES/NO) | YES -> 0xC / 0x13; NO -> back | 0x32E |
| 0xC / 0x13 | "done" popup | back to state 1 (wheels: state 0); **write happens here** | |
| 0xD | wheels: both / front / rear | -> 0xE | 0xDF7 |
| 0xE | wheel list (thumbnails) | -> 0xF | 0xDF8 |
| 0xF | wheel offset, 1..3 choices | -> 0xB | 0xDF9 |
| 0x10 | muffler list | level-0 -> 0x12, else 0x11 | 0xDF6 |
| 0x11 | muffler tip, 9 choices "TYPE n" (0xE06) | -> 0x12 | 0xDFA |
| 0x14 | popup "needs turbo kit level" (0xE13) | back | |

Option flows: **0x24 GT wing**: 6 wing -> 8 install point (2, "INSTALL POINT" 0xE05) -> 7 stay type (4, 0xE03) -> 9 end plate (3, 0xE04) -> 0xB. **0x25**: 7 -> 9 (3 colours 0x9B9.. YELLOW, BLUE, WHITE). **0x15**: 6 -> 9 (4 colours 0x9B5.. BLACK, RED, GOLD, WATER BLUE; title 0xE07 CALIPER COLOR is GUESS). **0x21**: 7, 3 choices. **0x20**: state 9 (count = list size). The option that is currently fitted is marked (FUN_00297460: 0x24 point/stay/plate = `rec+0x3A/3B/3C`, 0x25 `+0x3E`, 0x21 `+0x36`, 0x15 `+0x26`, muffler `+0x1C + 3*+0x1D`).

Confirm popup (FUN_0029D8E0): 0xB/0x12: part name, then 0x401 (line break), 0x3F6; turbo kit (cat 5): 0xE12 instead (says turbo parts go to stock parts); 0x1C for cat 5: kind name + 0xE14. Done: name, 0x401, 0x3F7. 0x14: 0xE13.

### 3.2 SCRAP PARTS
| State | Page | OK | CANCEL |
| --- | --- | --- | --- |
| 0x15 | store list (help 0xE08). Same rows as CAR PARTS (car_select.md 8, `PartList::spares`, "fitted" column) | empty list: nothing; else -> 0x16 (quantity 1) | leave to TUNE UP |
| 0x16 | popup 19575: name + 0xE09, "n / count" (msg 0x3FC), YES/NO | YES -> 0x17, NO -> back | cursor to NO |
| 0x17 | "done" popup: name + 0xE0A | -> 0x15; if all copies removed and fewer than 2 distinct parts were in the store: leave to TUNE UP with fade | same as OK |

### 3.3 TAKE OFF PARTS
| State | Page | OK | Help |
| --- | --- | --- | --- |
| 0x18 | 9 icons | ALL -> 0x1C; else -> 0x19 | 0xE0B; ALL 0xE11 |
| 0x19 | rows | dim: cue 4. cat 0x23 / 0x26 -> 0x1B; else -> 0x1C | 0xE0B |
| 0x1B | warning popup (kind name + 0xE0C: the part will not return to the store, GUESS) | -> 0x1C | |
| 0x1C | confirm YES/NO: name + 0xE0D (ALL: car name msg 0x16+car id, + 0xE0F) | YES -> 0x1D, NO -> back | |
| 0x1D | done: name + 0xE0E (ALL: car name + 0xE10) | ALL: leave to TUNE UP. Else if the removable parts left on the whole car exceed `scr+0x160` (the number this step removes, FUN_002975C0) -> 0x19, else 0x1A | |
| 0x1A | popup 0xDE4 "nothing left to take off" (GUESS from the msg use) | leave to TUNE UP | |

## 4. Writes (FACT)
All happen in FUN_0029BDB0 **when leaving** state 0xC/0x13 (fit), 0x17 (scrap), 0x1D (take off), not on YES. Screen teardown also calls it (FUN_0020DAC0 -> vtable +0x18, +0x14), so the two exits without a state change (ALL, last scrap) write too.
Store: count byte `sys+0x4650+id` (add: +1, max 99, bit set in `sys+0x4960`; remove: -1, min 0, bit cleared at 0) (FUN_00238EC0 / 00238E30). Record: whole `rec` -> current car (FUN_00258410, or FUN_00258590 when `sys+0x387C == -1`).

### 4.1 Candidate list (FUN_0029A0B0)
`(store bits | level-0 id list 0x500470 | installed part of the category) & category set (0x500550 + 100*cat)`, and for cats 1, 2, 3, 9 `& engine-kind set (0x5014F0 + 100*rec+0x0A)`. Removed: ids 0x168, 0x24E, 0x250, 0x253, 0x256, 0x25A, 0x25C, 0x25E, 0x260, 0x269 (so ECU stock and dress-up "none" are never offered). Ascending id. Installed part is marked.

Tyres / wheels (FUN_00299890): three sets (both, front, rear) from store + level-0 + installed per side; in "both" a part with fewer than 2 copies (store + fitted on either side) is dropped, level-0 excepted. In one-side lists the part fitted on the other side is not marked.

### 4.2 Fit (FUN_002984A0)
Store change = (parts that left the car) minus (parts that came on); same part cancels out. Level-0 parts never enter or leave the store.
1. Single categories: install chosen part (FUN_00186710); old part returns, new one is taken.
2. Cat 5 turbo kit: also cats 6, 7, 8 are reset to level-0 (old ones returned).
3. Tyres/wheels: install on front and/or rear (side 0 both, 1 front, 2 rear; FUN_001864F0); "both" consumes 2 copies.
4. Wheel offset choice k (0..2): `rec+0x2C` / `+0x30` = k per side; for "both" each is `min(k, trunc(20 - f))` with f = field +0x50 of FUN_00185E90 for that side's **tyre** (`rec+0x29/2A`, `+0x2D/2E`). Number of choices = `min(trunc(20 - f), 2) + 1` (f: larger of both sides).
5. Options (FUN_00297530): muffler `+0x1C` = c % 3, `+0x1D` = c / 3 (answers rom_setting.md OPEN); 0x24 `+0x3B` = stay, `+0x3A` = point, `+0x3C` = plate; 0x25 `+0x3E`; 0x21 `+0x36`; 0x15 `+0x26`. Choosing the level-0 part of 0x15 / 0x25 writes 0.
6. **Settings reset only if the new level is lower** (FUN_003199A0): ROM 0xD: `+0x6B`=0; 0x24: `+0x6A`=0; 0x14: `+0x58..0x63`=0; 0x10-0x13: `+0x52..0x55`=2; 0xE: `+0x40..0x51`=0.
Refusals: FUN_0031B080: exterior cats 0x1D..0x26 need the matching bit of car DB+0x2F0 (bit = cat-0x1D; 0x1D also needs bits 10, 11, 12); 0x12/0x13 need 4WD; turbo parts above the kit level (state 0x14); engine kind via the list filter. No class or special-car test inside this screen.

### 4.3 Scrap
Leaving 0x17: remove the chosen quantity from the store. **Nothing else: no money, no record change.**

### 4.4 Take off (FUN_00297930)
- Single: if installed != level-0: return it to the store, install level-0 (by engine kind). Options reset to 0. Cats 0x23 / 0x26: install level-0 but **do not return** the part. Cat 5: also 6, 7, 8 returned and reset. Settings reset as 4.2.6, unconditionally. Tyres/wheels per side (wheel offset = 0).
- ALL: every installed non-level-0 part returns (tyres/wheels: front and rear each) except categories 4, 0x23, 0x26; then the record's parts are reset to standard (FUN_0032C9F0) and ROM, gearbox, suspension, LSD, wing settings reset. A bolt-on turbo car (FUN_0031B2A0 = 1) keeps it: id 0x169 (`rec+0x11`) is installed again.

## 5. Lists and preview
| List (inst) | Used for | Rows | Part numbers (c = visible row) |
| --- | --- | --- | --- |
| 19570 (0x161) | state 6 for n=0, and n=1 rows 1-3 only | 5 (+1 scrolling), pitch 32 from y 165 | maker prefix box 2c+2, level box 2c+3, fitted mark 0x14+c, arrows 0 / 1, row light group 0x5A |
| 19361 (0x93) | cat 0x24, states 6-9 | 4 at (88,157+32k) | box 0x24+c, mark c, light 0x29; title 0xE03/4/5, "n" |
| 19367 (0x94) | every other list of states 6-9, 0x10, 0x11 | 5 (+1), pitch 32 from y 160 | box 8+c, mark 2+c, arrows 0 / 1, light 0x3D (highlight object 0x3A) |
| 19359 (0x90) | 0xE wheels | horizontal strip at (64,304) | thumbnails 0xD+c (picture = id - 0x26C; id 0x26B: 0xA9), name box 0x1F, marks 8 (fitted), 9 front, 10 rear, arrows 0xB / 0xC |
| 19372 (0x92) | 0xD side, 0xF offset | 3 rows at (256,277+32k) | box 0x18+c (side msg 0x31B+c; offset text FUN_00319020), parts 0x15+c shown for c < count, light 0x1B |
| 19580 | scrap (as CAR PARTS) | 10 | car_select.md 8 |

Scrap list contents: store bits & tracked set 0x5004E0, minus level-0 ids (FUN_0021B150 mode 0). OK takes the n-th bit of the unfiltered store, which matches as long as the store holds only tracked ids (GUESS).

Fixed numbers on other packages:
| Package | Boxes / parts |
| --- | --- |
| 19338 / 19577 icons | category name box 0x1A / 0x1D; mask group 0x1D / 0x20 (states 1, 0x19: only the chosen icon bright); light group 0x1E / 0x21 |
| 19339, 19341, 19342, 19343, 19344 | row r: label box 2r, fitted name box 2r+1; light group 0x24, 0x3D, 0x24, 0x3C, 0x18; badge object 0x28 (19339), 0x40 (19341) |
| 19611 tyres | labels 0, 1, 3; front/rear values 2, 4; light 0x22 |
| 19346 wheels hover | front boxes 0 label, 1 wheel name, 2 offset; rear 3, 4, 5 |
| 19612 wheels TAKE OFF | labels 0, 1, 4; names 2, 5; offsets 3, 6; light 0x2E |
| 19347 dress up | 5 rows: label 2+2k, value 3+2k; arrows 0 / 1; light 0x4A |
| 19366 tyre bar | front maker / level boxes 0, 1; rear 2, 3 |
| 19370 current wheels | names front, rear in boxes 0, 1; part 8 hidden in 0xD |
| 19571 / 19572 titles | box 3 (part kind name; tyres: side msg 0x31B+side) |
| 19575 scrap popup | name 0x28, "n / m" 0x29, YES 5, NO 6, arrows 0 / 1 |

**Frame and draw order on list pages** (FUN_0029FE80, 0029EC00): header, help bar, frame (wheels 19584; cats 0x1D/22/23/26 19368; else 19352), title 19571, tyre bar 19366 (tyres), 19572 title, list, then the 3D preview or the **part picture 19353** (inst 0x87), then the stats block.
19353 picture index: n=0: row+6 if `rec+0x0A` = 3 else row+3; tyres 14; cat 5:17, 6:9, 7:16, 8:0, 0xC:2, 0xD:12, 0xE:15, 0xF:1, 0x10:10, 0x14:13, 0x16:11, 0x17:18; other cats: none (3D).

- Stats block with compare: `FUN_00222AF0(rec, 0, hovered part id)` for every list except tyres and wheels (what it compares: OPEN).
- No money or price anywhere.
- **3D preview** (FUN_0029EC00 / 0029E8F0 / 0029E070): the car from the save with the hovered part and option installed (never written), for dress-up (n=7), cat 0x15, muffler (cat 9, its own layer), state 0xA and wheels 0xD-0xF. Calls FUN_0020F230(1, rec), (2, day), (3, cam), (4, view), (5, snap on change). Full account in section 8. Views: 0x15:5, 0x1E:6, 0x1F:7, 0x20:8, 0x21:10, 0x24:0xD, 0x25:0xE, 0x1D:0xB, 0x22:9, 0x23:0, 0x26:0xC, wheels 0x0F..0x11. Other lists draw no 3D.
- **Full car reload** (FUN_0020F230(0, car)): entering state 0 after 0xC in n=6 (wheels), state 1 after 0xC in n=5 (tyres). TUNE UP also reloads on return from 0x17. Other fits show at that return.

## 6. Packages and animation
Instance list 0x3C5740 (instance table 0x3C3BE0, 12 bytes each). Packages drawn: 19569 / 19576 (0x160 / 0x168) title + name bar, EQUIPMENT / TAKE OFF; 19338 / 19577 (0x78 / 0x169) icon row; 19573, 19574, 19575 (0x165/6/7) scrap title, frame, popup; 19580 (8) scrap list; pages in section 2; help overlay 19349 (n=0) / 19348 (n=1); list packages in section 5; popups 19306 / 19307; 19555 (0x4F, 0x1F mode only). 19500 (0x123) is looked up but no draw call was found in the functions read: **not drawn** (what is behind the 2D: OPEN).
Order: title, icon row, page, help overlay, popup; lists replace the page; top header FUN_00227C50 and help bar FUN_00227760 as in all menus.

Help text in the overlay (19348/19349, 13 boxes + 13 boxes): page p shows msgs `0xCF2 + 9p + i` (n=0, i 0..8) or `0xCAC + 10p + i` (n=1, i 0..9); old page in boxes 0.., new page in 13.. while turning (FUN_002A01E0).

Each package slot 0 = in, slot 1 = out (FUN_002A2020), slot 2 = loop. Out sequences are waited on only when the step has no fade.

| Event | Sequences (frames) |
| --- | --- |
| EQUIPMENT in | 19569: 0x218 (30) + loop 0x219 (140); 19338: 0x43 (34) |
| TAKE OFF in | 19576: 0x221 (30) + loop 0x222 (140); 19577: 0x223 (35) |
| page in (n = 0..7) | 0x50, 0x54, 0x56, 0x57, 0x58, 0x283, 0x5A / TAKE OFF 0x284, 0x5B (30 each) |
| entering state 1 (not from help) | slot 3 of 19339 (0x51, 20) / 19341 (0x55, 20), showing part 0x26 / 0x3C (probably the "R1 HELP" label, GUESS) |
| help in / out | n=0: 0x4A (40) + loop 0x4B (140) / 0x4E (10); n=1: 0x44 (40) + loop 0x45 (140) / 0x49 (10). Page turn: n=0 0x298 with step 0x4D; n=1 0x297 with 0x47 / 0x48 (all 20) |
| list titles in | 19571: 0x251 (20); 19353: 0x255 (20); 19366: 0x25A (20); 19572: 0x21A (20), out 0x21B (10) |
| list in / out / scroll | 19570: 0x24D (30) / 0x24E (18) / 0x250, 0x24F (6); 19367: 0x25D (30) / 0x25E (20) / 0x25F, 0x260 (6); 19361: 0x268 (30) / 0x269 (18); 19359: 0x262 (35) / 0x263 (17) / 0x264, 0x265 (6); 19372: 0x266 (30) / 0x267 (18); 19370: 0x261 (20) |
| dress-up row page scroll | 19347: 0x253 / 0x252 (6) |
| scrap in | 19574: 0x21D (40) + loop 0x21E (140); 19573: 0x21C (20); popup 19575: 0x21F (25) / 0x220 (24) |

Row light: FUN_00221590 + FUN_00220E50 over the light groups of section 5; arrows and highlights blink with 0x2B.
Start: TUNE UP's 40-frame fade, then the entry sequences; input is accepted when they end (about 35 frames, GUESS).
Leaving: TAKE OFF ALL and the last scrap ask for the 40-frame fade (FUN_0020B7D0 a2 = 1). Root CANCEL: fade flag OPEN.

## 7. Open
1. 3D preview: see section 8 (open points in 8.8).
   Nothing seen running: check layout, draw order, slot numbers and the Japanese popup texts against captures.
2. Msg ids 0xDE4 / 0xE0C meanings, state 0x1A text, names of categories 0xF, 0x15..0x17, 0x21, 0x25.
3. Commands 9, 0xE, 0xF of FUN_0020F230 are lamp switches for cats 0x25 / 0x26, not muffler calls (8.3).
4. The 0x1F entry mode (`scr+0xC4 == 0`): states 4/5 (bolt-on turbo install/removal, msgs 0xD5F..0xD62), 0xD67.

## 8. 3D preview

Static only. `layer` = the object at `mgr+0x88` (`mgr` = *0x4FEB98), `mgr+0x8D` its kind. Reference pictures: `build/native_ref/pcsx2/menu/lf/p_04560` (bonnet), `ld/p_04800` (muffler under the confirm popup).

### 8.1 Layer kind per state (FACT: FUN_0020F690, screen 0x17 branch)
| State | Kind | `mgr+0xAC` (loading-cover UI instance, 8.5) |
| --- | --- | --- |
| 0 | 2 | -1 (none) |
| 6-9 | 2 | 0x1A |
| 0xA | 2 | 0x1C |
| 0xD-0xF | 2 | 0x1D |
| 0x10-0x13 | **6** (muffler) | 0x1A |
| every other state | 2 | 0x1C |

- **Kind is not the same as "3D visible".** The draw hook FUN_0020F0E0 is called only by FUN_0029EC00 (states 6-9, 0x10, 0x11; only if category icon n = 7, cat 9 or cat 0x15), FUN_0029E8F0 (0xA) and FUN_0029E070 (0xD-0xF). The confirm / kit popups FUN_0029D8E0 (0xB, 0xC, 0x12, 0x13, 0x14) call the drawer of the page they came from (`scr+0x108`), so the 3D stays behind the popup. States 0-5 and 0x15-0x1D draw no 3D (in state 1 the kind-2 object exists but gets no message). (FACT)
- Kind 2 is the GARAGE layer (vtable 0x3E31B0, 0xA40 bytes): mirrored car, floor sheet (TOC 19614), shadow, car, the same lights and composite as GARAGE (garage_render.md). Differences: camera (8.2), screen shift, view orbit, lamp bits. The picture behind the car is 2D art (8.7); the room picture of cmd 2 is the environment (reflection) map. (FACT for the object)
- Kind 6 (vtable 0x3E3120, 0xB0 bytes): one muffler mesh, with **room 6 = TOC 0xB28+6 = 2862** loaded as its environment picture (draw flags 2|4; flag 4 feeds the env map, flag 1 is not set, so no visible room: GUESS for flag 2). No car, floor, reflection or shadow. Light block 0x3CA9C0 (the GARAGE one). (FACT)
- A kind change (2 <-> 6, i.e. entering / leaving the muffler lists) destroys the old object after the fade counter `mgr+0x4C` is 0 and builds the new one (FUN_0020F280), so coming back reloads the whole car. (FACT)

### 8.2 Kind 2: messages, camera, views
Messages per redraw (FUN_0029EC00 / E8F0 / E070), handler FUN_00366520:

| cmd | Argument | Effect |
| --- | --- | --- |
| 1 | preview record (8.3) | update car; reload only if needed (8.4) |
| 2 | 4 in entry mode 0x1F; else `scr+0x8EC == 0` = 1 at night (`sys[0xD14] == 1`), as GARAGE | environment (table 0x3CAAC0, 12-byte records {env id, 0.5, 1.0}) |
| 3 | list states 6-9: 1; states 0xA, 0xD-0xF: 0 | camera preset; **takes effect at the next cmd 5 or load** |
| 4 | view number | turntable / view row |
| 5 | 1 = snap, 0 = ease | apply preset + row; **zeroes the turntable angle** |

Presets (0x30 bytes at 0x3CAB00 + 0x30*n: eye vec4, target vec4, horizontal fov, int x, int y):
| n | eye | target | fov | x, y shift (px) |
| --- | --- | --- | --- | --- |
| 0 (A, GARAGE) | (0, 1.65, 10) | (0, 0.53, 0) | 33 | 0, 0 |
| 1 (B, list pages) | (0, 1.65, 10) | (0, 0.45, 0) | 40 | 120, 0 |

The shift moves the picture **right** by x (stored as `layer+0x20 = -16*x`, used as a screen offset of the 3D draws). Projection law as GARAGE: fx = 320 / tan(fov/2), fy = 0.9125 fx (B: 879.2 / 802.3).

Views of screen 0x17 (FACT: FUN_0029EC00 / E8F0 / E070): cat 0x15 brakes 5, 0x1E 6, 0x1F 7, 0x20 8, 0x21 10, 0x22 9, 0x23 0, 0x24 0xD, 0x25 0xE, 0x1D 0xB, 0x26 0xC, wheels 0x0F + `scr+0x148` (R1 cycles 0..2).

Row table: 8 floats at **0x3CAB60 + 0x20*view** = {pitch0, yaw0, dolly0, spin0, pitch1, yaw1, dolly1, spin1} (radians; spin in the GARAGE unit, step = spin * 0.25 deg per update).
- snap (cmd 5 arg != 0, and at build): pan = 0, pitch/yaw = (pitch0, yaw0), dolly = dolly0.
- always: targets = pan 0, (pitch1, yaw1), dolly1; spin = spin0 at once, spin target spin1.

| view | pitch0, yaw0, dolly0, spin0 | pitch1, yaw1, dolly1, spin1 |
| --- | --- | --- |
| 0 | 0, 0, 0, 2 | 0, 0, 0, 1 |
| 5 | 0, -3.14159, 0, 0 | 0, -3.14159, 0, 0 |
| 6 | 0.4, -1, 0, 0 | 0.15, -2, 2, 0 |
| 7 | 0.4, 1, 0, 0 | 0.15, 2, 2, 0 |
| 8 | 0, 1, -1, 0 | 0, 2, 2, 0 |
| 9 | 0.4, -1.5708, 0, 0 | 0.05, -2, 2.5, 0 |
| 0xA | 0.4, -1, 0, 0 | 0.15, -2, 3, 0 |
| 0xB | 0, 0, 8, 30 | 0.2, 0, 0, 1 |
| 0xC | 0, -2.2, 0, 0 | 0, -2.2, 0, 0 |
| 0xD | 0.2, 0, 1, 0 | 0.2, -0.785398, 6, 0 |
| 0xE | 0.4, -1.5708, 0, 0 | 0, -1.5708, 3.5, 0 |
| 0xF | all 0 | all 0 |
| 0x10 | 0.1, -0.523599, 0, 0 | 0.1, -0.523599, 0, 0 |
| 0x11 | 0.1, 0.523599, 0, 0 | 0.1, 0.523599, 0, 0 |

(Rows 1-4 belong to other screens.)

Per-update overrides of the targets, taken from the **current** view number (cmd 4) once the car is loaded (FACT: FUN_003662E0; pan = (x, y)):
| view | override | constants |
| --- | --- | --- |
| 9 | pan.x = 0.5 | 0x3CADA0 |
| 0xC | pan.x = 1.0, dolly = 4.0 | 0x3CADD8, 0x3CADE0 |
| 0xD | pan = (f[0x5C0] - 0.15, f[0x5C4] - 0.4) | 0x3CADA8, 0x3CADB0; f = mounting point of the blade: header +0x20 of mesh 0x1E + 5n + 4, plus the body height (checked with captures of the PARTS SHOP) |
| 0xF | pan = 0, dolly = 0 | |
| 0x10 | pan = (f[0x420] - 0.4, -0.38), dolly = 5 | 0x3CADB8, 0x3CADC8, 0x3CADD0; f[0x420] / f[0x440]: per-car axle position, GUESS |
| 0x11 | pan = (f[0x440] + 0.4, -0.38), dolly = 5 | 0x3CADC0 |

Motion (FACT: FUN_00367300, once per 3D update, one update per redraw):
`pan += (panT - pan) / 10; angle += wrap_pi(angleT - angle) / 10; dolly += (dollyT - dolly) / 10; spin += (spinT - spin) / 20;` (divisors 0x3CAAA0 / A8 / B0 / B8). Turntable (FUN_003658D0, after that): if spin != 0, `theta -= spin * 0.25 deg`. So view 0 is exactly the GARAGE turntable (2 -> 1), view 0xB a fast spin-in; **all other views leave the car still** and only move the camera.

Camera composition (FACT: FUN_00153B80): R = rotation yaw (about Y), then X (pitch), then Z = 0, then translation by pan; the target is moved by pan, `eye - target` is rotated by R, then the eye is moved `dolly` units toward the target. Positive dolly = closer (start/end of view 6 in the captures agree: GUESS). Yaw / pitch signs: **OPEN**. With the nose at -X (car_setup.cpp) a plain right-handed RotY of the eye by yaw -2 would put the nose to screen right, but p_04560 shows it lower left; render view 6 both ways and compare.

**When cmd 5 is sent** (FACT): (a) by the screen, when `scr+0x29C` is set (armed on state entry from the fade flag) and FUN_0020F020 reports that a load it has seen as busy is now ready; wheels then use the argument `scr+0x2A0 == 0`, lists and 0xA use 1. (b) Wheels only, outside that test: whenever `scr+0x2A0 != 0`, cmd 5(0). That flag is set by **R1** in 0xE / 0xF (FUN_0029AF60: `scr+0x148` = 0..2 cycling, `+0x2A0 = 1`) and on entering 0xD from 0xE. So R1 sends cmd 4 (new view) and cmd 5(0): pose and pan **ease** to the new row, so views 0x10 / 0x11 get their yaw. (c) By the loading cover FUN_0020A910 when it ends (kind 2 only; snap argument is a left-over register, OPEN). Cmd 5 also zeroes the turntable angle.

Observed (menu/lf frames 05420 and 06140, about 60 vsyncs after entering the bonnet list again): the camera is again near the start pose of view 6 and still moving (interlace combing), while 04560 (100 vsyncs after the first entry) shows the end pose. So the port should restart the row from its start pose on **each** entry. Which call does this when nothing is reloaded is OPEN.

### 8.3 How the hovered part gets onto the car (FACT)
Each redraw builds a **copy** of the current car record (0xD8 bytes; the save is never written) and sends it with cmd 1:
- Lists (FUN_0029EC00): FUN_00186710(copy, hovered part id `scr+0x102`), then FUN_00297530 applies the option cursors (`scr+0x118`, `+0x128`, `+0x134`), section 4.2.5.
- State 0xA (FUN_0029E8F0): installs the first candidate id only, no options.
- Wheels (FUN_0029E070): FUN_001864F0 puts the hovered wheel on the front and/or rear (side `scr+0x128`), offset = `min(scr+0x134, trunc(20 - tyre f))` into `rec+0x2C` / `+0x30`; state 0xD shows the unmodified record.

Lamp switches (FUN_002A3100, state entry; cmd 9 / 0xE / 0xF set car draw bits, not muffler calls): in option states and 0xA cmd 9 = (cat == 0x25), cmd 0xE and 0xF = (cat == 0x26); wheel states clear all three. GUESS: 0x25 head-lamp colour, 0x26 a second lamp part. GARAGE clears them every vsync.

### 8.4 Reload, load waits, partial change (FACT: FUN_00365CA0, FUN_003617C0)
The record is turned into a description; compared with the loaded one:
- **Full reload:** model id (car, wide body 0x23), carbon bonnet (`+0x32`), carbon boot (`+0x33`), the extra-resource list, description byte 0xC (from `rec+0xBC`), the 6 bytes `rec+0xBD..`; always on the first cmd 1.
- **Partial, no wait:** exhaust, wing, mud flap, roof, cats 0x21 / 0x22, stickers, paint. Cat 0x25 bytes are copied without a compare.
- Wheels / tyres have their own two resource slots, rebuilt when their part records differ; the ready test used here (FUN_00366D10 mode 2) does not wait for them.
- While kind 2 is not ready the draw hook does not run the 3D update: **no car and no 3D backdrop**, only the loading cover (8.5). The native port does not need to reproduce the disc wait (only for `--load-waits`).

### 8.5 Loading cover (FACT for the mechanism)
`mgr+0x94` is a small state machine (FUN_0020A910: in -> loop while not ready -> out; after the first time a hold of 9+1 updates before the out) on the UI instance `mgr+0xAC`: 0x1A = TOC 19706, 0x1C = 19708, 0x1D = 19709 (sequences in / loop / out: 0x35A / 0x35B / 0x35C for 0x1A, 0x360 / 0x361 / 0x362 for 0x1C, 0x363 / 0x364 / 0x365 for 0x1D). The pictures were not looked at (OPEN).

### 8.6 Muffler viewer, kind 6 (FACT unless marked)
Messages per redraw (FUN_0029EC00, cat 9), handler FUN_00362C10. **Command numbers differ from kind 2:**
| cmd | Argument | Effect |
| --- | --- | --- |
| 1 | `scr+0x118` = tip cursor 0..8 | tip |
| 2 | 1 if the hovered part's level is 4 or 5 | mesh variant |
| 0 | FUN_0031B300(car id) != 0 | class 0 / 1: camera preset and shift |
| 3 | 1 | mesh visible |
| 4 | 1, once when ready | apply the view row (snap) |

In state 0x10 the tip is whatever `+0x118` holds (0 after entry). Class 1 car ids: 6, 0xC, 0x15, 0x16, 0x17, 0x1B, 0x1C, 0x24, 0x26, 0x29, 0x5D, 0x64-0x66, 0x7F, 0x80, 0x86, 0xA0-0xA3, 0xB3, 0xB5, 0xB9, 0x27.

Model: **TOC 2871** (1043344 bytes, loader FUN_00176250 / FUN_001760C0): container of 3 chunks = model package class 0, model package class 1, one TIM2 (both use it). Each model package has **18 meshes; mesh = tip*2 + (level 4/5 ? 1 : 0)**. Class 0 meshes are long in X (about 1.1-1.3 units), class 1 long in Z. (checked by parsing the file)

Camera tables (0x30 bytes at 0x3CAE10 + 0x30*class, layout as 8.2 presets): both classes eye (0, 0.6, 2.9), target (0, -0.05, 0), fov 35, shift x 120, y 0. View rows (0x3CAE70 + 0x20*class, layout as 8.2): class 0 pitch 0.1, yaw 1.0, dolly 1.1; class 1 pitch 0.1, yaw 0.7, dolly 0.2; spin 0 (no rotation, no easing). Pan, written every update (FUN_00362DF0): class 0 = (-0.25, -0.05) from 0x3CAEB0 / 0x3CAEB8; class 1 = words 0x501AF8 / 0x501B00 (BSS, no writer found: GUESS 0, 0). No turntable.

### 8.7 Draw order and native status
Order on screen: the UI packages' **layer-15 parts are behind the 3D**, the other layers above it. Screen 0x17 packages with layer-15 parts include the frames 19352 (3 parts), 19368 (1) and 19584 (4) (instances 0x86, 0x95, 0x163) (FACT from the package data); the arc / grid art seen behind the car and the muffler is of this kind (GUESS; GARAGE does the same with 19500, `garage_scene.cpp` draws the first `under` UI draws into the 3D target before the car). Titles, lists, stats and popups are above the car (captures). The floor sheet is drawn full width at x 0..640, y 224..416 (FUN_00365790) and is **not** moved by the camera's x shift. No 3D clip rectangle was seen.

Native code that already covers parts of it:
- `scenes/garage3d.*`: `Garage3D::read_car(toc, game, save)` / `use_car` / `emit(gs, yaw, stages, backdrop)`: car, wheels (`append_wheels`, tyre / rim from `carsetup`), mirror, floor (`floor_quad`), shadow, env maps (room picture day / night).
- `formats/car_parts.*`: `look_of`, `add_wing`, `add_exhaust`, `set_mud_flaps`, `fill_pictures` (bytes 0x31-0x3C: cats 0x1D-0x24, wide body, carbon, stickers); `formats/car_setup.*`: wheel kinds, paint, caliper colour (0x25 / 0x26 of the record).
- `render/model_xform.h`: preset A view / projection only; `turntable_yaw_deg` = view 0.
- A preview record can reuse these by fitting the part (`game/part_change.*` `fit_part`) into a **copy** of `SaveData` and calling `read_car` on it.

Missing: preset B and the x shift (car, mirror, shadow; not the floor sheet); free view matrix (orbit / pan / dolly) with the rows, overrides and easing above; lamp switches for cats 0x25 / 0x26 (record `+0x3D..+0x3F` is not read by `look_of`); muffler viewer (TOC 2871 + room 2862); loading cover.

### 8.8 Facts from PCSX2_ref
* The nose of the car is at +X; the eye is at x = -sin(yaw) * d, z = cos(yaw) * d.
* Highlight map (env layer B, GS 16128) follows the camera. With V = the view rows (right, down, forward), the light in map space is
  V * (l.x, -l.y, l.z) for the cars and V * l for the muffler (mean error 0.07..0.09 of 255 against the GS memory). For preset A this is the
  same as the old rule F * V^T.
* The muffler reflects with the strength of the destination alpha and takes the disc value +0x10 as ambient.
* The wheel list shows 8 pictures; the ninth only while the list moves.

### 8.9 OPEN
1. Views 0x10 / 0x11 (R1 in the wheel list) are ported but were not compared.
2. Which call restarts the pose on a re-entry without reload; snap argument of the loading cover's cmd 5.
3. Car-object fields used by views 0xD, 0x10, 0x11.
4. Loading-cover pictures; look of the cat 0x25 / 0x26 lamp bits.
5. Class 1 muffler pan (BSS words); what draw flag 2 of the room picture draws.
6. Which layer-15 parts are visible in each state (not compared part by part).
