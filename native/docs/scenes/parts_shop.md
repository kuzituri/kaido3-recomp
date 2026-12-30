# PARTS SHOP (screen 0x18)

Source: static reading of the class (vtable 0x3E2810, ctor FUN_002B77D0, update FUN_002AA8A0, OK FUN_002A7810,
CANCEL FUN_002A7300, R1 FUN_002A7200, leave hook FUN_002A9700, state enter FUN_002B38E0). Section 10 is from captures. Unmarked statements are FACT. FACT = read from code/data. OPEN = not settled (captures in section 9).
Offsets `rec+N` are in the 0xD8-byte current-car record. `sys` = save block.

## 0. Reuse (FACT that the game function is the same; native file given)
| Need | Native |
| --- | --- |
| part struct, part id, installed mark (FUN_0035CE90, 0031AE80), install (00186710), wheel brand | game/part_list.{h,cpp} `PartList` |
| store +1/-1 (00238EC0/00238E30), installed id (00186B50), turbo test, can-fit (0031B080), settings reset (003199A0), tracked/always id sets, fit/take off | game/part_change.{h,cpp} |
| set badges CRITICAL !! / GOOD (0035EAF0, 0035E840), car figures | game/car_tuning.{h,cpp} `parts_match`, `car_stats`, `tune_car` |
| fit one side (001864F0) | game/day_market.cpp |
| price (BUILD.TOC 3134), money, current car record | game/dealer.cpp |
| category icon row, row pages, badges, row light | scenes/parts_state, parts_art, parts_pages.cpp (PARTS LIBRARY) |
| stored-part list widget (002193C0), list packages, option lists | scenes/parts_*; parts_library.md §2, §5 |
| 3D part preview | scenes/parts_preview.{h,cpp}; parts_library.md §8 |
| stats block with up/down marks (FUN_00222AF0) | scenes/home_art.cpp `HomeArt::car_block` |
| host screen, money header, OK and YES/NO dialogs, fade 40 | scenes/day_shop_state/art; dealers.md |

CRITICAL !! is not a text or a rule of its own (FACT): it is the engine/turbo set badge. `parts_match` = 2 -> picture 8,
1 -> picture 9 (GOOD), 0 -> hidden; object 0x28 on the engine row page, 0x40 on the turbo page (parts_pages.cpp:303).

## 1. Entry, exit, packages
Entry: day SHOP menu item 3 -> screen 0x18 with fade. CANCEL in state 0 -> screen 0x27, fade (SHOP cursor on PARTS SHOP).
The rival popup on entering SHOP belongs to screen 0x27 (dealers.md 2.5), not to this screen.

Instance id -> BUILD.TOC number (FACT, instance table 0x3C3BE0, screen list 0x3C57C0):
| inst | TOC | inst | TOC | inst | TOC |
| --- | --- | --- | --- | --- | --- |
| 6, 7 | 19306, 19307 (OK, YES/NO popups) | 8 | 19580 | 0x75-0x78 | 19335-19338 |
| 0x79-0x81 | 19339-19347 (category pages) | 0x82 | 19350 | 0x83 | 19364 |
| 0x84 | 19351 | 0x85 | 19365 | 0x86 | 19352 |
| 0x87 | 19353 | 0x88 | 19354 | 0x89 | 19366 |
| 0x8A | 19355 | 0x8D | 19370 | 0x8E | 19358 |
| 0x90 | 19359 | 0x91 | 19360 | 0x92 | 19372 |
| 0x93 | 19361 | 0x94 | 19367 | 0x95 | 19368 |
| 0x97 | 19728 | 0x98 | 19362 | 0x99 | 19363 |
| 0x9A | 19716 | 0x9B | 19496 | 0x9C | 19497 |
| 0x9D | 19725 | 0x9E | 19498 | 0x9F | 19499 |
| 0xA0 | 19731 | 0xA1 | 19348 | 0xA2 | 19349 |

Category page instance by category g (FUN_002AB840): 0 -> 0x79, 1 -> 0x7A (car without turbo) / 0x7B, 2..7 -> 0x7C..0x81.

## 2. Cursors, input, cues
| Cursor | Widget | Keys | Start |
| --- | --- | --- | --- |
| top BUY / SELL (state 0) | 2 items | LEFT/RIGHT, wrap | BUY |
| SELL sub (1) | EQUIPMENT PARTS / PARTS TABLE | UP/DOWN, wrap | 0 |
| category g (0x10) | 8 icons | LEFT/RIGHT, wrap | 0 (ENGINE TUNE) |
| part row r (0x11) | rows of g | UP/DOWN, clamp | 0 on a category change |
| maker (0x12), level/item (0x13), option (0x14), muffler (0x1C, 0x1D), sell lists (5, 0xB) | list | UP/DOWN, clamp | 0 when entered from the level above |
| wheels strip (0x1F) | list | LEFT/RIGHT, clamp | 0 |
| side both/front/rear (0x15, 0x1E, 0x21) | 3 rows (0x1E: brand list) | UP/DOWN, clamp | 0 |
| offset and GT wing options (0x20, 0x22, 0x23, 0x24) | 3, 2, 4, 3 items | UP/DOWN, clamp | 0 |
| sell quantity (0xC) | counter 1..count | LEFT/RIGHT, **wraps** | 1 |
| all YES/NO (one shared cursor) | 0 = YES | UP/DOWN, wrap | section 7 |

