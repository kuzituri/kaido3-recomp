# DAY SHOP (screen 0x27) and the car dealers (0x14, 0x2E, 0x2D)

Static analysis of SLPM-66022. Screens 0x27 and 0x14 (first purchase, CASH, plate NO) are compared with PCSX2_ref, see section 0;
the rest has not been checked against a capture.
FACT = read from the code or rendered from disc data. GUESS = inferred. OPEN = not resolved.

"sys" is the save structure (FORMATS.md 8b). "car record" is the 0xD8-byte record. "cardb(m)" is
the 0x1C00-byte record of model m in BUILD.TOC 2870 (`formats/car_db.h`).

## 0. Measured on PCSX2_ref (first purchase after NEW GAME, 2026-12-25)

Port: `game/dealer.*`, `scenes/day_shop_state.*`, `scenes/day_shop_art.*`, hosted by `garage_scene.*`.

- SHOP menu: the background 19331 is at rest from the first picture (0x3A is not replayed), the label too. Gold card = parts 7..11.
- Maker page: the label, arrows and gold frame come at label 32; the large logo appears at rest about label 24 (no zoom 0x26).
- Cars: the ring is already full at the first picture and the cover under it is the backdrop 19334. The figures are those of the
  catalogue: floats of the car DB at +0x28C power, +0x290 its rpm, +0x294 torque, +0x298 its rpm (HOME computes its own, e.g. 5600 for 5700 rpm).
- Reflection of the car: environment 3 of table 0x3CAAC0 {id, 0.5, third column 0.5} = room TOC 2859; both layers of the
  environment map (room and highlights) are weighted with the third column (1.0 in GARAGE).
- Payment panel 19588: gold frames = parts 12..14; the disc of a greyed TRADE stays, only its text is grey.
- About 2 labels pass between the end of an out-animation and the next panel. The price box is hidden on the plate question.
- The header shows the old amount of money until the picture is black.
- HOME after it: lines 0x9FD..0x9FF with the unread information (sys+0x584C + 16 i == 0, count +0x6AB4), mails (byte 0 == 0 in both
  boxes) and BBS posts (byte 0 == 1; board k > 0 only with bit k - 1 of sys+0x49C4).
- Result: at rest 36.0 dB or more on every compared stop. Under 35 dB only frames in which a panel or a row of frames opens
  (3380, 3620, 4612..4628, 4820..4836) and 4005, 4308 of capture `sq1`: 30..34 dB.

Not built: the 3D car behind the SHOP menu, the rival popup, SHOP items 1..4, the slide of the maker and
colour rows, `FUN_0032B030`. The trade path is built but not compared.

DEMONSTRATION MODEL, STATE CAR and the car list (built, used car dealer compared with captures of PCSX2_ref):
- FACT: DEMONSTRATION MODEL opens screen 0x2A, the TEST RUN of TUNE UP, with the record of the car on sale (FUN_0034D6E0, previous screen 0x2D / 0x2E). SHORT CUT MENU is grey there. CANCEL on the tiles leads back.
- SEEN: after any of the three the panels come in again. The turntable starts from 0 after the test run and the list; behind STATE CAR it stood still.
- SEEN: STATE CAR has the tabs of 19552 (SPEC, EQUIPMENT only), and shows 0 days and 0 km for an owned car. FACT: EQUIPMENT is refused if record +0xC4 is not 0.
- SEEN: after the car list the price of an owned car in the used car dealer is made with the part factor 0.1 instead of 0.125 until the next key.
- Result: 33 - 36 dB while a car turns; the lower values come from the car itself, as on the other pages. The opening of a panel 24 - 31 dB. Not compared: the tuning car dealer, the new car dealer, the race of the test run.

## 1. Common things

- Screens (FACT): 0x27 SHOP menu (ctor `FUN_002F3D40`, vtable 0x3E2B30), 0x14 NEW CAR DEALER
  (`FUN_00290290`, 0x3E2750), 0x2E USED CAR DEALER (`FUN_00309350`, 0x3E2CB0), 0x2D TUNING CAR
  DEALER (`FUN_003023C0`, 0x3E2C70), 0x18 PARTS SHOP (`FUN_002B77D0`, 0x3E2810), 8 DRESS UP SHOP
  (`FUN_002649D0`, 0x3E2260), 0x19 owned car list (car_select.md §7).
- Vtable slots (FACT): +0x10 build, +0x14 leave-state hook (where sys is written), +0x1C update,
  +0x20 redraw, +0x24 state enter, +0x2C in-poll, +0x30 out-poll.