Keys follow from the vtables: base widgets act on LEFT/RIGHT, the derived ones stored by the ctor on UP/DOWN.
OK = cue 0, CANCEL = cue 2 (help states: cue 4), move = cue 3, move that cannot happen = cue 4.
L2 / R2 (GUESS for the button names, as PARTS LIBRARY) page the sell lists in states 5 and 0xB (cue 3, cue 4 at the ends).
R1: state 0x11 with g = 0 or 1 -> help overlay (cue 0); states 0x1F, 0x20: next 3D view of the wheel (3 views).
Help bar button set: 7 in state 0, 2 in help states, else 6. OK is ignored in state 0x10 while the page animation runs.

## 3. States
CANCEL pops one state unless noted. In YES/NO states CANCEL only moves the cursor to NO.
"Fade" = 40-frame fade; used entering 0x12 (from g 0 or 1), 0x13, 0x16, 0x1E, 0x1E -> 0x1F, and on leaving 0xE.

### 3.1 Menus and BUY
| State | Shown | OK | Help / labels (msg) |
| --- | --- | --- | --- |
| 0 | BUY / SELL icons (0x75, 0x76) | BUY: special car (`rec+0xC4` != 0) -> 0xF, else 0x10. SELL -> 1 | help 0xD43+cur, label 0x3BB+cur |
| 1 | two items (0x98) | PARTS TABLE: store empty -> 4 else 0xB. EQUIPMENT: special car -> 2; nothing sellable fitted -> 3; else 5 | items 0xD76, 0xD77; help 0xD78+cur |
| 0x10 | 8 category icons (0x77, 0x78) + page | g=6 (wheels) -> 0x1E. g=1 and no turbo (FUN_0031B2A0 = 0) -> 0x17. Else 0x11 | label 0xD4E+g (turbo without turbo: 0xD57). Help, turbo car: g=0 0xD45, else 0xD46+g; car without turbo: g<2 0xD45+g, else 0xD46+g |
| 0x11 | part rows, fitted parts, badges | section 5.1 | 0xD5C/0xD5D family (OPEN which per row) |
| 0x12 | maker list, 5 rows (0x82, 0x84-0x87), part picture | -> 0x13 | maker names 0x9A5+m (engine), 0x9AA+m (turbo); help 0xD5C |
| 0x13 | level/item list (0x86, 0x82, 0x83, 0x85, 0x87-0x89, 0x94) with price | section 4 | "PRICE" 0x3BD, level text 0x98E+n, help 0xD5D |
| 0x14 | option of a part (0x86, 0x87, 0x8E, 0x93, 0x94) | -> 0x31 | help 0xD6E |
| 0x15 | tyres: both / front / rear | both: money < 2x price -> 0x25 else 0x30. One side -> 0x31 | labels 0x3EC, 0x3EA, 0x3EB; help 0x3F8+n; price shown x2 for both |
| 0x16 | fixed single item (dress-up rows), no choice | section 4 | |
| 0x1C | muffler list | section 4 | |
| 0x1D | muffler tip "TYPE n" (0xE06), 9 choices | -> 0x3A | help 0xD6D |
| 0x1E | wheel brands, 12 (0x8E, 0x8D, 0x94, 0x85, 0x9A) | -> 0x1F | names 0x920+n, help 0xD87 |
| 0x1F | wheel strip of that brand (0x90, 0x91, 0x8D) | -> 0x20 | help 0xD88 |
| 0x20 | wheel offset, 3 choices (0x92) | section 4 | help 0xD89 |
| 0x21 | wheel both / front / rear | as 0x15 | help 0xD8A |
| 0x22 -> 0x23 -> 0x24 | GT wing: install point (2), stay (4), end plate (3) | -> next; 0x24 -> 0x31 | msgs 0xE05, 0xE03, 0xE04 with number 0x326; help 0xDFC, 0xDFD, 0xDFE; wing row list help 0xE01 |

### 3.2 SELL
| State | Shown | OK | Notes |
| --- | --- | --- | --- |
| 2, 3, 4 | notice 0xD8B (special car), 0xD8C (nothing fitted to sell), 0xD8D (store empty) | back | |
| 5 | fitted sellable parts (0x99) | turbo kit (cat 5) -> 8. Tyre (cat 0x18) or wheel (0x27): front and rear identical -> 6, else 7 with the side of the chosen id. Cats 0x0D..0x0E, 0x10..0x14, 0x24 (FUN_00319AF0, settings part): 0x0D -> 0xA, others -> 9. Else 7 | help 0x32E |
| 6 | both / front / rear (0x9D) | -> 7 | msg 0xD90 tyre / 0xD8F wheel, items 0x31B..0x31D, count 0x329, price label 0xD8E, total = price x (2 for both, else 1) |
| 7, 8, 9, 0xA | confirm (0x9C for 7; 0x9E for 8-10) | YES -> 0xE, NO -> back | section 7 |
| 0xB | store list | -> 0xC | help 0xD7A |
| 0xC | quantity (0x9B) | -> 0xD | count 0x329, total = price x qty; arrows (obj 0x20) hidden when only 1 copy |
| 0xD | confirm (0x9C) | YES -> 0xE, NO -> back | |
| 0xE | "sold" notice 0xD80 (0x9F) | back to the list, fade. 0xB -> 0xB, or 1 if that was the last part. 5 -> 5, or 1 if it was the only one (after a turbo kit: 5 if any non-turbo-group part remains) | writes happen on leaving |

### 3.3 Turbo kit for a car without turbo / bolt-on removal
| State | Shown | OK |
| --- | --- | --- |
| 0xF | notice 0xD98: cannot buy (special car) | back to 0 |
| 0x17 | YES/NO 0xD5F: car has no turbo, buy the kit? Price = id 0x169 | NO: back. YES: money < price -> 0x1B else 0x18 |
| 0x18 | notice 0xD61 (installed) | -> 0x10 |
| 0x19 | YES/NO 0xD60: remove the bolt-on turbo (from turbo row 4). Cost 150 | NO: back. YES: money < 150 -> 0x1B else 0x1A |
| 0x1A | notice 0xD62 (removed) | -> 0x10 |
| 0x1B | notice 0x3F3 (not enough money) | -> 0x10 |

### 3.4 Purchase notices
| State | Meaning | OK | CANCEL |
| --- | --- | --- | --- |
| 0x25, 0x32 | money short (0x3F3) | back | back |
| 0x26, 0x33 | cannot fit (name + 0xD85) | back | back |
| 0x2B, 0x37 | buy? (YES/NO) | NO: back. YES: 0x2B -> 0x2C, or 0x2E if g = 5 or 6; 0x37 -> 0x38 | NO |
| 0x28 | needs a higher turbo kit (0xD93), YES/NO | YES -> 0x2C (g 5/6: 0x2E) | NO |
| 0x29/0x35, 0x2A/0x36 | same level (0xD82) / lower level (0xD83), YES/NO | YES -> 0x2C (0x29, 0x2A) or 0x38 (0x35, 0x36) | NO |
| 0x2C, 0x2D | bought, in store (name + 0x3F5) | g=6 -> 0x10. Reached from 0x28, or g=5, or g=7 row 6/9 -> 0x11. Turbo kit row (g=1,r=0) -> 0x2F. Else 0x2E | same as OK |
| 0x2E | YES/NO: equip now? (name + 0x3F6) | YES: next step below. NO: g 5/6: 0x2D if from 0x15/0x21 else 0x2C; other g -> 0x11 | NO |
| 0x2F | YES/NO turbo kit equip (0xD91, 0x2C7, 0x2C8) | YES: next step. NO -> 0x11 | NO |
| 0x30 | YES/NO: buy front and rear (0xD73) | YES -> 0x31, NO back | NO |
| 0x38 | muffler bought (name + 0x3F5) | from 0x27 -> 0x11, else 0x39 | -> 0x11 |
| 0x39 | equip muffler now? (name + 0x3F6) | YES: next step. NO -> 0x11 | NO |
| 0x31, 0x3A | "equipped" (name + 0x3F7) | -> 0x11 (g=6: 0x10) | same |

"Next step" after YES to equip (FUN_002A6BD0): g=6 -> 0x21; g=5 -> 0x15; g=7: row 7 -> 0x22, row 4 or 8 -> 0x14,
else 0x31; g=3 row 4 (cat 0x15): 0x14 if the car DB flags (copy +0x0C / +0x1C of the DB+0x108 block) are set, else 0x31;
g=2 row 0 (muffler) -> 0x1D; else 0x31.
For g 5/6 the order is therefore buy? -> equip? -> (NO: "stored" notice) / (YES: side -> 0x31).
States 0x27 / 0x34 (YES/NO 0xD81) have handlers but no path to them was found (OPEN).

Name in these texts: FUN_00318B70 (short, category name) for g=7 rows 0,4,5,6,9; else FUN_00318D20 (full part name),
followed by 0x401 (line break) and the message.

### 3.5 Help overlay (R1 in 0x11)
g=0: states 0x3B..0x43 (inst 0xA2), 9 pages, lines msg 0xCF2 + 9p + i (i 0..8). g=1: 0x44..0x4A (inst 0xA1), 7 pages,
0xCAC + 10p + i (i 0..9). OK = next page, after the last -> 0x11. CANCEL does nothing (FACT from the switch; check).
A third set 0x4B..0x4E (4 pages, 0xC8C + 9p + i) exists with no entry found (OPEN). Old/new page text boxes: 0.. / 13...
Same layout as PARTS LIBRARY state 3 (parts_library.md §6).