- Pad command bits (FACT, as in parts_library.md): 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK,
  0x20 CANCEL, 0x1000 R1; 0x400/0x2000 = L2/R2 (GUESS).
- Cues `FUN_0020CFD0` (FACT): 0 OK, 2 CANCEL, 3 moved, 4 blocked/unchanged.
- Each dealer keeps a state stack. OK pushes the next state, CANCEL pops. Some steps use the
  40-frame fade.
- Instance table 0x3C3BE0 (12 bytes: TOC, pictures, VRAM blocks); screen resource lists
  `PTR_DAT_003C5EA0[screen]` (u16 instance ids, end 0xFFFE). Common instances 0..9, 0x25..0x27
  (TOC 19425 backdrop, 19426, 19484), 0xF1..0xF7, 0x143 are left out below.

## 2. Screen 0x27 (SHOP menu)

### 2.1 Packages (FACT)

| instance | TOC | use |
|---|---|---|
| 0x6A | 19331 | icons, label |
| 0x6B | 19330 | icons |
| 0x6C | 19653 | rival challenge popup |
| 0xAD | 19445 | popup: rival number |
| 0x12E | 19526 | popup: news record |
| 0x1F | 19711 | listed by the screen; use OPEN |
| 7 | 19307 | YES/NO dialog |

The title "SHOP" is part of the package.

### 2.2 Cursor, mask, texts (FACT)

- Cursor = item 0..4 (LEFT/RIGHT icon widget). Mask of enabled items:
  - 0x03 while an event of type 9 is queued (`FUN_00353110(sys+0xD0B8, 9)`; the new-game first day);
  - else 0x0F if the current car's rec+0xC4 is 2 or 3;
  - else 0x1F.
- Current car: `sys+0x387C` (index into the owned list; -1 = the record at sys+0x3880). Owned list:
  head s16 sys+0xE40, links 4 bytes each at sys+0xD74 (next s16, record index s16), records
  sys+0xE48 + 0xD8*r, count s16 sys+0xE44.
- Initial cursor from the previous screen: 0x14→0, 0x2E→1, 0x2D→2, 0x18→3, 8→4; from 0x15 by the
  dealer it came from (0x14→0, 0x2E→1, 0x2D→2); otherwise 0.
- Label = message 0x3E0+item: NEW CAR DEALER, USED CAR DEALER, TUNING CAR DEALER, PARTS SHOP,
  DRESS UP SHOP. Help bar = message 0xBE3+item.

### 2.3 Sequences and drawing (FACT)

- State 0: 0x6A highlight blink on the cursor icon (`FUN_00220E50`), text object 0x11 = label,
  object 0x14 shown by mask (`FUN_002217C0`); 0x6B; header money (`FUN_00227C50`); help bar.
  Object group 0x15 is the highlight.
- State enter: 0x6A seq 0x3A slot 0 (only when coming from screen 0x0C), 0x3B slot 1 (loop);
  0x6B seq 0x3C slot 0.
- 3D: while no type-9 event is queued, the current car is drawn behind the menu (`FUN_0020F230`:
  set car, view calls (2,0), (3,1), (4,0); (5,1) once loaded). View values OPEN.
- Button help set (mgr+0x7C): 6 in the popup or with type 9 queued, else 7.
- Music: OPEN (day HOME uses BGM 1, night 2).

### 2.4 Keys and returns (FACT)

- CANCEL (state 0 only): HOME, screen 0x0D if sys+0xD14 == 1 else 0x0C.
- OK: item 4 → screen 8. Item 2 → 0x2D. Item 1 → 0x2E. Item 0 → 0x14 (fade), but first the popup if
  an event type 2 sub 0 is pending. Item 3 → 0x18 (fade), popup if type 2 sub 2 is pending.

### 2.5 Rival challenge popup (items 0 and 3, `FUN_00353110`)

- State 1 (news, OK only → state 2). 0x6C seq 0x2E9 slot 0, 0x2EA slot 1 (loop); 0xAD seq 0x12F,
  0x130; 0x12E seq 0x1B8. Text object 0 of 0xAD = message 0x13B3+rival (RIVAL_nnn). 0x12E object 2 =
  rival name (`FUN_00319FC0`), object 3 (`FUN_00319FB0`), picture from news record
  `FUN_0031F930(idx)` (0x184 bytes, TOC 3101). 0x6C parts 4/5 show frames 4/5 (item 0) or 6/7 (item 3).