## 4. Choosing a part (FUN_002A6CF0, FACT), in this order
Applies to OK in 0x13, 0x16, 0x1C, 0x20. `new` = selected id, `cat` = its category (0x10..0x13 -> 0x10, 9..0x0B -> 9).
1. Levels (skipped for g = 5, 6, 7: old = none, new = 0, so the result is "buy?" 0x2B): old = level byte of the fitted part of
   `cat`, new = level byte of `new`. Muffler row (g=2,r=0): compared only when both ids are in 0x1CA..0x1E1 or both in
   0x1E2..0x1F9. LSD row (g=3,r=2): only when both are in the same group 0x212..215, 216..219 or 21A..21D.
   Not compared = old none, new 0.
2. price = price(new). money < price -> 0x32 (muffler row) or 0x25.
3. store count of `new` = 99 **and** the car cannot fit `cat` (FUN_0031B080) -> 0x33 (muffler) or 0x26.
4. g = 1, row != 0, and new level > turbo kit level (`rec+0x12`) -> 0x28.
5. same level -> 0x35 (muffler) / 0x29. New lower -> 0x36 / 0x2A. Otherwise 0x37 / 0x2B.

Buying with 99 copies stored is not blocked when the car can fit the part (the store add then does nothing, money is
still taken if not equipped). OPEN whether reachable in practice.

## 5. Part data
### 5.1 Category, row, category id
| g | rows -> cat | OK on the row |
| --- | --- | --- |
| 0 ENGINE | 0,1,2 -> 1,2,3 | 0x12 |
| 1 TURBO | 0 -> 5 kit, 1..3 -> 6,7,8, row 4 = remove turbo (only bolt-on car, FUN_0031B2A0 = 1; else dim, alpha 0.3, price label msg 0xD67 = 150) | row 0 -> 0x13; 1..3 -> 0x12; 4 -> 0x19 |
| 2 POWER | 0 -> 9 muffler, 1 -> 0x0C, 2 -> 0x0D | row 0 -> 0x1C; else 0x13 |
| 3 TRAIN | 0..4 -> 0x0E, 0x0F, 0x10, 0x14, 0x15 | 0x13 |
| 4 BODY | 0,1 -> 0x16, 0x17 | 0x13 |
| 5 TIRE | 0..3 -> 0x19..0x1C (tyre types) | 0x13 |
| 6 WHEEL | 0x27 | (state 0x1E) |
| 7 DRESS UP | 0..9 -> 0x1D..0x26 | rows 0,4,5,6,9 -> 0x16; 1,2,3,7,8 -> 0x13 |

g=7 row enable (FUN_002B7300): FUN_0031B080(cat) true; rows 6 and 9 (cats 0x23, 0x26) additionally only while the
fitted part of that category has level 0 (not bought yet). Disabled row: cue 4. FUN_0031B080 rules: cats 0x1D..0x26 need
bit (cat-0x1D) of car DB+0x2F0 (bits 10-12 also gate 0x1D); 0x12/0x13 need 4WD (DB+0x2F6 = 4). Native `can_fit_cat`.
Row name msg 0x966+cat (FUN_00319CF0). Value texts (FUN_00319C40): tyres v=0 -> 0x9A1 else 0x98E+v; cats 0x1D,
0x21-0x23, 0x26: 0 -> 0x9A1 else 0x9A2; 0x1E, 0x1F: 2 -> 0x9A0, 1 -> 0x98E, else 0x9A1; 0x20: 0x9B1+v; 0x24: 0x999+v
(0 -> 0x9A1); default 0x98E+v.

### 5.2 Ids per category (half-open ranges; FUN_0035D910)
0 = all engine parts 000-168. 1:000-078, 2:078-0F0, 3:0F0-168, 4:168-16A, 5:16A-170, 6:170-18E, 7:18E-1AC, 8:1AC-1CA,
9:1CA-1FA (0xA:1CA-1E2, 0xB:1E2-1FA), C:1FA-200, D:200-206, E:206-20C, F:20C-212, 10:212-21E (11,12,13 = its three
groups of 4), 14:21E-224, 15:224-22A, 16:22A-230, 17:230-236, 18:236-24E (19..1C: 6 each), 1D:24E-250, 1E:250-253,
1F:253-256, 20:256-25A, 21:25A-25C, 22:25C-25E, 23:25E-260, 24:260-265, 25:265-269, 26:269-26B, 27:26B-30E. (hex)

Stock id by engine kind e = `rec+0x0A` (FUN_0031AA80): cat 1: 0x1E*e; 2: 0x78+0x1E*e; 3: 0xF0+0x1E*e; 9/0xA: 0x1CA+6e;
0xB: 0x1E2+6e; every other category: the first id of its range (0x10..0x13: 0x212/0x212/0x216/0x21A; 0x18..0x1C: 0x236).