- State 2: YES/NO dialog 7, message 0xECD. YES is value 0 (GUESS). On YES with the event found: if
  `FUN_00327D20` == 2 (story rival) `FUN_0022E460(sys)`, else queue a type-3 record
  (`FUN_0022CDE0`, from the course records sys+0x49CC + 6*n and day/night sys+0xD14).
  YES and NO both continue to 0x14 / 0x18, and leaving state 2 removes the type-2 event.
  CANCEL does nothing in states 1 and 2.

## 3. NEW CAR DEALER (screen 0x14)

### 3.1 Data (FACT)

- Models on sale: 264-bit set at sys+0x3BE0 (9 words). A second set at sys+0x3C04 holds models with
  cardb+0x2E4 != 0 (only the used market's slot 6 draws from it).
- The set is filled by the reward rules, BUILD.TOC 3135 (u32 count; u32 offset per rule; rule =
  {u32 nConditions, u32 nRewards, u32 type, conditions 8 bytes {kind, arg}, rewards 8 bytes}).
  Reward kind 0x19 (arg = model) calls `FUN_002396A0`: sets bit sys+0x3BBC, then adds the model to
  +0x3BE0, or to +0x3C04 if cardb+0x2E4 != 0. A model with cardb+0x2E0 == 2 that the player already
  owns is not added. The one rule without conditions gives the starting set. Other conditions are
  mostly kind 65 (course record n: s16 sys+0x49CE+6n != 0); evaluator `FUN_002374D0` /
  `FUN_00236150`, run at new game and at the day change.
- Maker of a model = cardb+0x2F5 (ids 0..17). Car names by **model** id: short = message 0x142+model,
  full = 0x16+model. Source of the maker name in 0xDA3: OPEN.
- Makers shown: those with at least one car in the set. Cars shown: set ∩ maker, by model id.
- Colour: 0..cardb[0x1BC4]-1. Maker 17 has no colour step.
- Maker logo frame by maker id 0..17: 1,5,8,9,10,11,16,17,18,0,2,6,7,12,13,14,19,15
  (`FUN_0021F720`). DAIHATSU is maker 1. The starting rule gives models of makers 1..8 only, so on the
  first day maker 0 is masked and DAIHATSU is first. The cursor is initialised to 0; that the widget
  moves it to the first set bit is a GUESS.

### 3.2 Packages (FACT)

| instance | TOC | | instance | TOC |
|---|---|---|---|---|
| 0x0C maker row | 19446 | | 0x6D | 19333 |
| 0x0D maker pictures | 19447 | | 0x6E | 19332 |
| 0x0A car list | 19324 | | 0x6F | 19334 |
| 0x0E car name (frame = model) | 19448 | | 0x70 payment panel | 19588 |
| 0x0B colour | 19325 | | 0x71 trade panel | 19589 |
| 0x4C | 19552 | | 0x72 confirm panel | 19590 |
| 0x15 | 19615 | | 0x74 price box | 19607 |
| 6 popup | 19306 | | 7 YES/NO | 19307 |
| 0x25, 0xF1, 0xF3 STATE CAR | car_select.md §8 (19429..19434) | | | |

### 3.3 States

| st | what | help | enter (instance: seq/slot) | OK |
|---|---|---|---|---|
| 0 | maker (LEFT/RIGHT) | 0xDB0 | 6D: 0x4F/0, 0x3B3/2; 6E: 0x230/0; maker row (0x26, 0x27; 0x2A, 0x2B loop; highlight obj 0x1E, arrows obj 0x1C) | 1 (fade) |
| 1 | car (LEFT/RIGHT) | 0xD99 | car list (`FUN_0021EC50`) | 2; maker 17 → 3 |
| 2 | colour (LEFT/RIGHT, wraps) | 0xD9A | colour (`FUN_0021D9A0`) | 3 |
| 3 | CASH / TRADE / CANCEL (UP/DOWN) | 0xD9E+n | 0x70: 0x22A, 0x22B; group 0x2E | see 3.4 |
| 4 | not enough money (popup, 0xDA1) | | popup 6 | OK/CANCEL pop |
| 5 | garage full (popup, 0xDA2) | | popup 6 | OK/CANCEL pop |
| 6 | choose the car to trade (LEFT/RIGHT, wraps) | 0xDAC | car list; 0x74: 0x276/2 | 7 |
| 7 | TRADE ALL / CAR ONLY / STATE CAR | 0xDA9+n | 0x71: 0x22C, 0x22D; group 0x40 | see 3.4 |
| 8 | confirm trade (YES/NO, 0xDAE) | | 0x72: 0x22E, 0x22F; group 0x24 | see 3.4 |
| 9 | not enough after trade (0xDAF) | | popup 6 | pop |
| 0xA | change to this car? (0xDA4) | | dialog 7 (YES 0x2C7, NO 0x2C8) | 0xB |
| 0xB | enter a number plate? (0xDA5) | | dialog 7 | see 3.4 |
| 0xC..0x10 | STATE CAR: SPEC, EQUIPMENT 1..4 | | 3.6 | pop to 7 |

Menu masks: state 3 = CASH|CANCEL (5), plus TRADE (2) if a car is owned. State 7 = 7.
CANCEL: state 0 → screen 0x27; state 3 only moves the cursor to CANCEL; 8, 0xA, 0xB move the cursor
to NO; 0xC..0x10 → 7; other states pop.

Panels (FACT):
- State 3: object 0x2C = message 0xDA3 (maker, full name, short name), objects 0..2 = 0xD9B CASH,
  0xD9C TRADE, 0xD9D CANCEL, object 0x2D = mask.
- State 7: object 0 = 0xDAD, 1 = 0xDD3 PRICE, 3..5 = 0xDA6 TRADE ALL, 0xDA7 TRADE CAR ONLY, 0xDA8
  STATE CAR; numbers: 2 price, 6 value (all), 7 value (car only), 8 price minus 6, 9 price minus 7.
- State 8: message 0xDAE at object 0x21 (old car, new car), 0x22 YES, 0x23 NO.
- State 6: the price box shows the trade value of the selected car; 0x74 object 0 marks the car
  currently driven.
- All states: car name, money in the header, help bar; from state 1 the price on 0x74 object 2.

### 3.4 Flow of the payment (FACT)

- State 3, CASH: money (sys+0xD70) < price → 4; else owned == capacity (sys+0x3878, 50) → 5; else
  owned == 0 → 0xB; else 0xA. TRADE → 6. CANCEL → pop.
- State 7: values of the old car, V_all = value(old, mode 5, with parts), V_car = value(old, mode 5,
  without). D = price - V. ALL or CAR ONLY: if money - D < 0 → 9, else 8. STATE CAR → 0xC.
- State 8, YES: the price becomes D. If the traded car is the current one → 0xB, else 0xA. NO pops.
- State 0xA: YES or NO both go to 0xB (the answer only says whether the new car becomes current).
- State 0xB: YES → screen 0x15 (number plate). NO → screen 0x0C (day HOME; 0x0D is the night HOME) if a
  type-9 event is queued, else 0x27.

### 3.5 Writes (leave hook `FUN_0028B360`), in order

1. Leaving 3 toward 0xB (cash, no car owned): `addCar(rec, current = yes)`.
2. Leaving 8 toward 0xB (trading the current car): `tradeCar(rec, idx, current = yes, all)`.
3. Leaving 0xA: cash → `addCar(rec, answer == YES)`; trade → `tradeCar(rec, idx, answer == YES, all)`.
4. Leaving 0xB (either answer): money = max(0, money - price) (`FUN_0028F320`; a negative price adds,
   with no upper cap on this path). Then, if a type-9 event is queued and the target is 0x0C, the
   event is removed. With YES the plate editor removes it (below).

`addCar` = `FUN_00290170(rec, makeCurrent)`: sys+0xC1C += 1; sys+0x5680 |= 8; add the record
(`FUN_00239310`: take a free node, append at the tail of the owned list; initialise by
`FUN_0032CAC0(model)`: +8 model; +0x0A and +0x19 class from cardb+0x2C4 (0,1,2→0; 3,4→2; 5,6→1;
7→3); +0xC4 = cardb+0x2E0 (stays 3 if already 3); +0xD4 = base price; the source's +0xD4 wins if
nonzero and different); if makeCurrent, sys+0x387C = count-1. If rec+0xC4 == 2 the model bit is
cleared in both pools.

New record defaults (`FUN_0032D930`, `FUN_00186080`): stock parts of the model, +0 colour as chosen,
+0xC4 = 0, +0xC8 (mileage, float), +0xCC, +0xD0 = 0, plate type 0, six glyphs 10 (blank).

`tradeCar` = `FUN_0028FA30(rec, idx, current, all)`: if not `all`, the fitted non-stock parts of the
old car go to the part store (bits around sys+0x4650, at most 99 each, `FUN_00238EC0`; list from the
record bytes and `FUN_001860E0`; exact bit indexing OPEN, see parts_library.md). Then remove the old
car (`FUN_002390F0`: unlink, node to the free list head sys+0xE3C, count -1, if idx < current then
current -= 1; a rec+0xC4 == 2 model with its bit in sys+0x3BBC goes back to its pool). Then as addCar.

Plate editor (screen 0x15, number_plate.md): from a dealer it edits the last owned car. On OK: from
0x2D → 0x27; from 0x14 or 0x2E → 0x27 if no type-9 event, else the event is removed and → 0x0C.
CANCEL at its first screen is refused when coming from a dealer.
The first-car popup belongs to day HOME (day_night.md 4.6: index 1, 4 pages, message base 0xA05;
its condition is a GUESS).

### 3.6 STATE CAR pages and R1

- Same pages as car_select.md §8: 0xC SPEC, 0xD..0x10 EQUIPMENT 1..4. In SPEC, RIGHT → EQUIPMENT
  (last page used, first time 0xD; blocked with cue 4 and the word at alpha 0.3 if rec+0xC4 != 0).
  In EQUIPMENT, LEFT → SPEC; DOWN or R2 next page; UP or L2 previous; no wrap.
- Sequences: SPEC: 0xF1: 0xDD/0 and 0xDE/1, 0xDF/3; 0xF3: 0xE3/3, on leaving 0xEA..0xED, 0xE6;
  0x4C: 0xF8, 0xF9; badges `FUN_0035EAF0` (0xF3 object 0x12) and `FUN_0035E840` (object 0x2F):
  value 2 → frame 2, 1 → frame 3, 0 hidden. EQUIPMENT: 0xF1: 0xE0/3; 0xF3: 0xE6/3, 0xEA/1,
  0xEB..0xED/5, 0xE8..0xEA/4 by page; blink object 0xED seq 0x2B.
- R1 in state 6 → screen 0x19 (owned car list). On return the dealer is rebuilt in state 6 with the
  same maker, car and colour, stack {0,1,2,3}, and the car picked in the list.

### 3.7 3D view

`FUN_0020F230`: (1, record) sets the car; (2,2), (3,0), (4,0) set the view; (5,0) shows it once
loaded. The car appears from state 1. There are no camera keys. Numeric camera and car placement:
OPEN (needs captures, or a reading of `FUN_0020F230`'s view modes).

Out-animations (`FUN_0028D190`) replay each panel's slot 1 and hide its highlight; in-poll
`FUN_0028D6D0`. Frame-exact widget animation of maker row, car list and colour: OPEN.

## 4. USED CAR DEALER (screen 0x2E)

### 4.1 Data (FACT)

- Market at sys+0x3C28: 7 list nodes {s16 next, s16 record} (+0), free head +0x1C, list head +0x20,
  tail +0x22, count +0x24 (= sys+0x3C4C). Records at +0x28, 7 x 0xDC bytes: the 0xD8 car record, then
  u8 listing kind (0..7) and 3 more bytes. Ends at sys+0x4254 (s32 timers[7]). Shown in list order.
- Filling and timers: day_night.md 3.2 (`FUN_00237C70`): slots 0..5 draw from the pool sys+0x3BE0,
  slot 6 from sys+0x3C04.
- Price of a listing: mode 2 for kind 0,1,4,5,6,7; mode 3 for kind 2,3. Parts are added for even
  kinds only (`FUN_00309230`, `FUN_00309280`).

### 4.2 Packages (FACT)

Instances 0x4C, 0x0A, 0x0E, 0x0B, 0x70, 0x71, 0x72, 0x74 as 0x14, 0x25/0xF1/0xF3, 6, 7, plus 0x73 =
19593 (state 0x10), 0xA3 = 19373 (state 0 background), 0xA4 = 19374 (state 0 icons), 0xA5 = 19609 (state 0
title and label), 0xA6 = 19375 (behind the car), 0xA7 = 19591 (state 2), 0x10 = 19620.

### 4.2b Measured (captures of buying, selling and trading)

- A UI shape has its primitive at +0x48: 4 = triangle strip, 6 = triangle fan (19373 and 19586 use 6).
- 19607 (0x74): part 3 frame 3 is PRICE, frame 2 is PURCHASE PRICE (an owned car); group part 4 is the R1 CAR LIST
  plate (only in states 7 and 0xF, blinking with 0x276), its part 0 is PLAYER'S CAR.
- Trade panel: PRICE is in colour bank 4, the price and the differences in bank 3, the trade values in bank 0.
- Value of the fitted parts (`FUN_001860E0`): every part id counts once (equal front and rear tyres or wheels are
  one entry), and the ECU (rec+0x11) counts too. Factors: 0.7 (mode 2), 0.65 (3), 0.1 (5), 0.125 (6).
- The owned list is walked to its end when a car is added; sys+0xE42 is not a tail pointer.
- OK on a listing or a car to sell hides the row at once; the row of the cars to trade fades (0x2E). The next panel
  opens after the length of 0x2E in all three. The arrows of the first two start after the row has opened (24).
- The money in the header changes only after the screen has gone black.

### 4.3 States (FACT)

| st | what | help | sequences | OK |
|---|---|---|---|---|
| 0 | BUY CAR / SELL CAR (0xDB1, 0xDB2) | 0xDB3+n | 0x5C/0, 0x5D/2, 0x5E/0, 0x27A, 0x27B; group 7 | BUY: market empty → 1, else 3. SELL: owned == 1 → 0xD, else 0xF (mask below) |
| 1 | popup 0xDBA no used cars | | popup 6 | pop |
| 3 | listing (car list widget) | 0xD99 | car list | 2 |
| 2 | BUY / DEMONSTRATION / STATE CAR (0xDB5..7, obj 8; mask obj 0x0A) | 0xDB8+n | 0x234, 0x235, 0x27A, 0x27B, 0x5D; group 0x0B | BUY → 4; DEMO → screen 0x2A |
| 4 | CASH / TRADE / CANCEL | 0xD9E+n | 0x70: 0x22A, 0x22B; group 0x2E | cash: money < price → 5; owned == 50 → 6; owned == 0 → 0xC; else 0xB. trade → 7 |
| 5, 6, 0xA | no money / garage full / no money after trade | | popup 6 | pop |
| 7 | car to trade | 0xDAC | 0x74: 0x276/2 | 8 |
| 8 | TRADE ALL / CAR ONLY / STATE CAR | 0xDA9+n | 0x71: 0x22C, 0x22D; group 0x40 | as 0x14 state 7: → 0xA or 9; STATE CAR → 0x13 |
| 9 | confirm trade (YES/NO) | | 0x72: 0x22E, 0x22F; group 0x24 | YES: price = D; traded == current → 0xC, else 0xB |
| 0xB | change to this car? | | dialog 7 | 0xC |
| 0xC | number plate? | | dialog 7 | YES → screen 0x15; NO → 0x27, or with type 9 remove the event and → 0x0C |
| 0xD | popup 0xDC7 only one car | | popup 6 | pop |
| 0xE | popup 0xDC6 cannot sell the current car | | popup 6 | pop |
| 0xF | car to sell | 0xDC2 | 0x74: 0x276/2 | current car → 0xE, else 0x10 |
| 0x10 | SELL ALL / CAR ONLY / STATE CAR (0xDBC..E, panel 0xDC3) | 0xDBF+n | 0x232, 0x233; group 0x32 | 0x11; STATE CAR → 0x13 |
| 0x11 | confirm sale (0xDC4) | | dialog 7 | YES: price = value → 0x12; NO pop |
| 0x12 | popup 0xDC5 sold | | popup 6 | back to 0 |
| 0x13..0x17 | STATE CAR pages | | as 0x14 | back to 8 or 0x10 |

- State 0 mask: BUY CAR (1), plus SELL CAR (2) only if a car is owned (scr+0x1FC).
- State 4 mask: CASH|CANCEL (5), plus TRADE (2) if a car is owned (as 0x14).
- Back from the demonstration run (previous screen 0x2A): state 2, cursor DEMONSTRATION, stack {0,3},
  listing index from mgr+0x318.
- State 2 mask: BUY (1), plus DEMONSTRATION (2) only while no type-9 event is queued. The code never
  sets bit 4, so STATE CAR looks disabled there, and the OK handler has no branch for it (GUESS;
  check with a capture).
- CANCEL: 0 → screen 0x27; 4 moves the cursor to CANCEL; 9, 0xB, 0xC move it to NO; 0x12 → 0;
  0x13..0x17 → 0x10 (sell) or 8 (buy); others pop.
- R1 in state 7 or 0xF → screen 0x19 and back.
- Values: buy/trade and sell both use mode 6 (on entry of 7/0xF without a choice, and of 8/0x10 as
  "all" with parts and "car only" without).

### 4.4 Writes (leave hook `FUN_003056E0`)

- 4 → 0xC (cash, no car): `addCar(rec, current = no)`. sys+0x387C is 0 after NEW GAME (new_game.md), so
  the added car (index 0) is current anyway.
- 9 → 0xC: `tradeCar(rec, idx, yes, all)`.
- leaving 0xB: cash `addCar(rec, answer)`; trade `tradeCar(rec, idx, answer, all)`.
- leaving 0xC: money = max(0, money - price), where price is the screen's amount (D for a trade). The
  code first recomputes the listing value into the screen copy of the record (+0xD4) only; that does not
  change the amount paid. Then `FUN_00309180(slot)` unlinks the listing (count -1, node to the free list).
- leaving 0x12: `FUN_0028F360(idx, all)` (car only: parts go to the store; remove the car), then
  `FUN_0028F2D0(price)`: money += price, capped at 999999999.

## 5. Other items (not fully analysed)

### 5.1 TUNING CAR DEALER (screen 0x2D)

- Packages: 0x4C, 0x0A, 0x0E, 0x0B, 0x70, 0x71, 0x72, 0x74, 0x176 = 19586, 0x177 = 19585, 0x178 = 19587,
  0x179 = 19592, 0x11 = 19619 (instance ids in hex).
- Stock: 4 cars in a list of the same node form at sys+0x4270, written by `FUN_002378F0` (new game
  and day change): 4 consecutive news records (TOC 3101, start chosen from the progress bits
  sys+0x49C4), each turned into a car record by `FUN_003273F0`. Layout from 0x4270: 4 nodes {s16 next,
  s16 record} (+0..0xF), free head +0x10, list head +0x14, tail +0x16, count +0x18, records at +0x1C,
  stride 0xD8 (ends at sys+0x45EC).
- FACT: buy only, no selling. Price mode 4. Choices BUY / DEMONSTRATION (screen 0x2A) / STATE CAR,
  then CASH / TRADE / CANCEL and the trade flow of 0x2E (trade values mode 5). Writes on leave
  (`FUN_002FF270`): as 0x2E (addCar / tradeCar, money), but the stock entry is not removed.
- OK transitions (FACT): 0→1→2→3 (what states 0..2 show: OPEN). 3: BUY → 4; DEMO → screen 0x2A; STATE
  CAR → 0xD. 4: CANCEL pop; TRADE → 7; CASH: money < price → 5; owned == 50 → 6; else 0xB (no-car case:
  OPEN). 5, 6, 0xA pop. 7 → 8. 8: STATE CAR → 0xD; else money - D < 0 → 0xA, else 9. 9: YES → price = D,
  traded == current → 0xC, else 0xB. 0xB → 0xC. 0xC: plate YES → 0x15, else leave (0x27 / 0x0C).
- Back from screen 0x2A: state 3, stack {0,1,2}, car index from mgr+0x31C, colour from mgr+0x320.
- FACT (code and captures of a cash purchase):
  - State 0 = drive type menu (19585: FF, FR, MR, 4WD; labels 0xDC8..0xDCB, help 0xDCC..0xDCF; list plate
    seq 0x5C, cursor 0x5D, on OK 0x27C). The item number is the index of the stock entry (list walk from the
    head), so a type has exactly one car: "No. 1/ 1".
  - State 1 = the car (backdrop 19587), help 0xD99 as elsewhere; OK opens the colour row (state 2, help 0xD9A).
    Price = value(record, mode 4, with parts), taken when state 0 is confirmed.
  - State 3 = BUY / DEMONSTRATION / STATE CAR (19592, seq 0x27D plate, 0x27E cursor on OK; labels 0xDB5, 0xDB6,
    0xDB7; help 0xDD0, 0xDD1, 0xDD2).
  - States 4..0xC: panels as in 0x2E (0x22A/0x22B, 0x22C/0x22D, 0x22E/0x22F). CANCEL from 0: screen 0x27.
    CANCEL in 4 selects its third item, in 9 / 0xB selects NO, in 0xC selects NO.
  - Number plate question, YES: the dealer picture stays under the 40 label fade with the old amount in the
    header; on the first page of the plate editor CANCEL is greyed (part 2 of 19241, bank 2).
  - Leave: cash = addCar(record, stay = NO), trade = tradeCar(record, traded index, stay, all parts).

### 5.2 PARTS SHOP (screen 0x18)

- Packages: instances 0x75..0xA2 and 0x19..0x1C (TOC 19335..19372, 19496..19499, 19705..19708, 19716,
  19725, 19728, 19731).
- FACT: leave hook `FUN_002A9700` is the only writer seen; it pays (money = max(0, money - price),
  twice the price on one two-part path) and installs or stores parts (`FUN_002B6C10`, `FUN_002B6F60`,
  `FUN_002B7090`). Rival popup of 2.5 (event type 2 sub 2) precedes it.
- OPEN: everything else (categories, price table use, texts).

### 5.3 DRESS UP SHOP (screen 8)

- Packages: TOC 19390..19392, 19626, 19629, 19674, 19675, 19677..19688, 19703.
- Leave hook `FUN_00259560` edits the current car record through `FUN_0035CB30` / `FUN_0035CC00` /
  `FUN_0035CAE0`. OPEN: everything else. Disabled for cars with rec+0xC4 = 2 or 3.

## 6. Prices and tables read at run time

`value(rec, mode, withParts)` = `FUN_0032D090`. base = cardb(model)+0x2DC (s32, unit 1000 CP).

| mode | use | result |
|---|---|---|
| 0 | stored base price | base |
| 1 | new car shop price | base, discounted by day: d = (min(sys+0xD10, 999) - 1) % 28; d = 20, 21, 22 → 3%, 4%, 4%; d = 23 → 5%; d = 24 → 8%; int(base*(1-r)) |
| 2 | used listing | v = base; if mileage > 0: v = int(base - base*T[int(min(mileage,100))/5]), T = 21 floats at 0x3C74E0; withParts adds int(0.7*price) per installed part |
| 3 | used listing, kind 2,3 | as 2 with the table at 0x3C7540 and factor 0.65 |
| 4 | tuning car | int((base + parts) * 1.25), parts = plain sum of the installed part prices (checked: two cars) |
| 5 | trade-in at 0x14 / 0x2D | v = base/2 - rec+0xD0 (days); if mileage > 0: v = int(v - v*F[int(min(mileage,100))/5]), F = 21 floats at 0x3C75A0; min 1; withParts adds int(0.1*price) per installed part |
| 6 | trade-in and sale at 0x2E | as 5 with table 0x3C7600 and factor 0.125 |
| 7 | stored | rec+0xD4 |

- mileage = float rec+0xC8. Installed parts = `FUN_001860E0(rec+10, out, all ids < 0x30E)`.
- Part price = u32 of BUILD.TOC 3134 at 4*id (`FUN_0031F6D0`; entry 3128 bytes = 782 ids). FACT for
  the TOC, from the load order in `FUN_00320170`, which packs TOC 3101..3139 into one block at
  `*0x500440` (+0x0C = 3101, +0x90 = 3135, +0x98 = 3134).
- Executable tables: 0x3C74E0, 0x3C7540, 0x3C75A0, 0x3C7600 (floats), 0x3C3BE0 (instances),
  0x3C5EA0 (screen lists). Disc: TOC 2870 (cars: +0x2C4 type, +0x2DC price, +0x2E0 special class,
  +0x2E4 used-only, +0x2F5 maker, +0x1BC4 colour count), 3134 (part prices), 3135 (rules), 3101 (news).
  Messages by id from the message packages. The maker logo order is code (3.1).

## 7. Captures that would settle the open points

Start: first-day HOME (day, screen 0x0C): move to SHOP, OK.
1. SHOP menu: entry animation, then RIGHT (greyed icons).
2. OK on NEW CAR DEALER: maker row (which maker is selected first); RIGHT; OK (car list, camera); OK
   (colour); OK (payment panel).
3. CASH: with no car owned this goes straight to the one dialog, the number-plate question. NO pays and
   returns to the day HOME. Changes memory only.
4. Then (after that first purchase) SHOP → RIGHT → OK: USED CAR DEALER. BUY CAR → a listing → the
   BUY / DEMONSTRATION / STATE CAR menu (is STATE CAR greyed?). SELL CAR → the one-car popup 0xDC7
   (SELL CAR is greyed before the first purchase). Which items the SHOP menu enables then: all five
   once the type-9 event is gone (by the mask rule of 2.2).
Trade, garage full, TUNING CAR DEALER and the rival popup need a later save.