### 5.3 What is offered
Candidates = shop stock bits `sys+0x45EC` (100 bytes) AND category range, then:
- g=0: engine-kind set (0x5014F0 + 100e) and the chosen maker's set (0x501680 + 100m).
- g=1 rows 1..3: maker set 0x501880 + 100m.
- muffler: cat 9 and engine-kind set.
- wheels: cat 0x27, then only ids of the chosen maker (`PartList::wheel_maker`: first two letters of the file name in TOC 2869, 11 makers;
  `wheel_brand` is the model series). Row 11 = NORMAL (0x26B).
- state 0x16: stock and category, count forced to 1.
Item n = n-th set bit. Option list length (0x14): 4 when g=3, else 3; muffler tip (0x1D): 9. Fitted part is marked (FUN_0031AE80).
Option "current" marks: cat 0x15 `rec+0x26` (if `rec+0x25`), 0x21 `+0x36` (if `+0x35`), 0x25 `+0x3E` (if `+0x3D`),
muffler tip = `+0x1C + 3*+0x1D` (if `+0x1B`). Option names: cat 0x15 msgs 0x9B5+i, 0x25 0x9B9+i, 0x21 numbered (0xE06).
Also in state 0x13 one row-3 list marks item i by `rec+0x34 == i+1` (category g of that test: OPEN).
Wheel offset: always 3 choices (count set to 3 in the ctor, no other write found); no tyre-width limit like
parts_library.md 4.2.4 was seen.
Maker page: a maker row is marked when the fitted part of that category is of that maker with level != 0 (FUN_0031AD80).
`sys+0x45EC` is set by event action 0x1A (game/day_rules.cpp) and the story tick reads it (day_advance.cpp), i.e. it is
"parts released to the shop". new_game.md and `owned_parts_bits` (day_market.cpp) call it "owned parts": naming conflict.

### 5.4 Prices and figures
Buy = price(id) (u32 table BUILD.TOC 3134). Sell = trunc(price x 0.6) per copy. Tyres/wheels "both" = 2 x price.
Turbo removal = 150. No discounts found.
Figures: the list states call FUN_00222AF0(rec, 0, hovered id) (sell states: mode 2 with the stock id). Use
`tune_car`-style "copy the record, install the id, `car_stats`" then `car_block(..., marks=true)`: msg 0x313 up /
0x314 down, lower weight counts as better. OPEN: hidden or not for tyres/wheels (PARTS LIBRARY shows no compare there).

### 5.5 Sell lists (FUN_0021B150)
Fitted (state 5): tracked ids (0x5004E0) minus always-owned (0x500470) minus cats 4, 0x23, 0x26, intersected with the
installed ids (FUN_001860E0); front and rear are counted. PARTS TABLE (0xB): store bits AND tracked AND NOT always.
Same list widget as PARTS LIBRARY SCRAP (car_select.md 8), with count column.

## 6. Save writes (all on **leaving** a notice, not on YES; FUN_002A9700)
Store: count byte `sys+0x4650+id` (max 99), bit in `sys+0x4960`. Money u32 `sys+0xD70`, clamped to 0..999,999,999.
Record write: whole `rec` to the current car (FUN_00258410; FUN_00258590 when `sys+0x387C` = -1).
Each purchase is charged exactly once.

| Leaving -> to | Effect |
| --- | --- |
| 0x2C, 0x2D, 0x2E, 0x2F, 0x38, 0x39 -> 0x10 or 0x11 (bought, not equipped) | g=7 row 6/9: install directly, write, refresh row mask. Else store +1. money -= price |
| 0x31, 0x3A (equipped) | turbo kit row: turbo reset A below, then equip B, money -= price. g not 5/6: equip B, money -= price. g 5/6: side equip C (front / rear / both); money -= price, x2 for both |
| 0x18 -> 0x10 | install id 0x169, write, money -= price(0x169) |
| 0x1A -> 0x10 | for cats 5..8 with level: store +1 the fitted id, install stock (0x16A, 0x170, 0x18E, 0x1AC); install 0x168; write; money -= 150 |
| 0xE, from PARTS TABLE | qty times: store -1, money += sell price |
| 0xE, from fitted | install the stock id, money += sell price. **No store add.** Details below |

- A (FUN_002B6C10): for cats 6, 7, 8 with level != 0: store +1 (if count < 99), install stock.
- B (FUN_002B7090): old = fitted part of the category (groups 0x10, 9 as above); if not stock and count < 99: store +1.
  Then options into `rec`: g=7 row 4 `+0x36`; row 8 `+0x3E`; row 7 `+0x39` = item+1, `+0x3A..0x3C` = the three wing
  cursors; g=3 row 4 `+0x26`; muffler `+0x1A` = (cat != 0x0A), `+0x1C` = tip % 3, `+0x1D` = tip / 3. Install id, write.
- C (FUN_002B6F60(side)): old on that side; if not stock and count < 99: store +1. g=6: offset `rec+0x2C` (front) /
  `+0x30` (rear) = chosen offset. Install on that side (001864F0), write. No settings reset when buying.
- Selling fitted: turbo kit (cat 5): first A (dependents go to the store, not sold), then stock kit. Settings cats
  (FUN_00319AF0): reset them (FUN_003199A0: ROM `+0x6B`, wing `+0x6A`, suspension `+0x58..0x63`, LSD `+0x52..0x55`,
  gearbox `+0x40..0x51`), then stock. Tyre/wheel: chosen side front or rear: stock there, money += price.
  "Both" (checked in the instructions, subu at 0x2AA3C8 then addu at 0x2AA3FC): install front, money -= price (floor 0),
  install rear, money += price. **Net 0** although state 6 displays 2 x price as the total (if money < price, money
  ends at price). Reproduce the code; capture 9.1 only confirms. Buying "both" does charge 2 x price.
- After a sale the list is rebuilt and the cursor clamped.
Leaving the screen itself writes nothing more. No counters or event flags were seen in this class (OPEN: rival/event
side effects of SHOP are in screen 0x27).

## 7. Questions and notices
| msg | State | Buttons, default | Condition |
| --- | --- | --- | --- |
| 0xD5F / 0xD60 | 0x17 / 0x19 | YES/NO, not reset | no turbo, open TURBO / row "remove turbo" |
| 0xD61 / 0xD62 | 0x18 / 0x1A | OK | turbo installed / removed |
| 0x3F3 | 0x1B, 0x25, 0x32 | OK | money < price |
| name + 0xD85 | 0x26, 0x33 | OK | 99 stored and not fittable |
| 0xD93 | 0x28 | YES/NO, YES | turbo part above kit level |
| 0xD82 / 0xD83 | 0x29,0x35 / 0x2A,0x36 | YES/NO, **NO** | same / lower level |
| name + 0x3F4 | 0x2B, 0x37 | YES/NO, YES | buy |
| name + 0x3F5 | 0x2C, 0x2D, 0x38 | OK | bought |
| name + 0x3F6 | 0x2E, 0x39 | YES/NO, YES | equip now |
| 0xD91 | 0x2F | YES/NO, YES | equip turbo kit |
| 0xD73 | 0x30 | YES/NO, YES | front + rear |
| name + 0x3F7 | 0x31, 0x3A | OK | equipped |
| 0xD7B | 7, 0xD | YES (0x2C7) / NO (0x2C8), YES | sell; total label 0xD8E |
| 0xD92 | 8 | YES/NO, YES | sell turbo kit |
| 0xD7C + name + 0xD7D | 9 | YES/NO, YES | sell a settings part (settings reset warning) |
| 0xD7E / 0xD7F | 0xA | YES/NO, YES | sell ROM (cat 0x0D) |
| 0xD80 | 0xE | OK | sold |
All YES/NO states share one cursor byte (0 at screen creation). Sell confirms 7-0xA are set to YES on entry from 5.
0x17, 0x19 and 0xD do **not** reset it: they show whatever it last was (after a CANCEL: NO).

## 8. Animation
Sequence id(slot): slot 0 = in (input waits for it, FUN_002B2C40), 1 = out (FUN_002B21B0), 2 = loop. Lengths: take from
the package; those shared with PARTS LIBRARY are in parts_library.md §6. Other lengths are not listed here.
| Event | inst: sequences |
| --- | --- |
| enter 0 | 0x75: 0x3D(0), 0x231(1); not coming from 1 also 0x75: 0x3E, 0x76: 0x3F, 0x40(loop) |
| 1; 5 and 0xB; 6 | 0x98: 0x224, 0x225; 0x99: 0x17D; 0x9D: 0x38F, 0x390 |
| 7/0xD; 8-0xA; 0xC; 0xE | 0x9C: 0x180, 0x181; 0x9E: 0x226, 0x227; 0x9B: 0x17E, 0x17F; 0x9F: 0x228, 0x229 |
| 0x10 | 0x77: 0x41, 0x42(loop); 0x78: 0x43; page: 0x50, 0x52 (no turbo) / 0x54, 0x56, 0x57, 0x58, 0x59, 0x5A, 0x5B by g |
| 0x12 | 0x84: 0x17B, 0x17C; 0x87: 0x255 (from 0x11) |
| 0x13, 0x16 | 0x87: 0x255; 0x94: 0x25D, 0x25E; 0x93: 0x268, 0x269; 0x97: 0x39C |
| 0x1C/0x1D; 0x1E | 0x94: 0x25D, 0x25E; 0x8E: 0x287, 0x94: 0x25D/0x25E, 0x8D: 0x261, 0x9A: 0x375 |
| 0x1F; 0x20; 0x22-0x24; 0x2F | 0x90: 0x262, 0x263, 0x264/0x265 scroll; 0x92: 0x266, 0x267; 0x93: 0x268, 0x269; 0xA0: 0x3A1, 0x3A2 |
| scrolls | lists 0x25F / 0x260; dress-up row page 0x252 / 0x253 |
| help | 0xA2: in 0x4A, loop 0x4B, out 0x4E, turn 0x4D, 0x298. 0xA1: in 0x44, loop 0x45, out 0x49, turn 0x47/0x48, 0x297 |
| popups | OK popup inst 6, YES/NO inst 7 (open FUN_0021D2C0, close 0021C220) |

Packages used per list (FACT: instances referenced by the draw function; box numbers OPEN except where
parts_library.md §5 lists the same package): 0x12 = FUN_002AF9B0: 19352, 19350, 19351, 19365, 19353.
0x13 = 002AEEF0: 19352, 19350, 19364, 19366, 19354, 19365, 19353, 19367. 0x14 = 002AEBF0: 19352, 19358, 19367,
19353, 19361. 0x15 = 002AE7F0: 19352, 19367, 19366, 19355, 19354, 19365, 19353. 002ADE80 (muffler, GUESS): 19352, 19367,
19365, 19354. 0x1E = 002AC870: 19358, 19367, 19370, 19365, 19716. 002ABF40 (wheels): 19360, 19370, 19372, 19359,
19354, 19365. Draw order, money header (FUN_00227C50) and help bar (FUN_00227760) as in the other menus.
Layer of the 3D preview (FUN_0020F230): command 1 = preview record (hovered part fitted); 4 = camera by row
(state 0x13, g=7: row 1 -> 6, 3 -> 8, 7 -> 0x0D, 8 -> 0x0E; state 0x16: row 0 -> 0x0B, 4 -> 0x0A, 6 -> 0,
9 -> 0x0C with commands 0x0E/0x0F = 1; caliper -> 5; wheels -> 0x0F + view). Other rows OPEN.
Stats block packages (garage_render.md): mode 0 = TOC 19305, mode 2 (sell) = TOC 19739.

### 8.1 Boxes (part numbers) per package, from the draw functions
| State (draw fn) | TOC: box = content |
| --- | --- |
| 0, 1 (002B1CE0) | 19335: 8 = label 0x3BB+cur. 19362: 0x10, 0x11 = items 0xD76, 0xD77 |
| 0x10/0x11 (002AFE90) | 19338: 0x1A = category label. Turbo page: 8 = 0xD67, 9 = 150, object 0x3B alpha 1.0 bolt-on / 0.3 |
| 0x12 (002AF9B0) | 19365: 3 = text. 19350: 4 = text, 5 shown. 19351: rows 0x2D+i = level names (+0xD97) |
| 0x13 (002AEEF0) | 19367: 8+i row, 2+i mark, 0/1 arrows, 0x3A highlight, 0x3B frame. 19354: 2 = 0x3BD, 3 = price. 19366: 0/1, 2/3 = shape + text. 19364: 3 = text. 19350: 4, 5 |
| 0x14 (002AEBF0) | 19367: 8+i = name, 2+i mark. 19353: 3 |
| 0x15 (002AE7F0) | 19367: 8, 9, 10 = 0x3EC, 0x3EA, 0x3EB. 19355: 3. 19366: 0..3. 19354: 2, 3 price. 19365: 3 |
| 0x1C/0x1D (002ADE80) | 19367: as 0x13; 0x1D rows 0xE06 n. 19354: 2, 3. 19365: 3 |
| 0x22-0x24 (002ACCE0) | 19361: 0x24+i row, 0x28 highlight, 0x326 "n", title 0xE05/0xE03/0xE04. 19354: 2, 3. 19365: 3 |
| 0x1E (002AC870) | 19367: 8+i brand, 0/1 arrows. 19370: 0, 1. 19365: 3 |
| 0x1F-0x21 (002ABF40) | 19359: 0x1F name, 8/9/10 marks, 0xB/0xC arrows, 0x22 cursor. 19372: rows 0x18+i = 0x3EC, 0x3EA, 0x3EB (side). 19354: 2 = 0x3BD, 3 |
| 5 (002B1050) | 19363: 3 = 0xD8E, 4 = price |
| 6 | 19725: 0x33 = text, 0x34 = 0xD8E, 0x35 = total, 0x36+i = 0x31B+i, 1 = count 0x329, 0 shown |
| 7-0xA, 0xD | 19497 (7, 0xD) / 19498 (8-0xA): 0x2B = question, 0x2C = 0xD8E, 0x2D = total, 0x2E = YES, 0x2F = NO, 1 = count |
| 0xC | 19496: 1 = count, 0x1D = 0xD8E, 0x1E = total, 0x20 = arrows |
| 0xE | 19499: 0x1B = 0xD80 text, 0x1C = 0xD8E, 0x1D = total, 1 = count |
| 0x2F (002AB960) | 19731: 0x23 = 0xD91, 0 = YES, 1 = NO. Other purchase dialogs use popups 6/7 |

Pairs of row groups: the first is the gold light (cursor only, blinking), the second the white rows: 19362 18/19, 19351 51/52 (50 = Equip
marks), 19367 61/62 (58 arrows, 59 marks), 19361 41/42, 19372 27/28, 19497 and 19498 50/51, 19725 59/60, 19731 37/38, 19345 62/63.
19335: 9 title, 10 label bar, 11 icons, 12 gold cards, 13 opening frames. 19340: texts 0 name, 1 price. 19352 part 6 (white ramp) is not seen.
0x1E: all texts appear when 0x287 (50) has ended. 19573 part 1 = title PARTS TABLE. Words in dark blue: bank 4.

Pages with the 3D car on 19352: part 6 (ramp) is drawn over the scene with alpha 0.8; without the car it is not seen. 19728 (BOMEX) is not seen.
Help overlay: a page turn takes 40 labels before the next OK. 0x1D: the Equip mark stands at `+0x1C + 3*+0x1D` for any muffler.
0x15: tab 19355 = level of the tyre. The head lamps are lit on the LIGHT page, the small lamps on the WINKER TUNE page (lamp switch, parts_library.md 8.3): lens and glow of the race at full strength, 38 - 41 dB.

## 9. OPEN and the capture that settles each
1. Sell tyres/wheels "both": confirm net 0 (money before/after selling a pair; leave without saving).
9. Empty candidate list (nothing released for a row/maker): OK in 0x11/0x12/0x13 tests no count; what is shown and
   what OK does is OPEN (read FUN_0035C690 for an empty set; capture on an early save).
2. Boxes not identified in section 8.1 (picture-only boxes of 19336-19338, 19352, 19353, 19360, 19716; 19728; the
   category page boxes built by FUN_002AFE90): read the package layouts, then captures of 0, 0x10, 0x12, 0x13.
3. Help bar message in 0x11/0x13 per row, and the stats block on tyre/wheel lists: captures of those rows.
4. CANCEL in the help overlay (code shows no case): press it there. Entry to 0x4B..0x4E and 0x27/0x34: none known.
5. 3D preview camera per row and view: captures of muffler, wing, wheels, caliper rows (compare parts_library.md §8).
6. Fade on leaving/entering, input lock lengths: frame capture of state 0 in and 0x10 -> 0x11 -> 0x12.
7. 0x16 rows (dress-up single item): what the list page shows (one row with price).
8. Order in which 0x2D is chosen over 0x2C after NO on equip for tyres/wheels (cosmetic, both same text).

## 10. Seen on the reference (captures 2026-12-25, a normal car without turbo)
- State 0x10: no row is lit, all 8 icons bright, the chosen one gold. State 0x11: the other 7 icons are dimmed, the row light is on,
  "R1 ENGINE TUNE HELP" / "R1 TURBO TUNE HELP" under the rows of g = 0 / 1. The big category letter behind the title has its own colour per category.
- Level text column of the rows: maker + level (engine), "L LEVEL 2" (muffler), NORMAL, "----" (not fitted: dress-up, tyre types not on
  that axle). Tyre page: columns FRONT and REAR. Wheel page: FRONT WHEEL, REAR WHEEL with name and size.
- g = 1 without turbo: title BOLT ON TURBO, one row with the price 350,000CP; question, "turbo fitted" notice, then the page TURBO TUNE
  (5 rows, TAKE AWAY TURBO 150,000CP) with icon 1 still chosen in state 0x10. The badge NA in the car block becomes TURBO.
- 0x12: tab = row name; "Equip" mark left of the fitted maker's row; bar at the bottom: Equip, row name, fitted part. 0x13: second tab =
  maker (only after 0x12), PRICE box under the header, Equip mark left of the fitted level (only the fitted maker's list), bottom bar only after 0x12.
- The question stands over the page, the rows behind it are dimmed. The header money changes when the notice is left, not before.
- After "equipped" the page is state 0x11 with the same row. The badge changes at once (CRITICAL -> MODERATE after one new part).
- CANCEL (triangle or square) in a question only moves the cursor to NO; circle and cross are both OK.
- 0x1E: maker logo picture at the right (white panel), bottom bar with F / R fitted wheels. 0x1F: 3D car from the side, 8 pictures, name over the
  strip, arrow at the end, PRICE box, "R1 CHANGE VIEW". 0x20: NORMAL SIZE / +1 INCH UP / +2 INCH UP panel over the strip. No car figures there.
- 0x16 (rally kit): 3D car with the part, tab = row name, PRICE box, car figures with marks, empty help line.
- SELL: title and label stay from state 0; 5 has the tab EQUIPMENT, box PURCHASE PRICE (0.6 x price), 10 lines, scroll bar, "L2 PAGE UP" above and
  "R2 PAGE DOWN" below when there is more, empty help line, car figures without the part (marks). After a sale the next part moves up into the
  same line. 0xB: tab PARTS TABLE, count column, no car figures, help 0xD7A. 0xC: small panel (price box, name, "1/ 1"). 0xD: the panel grows and
  shows the question and YES / NO. 0xE: "sold" text in the panel.
- On leaving state 0 the SHOP menu opens with the ring and the car, cursor on PARTS SHOP.
