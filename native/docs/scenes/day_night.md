# GO DAY TIME / GO NIGHT TIME and the day HOME (screen 0x0C)

Static analysis (no emulator run). FACT = read in the decompiled code or the ELF/disc data; GUESS = inferred meaning; OPEN = not followed.
`sys` = payload of `BISLPM-66022-SYS.00` (FORMATS.md 8b). Night HOME = screen 0x0D (home.md, ported); day HOME = screen 0x0C (not ported).

## 1. The two directions (FACT)

| | night -> day ("GO DAY TIME", night HOME) | day -> night ("GO NIGHT TIME" 0x3D2, day HOME) |
|---|---|---|
| Keys | icon 4, OK -> state 1 TODAY'S RESULT (packages 0x55/0x56) -> OK. CANCEL does nothing in state 1 | icon 4, OK. No question, no result screen |
| Help line | 0x9F6 時間を昼に進めます。 (label 979) | 0x9F2 時間を夜に進めます。 |
| Target | 0x0C | 0x0D |
| Transition | 40-frame fade-out (FUN_0020B7D0 a2=1), generic fade-in; no film | the same |
| Where the RAM advances | leave hook of the night HOME (FUN_002452F0, leaving state 1 to 0x0C) | leave hook of the day HOME (FUN_0023FC10, state 0, target 0x0D) |
| Function | FUN_00239940(sys): full update (section 3.2) | FUN_00239940(sys): short (section 3.1) |

FUN_00239940 has a third caller: 0x210BB0 (call at 0x211164, after a race). OPEN: which races advance the clock.

## 2. FUN_00239940 head (FACT)

1. If `sys+0xD14 == 0`: D14 = 1. Else D14 = 0 and day `sys+0xD10` += 1.
2. Weather `sys+0xCD8`: doll `sys+0xCE0` 0..3 -> that value; 4 -> FUN_00328010(day) with the new day; other values leave it.
   FUN_00328010: month = ((day-1)/28)%12; DAT_003DDB90 has 3 bytes per month (m0,m1,m2); `rand%m0==0` -> 3; else `rand%m1==0` -> 2; else `rand%m2!=0` -> 0, else 1. RNG = FUN_00141480.
3. New D14 == 1: only 3.1. Else 3.2.

## 3. RAM writes

### 3.1 Day -> night: FUN_0022E9C0 (FACT writes, GUESS meaning)

| Step | Detail |
|---|---|
| Clear | 11 words `sys+0xCE4..0xD0F` |
| Courses | mask = `sys+0x49C4` & FUN_00327240 mask; weather 2/3 removes bits 8,9,10 |
| Count n | level = FUN_00327FB0(highest course): 5: rand%6+6; 4: (rand&3)+5; 3: rand%6+3; 2: rand%6; 1: rand%3 |
| Per course | random course (rand%count) from the mask, removed from it. k: level 5/4: 2; 3: (rand&1)+1; 2: rand%3; 1: rand&1. Candidates 7 bits (course 8 excludes bit 6); k times pick a random bit i, set bit i+1 of the word `sys+0xCE4+4*course`, remove i |

GUESS: where the wandering rivals are on each course that night.

### 3.2 Night -> day, in execution order (FACT unless noted)

| # | Function | Writes | RNG |
|---|---|---|---|
| a | inline | for each bit i<0x15 of `+0x49C4`: s32 `+0xD18+4i` += 1 | no |
| b | inline | each owned car (count s16 `+0xE44`, head s16 `+0xE40`, next `+0xD74+4n`, record index `+0xD76+4n`): s32 `+0xF18+0xD8*r` (record+0xD0) += 1; if s32 `+0x387C` == -1: `+0x3950` += 1 | no |
| c | inline | `+0x5254` = 0 (today's list count) | no |
| d | inline | event queue `+0xD0B8` emptied (32 nodes of 0x1C from +0x8C; links from +2; `+0xD134/0xD13A/0xD13C/0xD13E` = -1, `+0xD138/0xD140` = 0) | no |
| e | FUN_002374D0(sys, 0x50-bit mask, 0x1E-bit mask) | unlock/flag rules (0x3BA rules, FUN_0031F760; conditions PTR_003C67D0; set by FUN_00235AC0), repeated until nothing new. OPEN: the rules are not listed | OPEN |
| f | FUN_0022D7C0 | story rival `+0x566C..` (grade byte +0, state +1 = 0..8, flags +0x14 = `+0x5680`, `+0x5670/72/73`); starts when course level >= 2, grade from the win ratio of +0x24/+0x26 (>=1: 0, >=0.8: 1, else 2); state 1->2 when s16 `+0x60` > 0 or FUN_00352F70(sys+0xB90,0) > 0; sends mail (FUN_0033F910 into `+0x8EA8` or `+0xAE74`, date = day, bit grade+0x73/0x76/0x79 of bitset `+0x8E98`; FUN_0022E4B0 for 1->2); clears bit 3 of byte+2 of older mail. FUN_00231D50 may be called (empty) | yes |
| g | FUN_00237C70 | used-car market: 7 slots, timers s32 `+0x4254+4i` -1; a due slot gets timer (rand&3)+3 (slot 6: 2) and a new listing at `+0x3C28` (stride 0xDC), car pool `+0x3BE0` (slot 6 `+0x3C04`), owned-parts mask `+0x45EC`, random mileage/parts (1/300 rare); queues a type-6 event for special kinds | yes |
| h | FUN_002378F0 | `+0x4270..0x4289`: 4 entries refilled from the table of FUN_0031F930((level-1)*4+0x1FB+i) | no |
| i | FUN_0022E6B0(sys, `+0x52D0+course*0x54+slot*0x1C`, course, slot), 11 x 3 | lineup of up to 5 rivals per course and slot; story rival forced in when course == `+0x566F` and state != 8 (record+0x18 = s16 `+0x567A`) | yes |
| j | FUN_0022CF70(sys, 0x1F) | bit0: story-rival event type 3/2; bit1: type-2 events from course records `+0x49CC` (0x165 x 6 bytes; table DAT_003D7E80, 3 entries); bit3: type-7 dealer news (FUN_00230600); **if min(day,999)%15 == 0**: income = sum of FUN_0031F910(i)+4 over bits i<0x28 of `+0xCE54` (sponsors under contract), `+0xD70` += income (cap 999999999; unit 1,000 CP), type-10 event msg index 0xB, value = income | OPEN |
| k | FUN_0032B550(sys+0x575C) | s32 `+0x5840` = 0 | no |
| l | if (day-1)%7 == 0: FUN_0023A9B0, then FUN_00352E60(sys+0xBC0) | `+0x19/+0x1A` = old `+0x17/+0x18`; new nickname words `+0x17/+0x18` from the weekly stats (`+0xBC8..0xC80`, course records), random inside groups; then `+0xBC0..0xC47` cleared | yes |
| m | FUN_00352EF0(sys+0x58) (always) | today's stats `+0x58..0xBBF` cleared | no |

The order of the RNG calls is the order of the rows (weather first), so the port needs all of them to reproduce a day.

## 4. Day HOME (screen 0x0C)

### 4.1 Code (FACT)

Ctor FUN_00243BB0, vtable 0x3E1F90: build 243A40, state enter 243370, update 23FE80, redraw 243990 (table 0x3D86F0: states 0,1,2,5,6 -> FUN_00241DB0; 3,4 -> FUN_00240500), input poll 242F30, draw 242AE0, leave 23FC10. OK = FUN_0023F460, CANCEL = FUN_0023F340.

States: 0 menu; 1,2 event popup (two instances, for the page change); 3,4 news; 5,6 END GAME questions (end_game.md).

### 4.2 Packages, sequences, BGM

| Item | Day | Night |
|---|---|---|
| Packages (TOC) | 0x52 19329 backdrop, 0x53 19328, 0x54 19673, 0x57 19633, 0x58..0x68 19634..19650, 0x69 19729, 0x22..0x24 19736..19738 | same, plus 0x55 19578, 0x56 19579 (TODAY'S RESULT) |
| Open | state 0: seq 0x37 (slot 0), 0x38 (slot 1, loop) on 0x52; icon row seq 0x305 (8 icons) or 0x39 (7). Not replayed when coming from state 5/1/2 | night HOME equivalent is home.md |
| Highlight group | 0x1E (8 icons) / 0x1B (7) | |
| Popup | package 0x57, seq 0x2C2 / 0x2C3 | |
| END GAME dialog | FUN_0021D2C0(dialog 7,...) | |
| BGM (FUN_0020CBD0) | 1 (night 2); 3 if a course record of type 9/10/11 is pending at a level <= the course level (`+0x49D0+6i` != 0 and s16 `+0x49CE+6i` == 0) | |

First visit: same stinger as the night (FUN_00229A70 -> cue 5, `sys+8` = 1).

### 4.3 Icons (FACT)

Eight icons if (`sys+0xCD4` & 4) or `sys+4` != 0, else seven (no KAIDO THEATER).

| Index (8 / 7) | Label msg | Help msg | Target | Art frame (cmd 48/49) 8 / 7 |
|---|---|---|---|---|
| 0 GARAGE | 0x3CE | 0x9EE | 0x0A | 2 / 2 |
| 1 SHOP | 0x3CF | 0x9EF 車やパーツの売買を行います。 | 0x27 | 3 / 3 |
| 2 GO PASS | 0x3D0 | 0x9F0 | 0x0B | 4 / 4 |
| 3 TIE-UP SPONSOR | 0x3D1 | 0x9F1 スポンサー契約のため、スポンサーテストを受けます。 | 0x2B | 5 / 5 |
| 4 GO NIGHT TIME | 0x3D2 | 0x9F2 | 0x0D | 6 / 6 |
| 5 OPTION | 0x3E5 | 0x9F3 | 0x16 | 7 / 7 |
| 6 KAIDO THEATER (8 only) | 0x3D5 | 0x9F4 | 0x0E | 9 / - |
| 7 / 6 END GAME | 0x3D6 | 0x9F8 | state 5 | 8 / 8 |

Tables: labels 0x3D8580 (7) / 0x3D85A0 (8); help 0x3D85C0 / 0x3D85E0; frames FUN_00240320 / FUN_002403A0. Night uses frame 10 for SHOP's place, day 3.

Enable mask: all (0x7F / 0xFF); while a type-9 event is queued (no car yet, new_game.md) only SHOP, OPTION, END GAME (0x62 / 0xA2).

### 4.4 Cursor and keys

| Previous screen (mgr+0x20) | Cursor (7-icon, 8-icon) |
|---|---|
| 0x0D or -1 | 0, 0, and news scan |
| 1 | 6, 7 |
| 0x0E | 0, 6 |
| 0x16 | 5, 5 |
| 0x2B | 3, 3 |
| 0x0B | 2, 2 |
| 0x27 | 1, 1 |
| 0x0A, others | 0, 0 |

The constructor has no override for the type-9 mask, although GARAGE (index 0) is then disabled (FACT: cursor code). OPEN: what is highlighted on the first day; capture it.

| Key | Effect |
|---|---|
| LEFT/RIGHT | cue 3 (blocked: 4) |
| OK | cue 0 |
| CANCEL, state 0 | cursor to END GAME, cue 2 (4 if the mask lacks the icon) |
| CANCEL, states 1-4 | nothing |
| CANCEL, states 5/6 | back (end_game.md) |

mgr+0x7C (button help set): 7 in state 0 without type 9, 2 in states 1-4, else 6.

### 4.5 State 0 drawing (FUN_00241DB0; differences from night FACT, not checked on a picture)

| Element | Day |
|---|---|
| Icon package cmd 6 | frame 5 (night 9) |
| Cmds 0x2B/0x2C | CLUT bank 0 (night 1) |
| Object 0x10 | bank 0x17 (FUN_002025B0). GUESS: tint |
| Text 0x1D | msg 0x330 (nickname words) |
| Text 0x1E | msg 0x326 fans `sys+0xD6C` (not while type 9) |
| Texts 0x1F/0x20/0x21 | 0x9FD / 0x9FE / 0x9FF, only if the news flags `scr+0xDC/0xE4/0xE0` are nonzero (getters FUN_00318730/318450/318280): new information / new mail / new BBS posts |
| Car panel | FUN_00222AF0(record,1,0x30E) (not while type 9) |
| Marker object 0x1C | shown if word `sys+0xC88+4*level` has bit 0 or 1 |
| Header, help bar | FUN_00227C50, FUN_00227760 |

Ticker, rest of layout: as night HOME (home.md). OPEN: confirm by capture.
The ctor also calls FUN_002370C0(sys) (eligibility evaluator: it sets bits in `sys+0xCE40` and queues type-10 events, section 4.6) and FUN_00229A60.

### 4.6 Event popup (states 1/2)

Entered from state 0 when a type-10 event is queued and no transition runs: `scr+0x53C` = message index (event+8), `scr+0x540` = parameter, page `scr+0x544` = 0.
Text object 0x12 of package 0x57, msg = page + base of table 0x3D8600.

| Index | Base msg | Pages (0x3D8710) | Content (GUESS from text) | Argument |
|---|---|---|---|---|
| 0 | 0xA02 | 3 | welcome, buy a first car | |
| 1 | 0xA05 | 4 | first car bought | |
| 2 | 0xA09 | 3 | first night, PA rivals | |
| 3 | 0xA0C | 2 | night ends = 1 day, BBS/MAIL | |
| 4 | 0xA0E | 3 | | page 1: course name FUN_00319F50(param) |
| 5 | 0xA11 | 1 | SLASHER challenge on the BBS | param 8/9/10 -> 0xA1A/0xA1B/0xA1C instead; else course name |
| 6 | 0xA12 | 3 | SLASHER beaten, next licence | |
| 7 | 0xA15 | 1 | stage clear bonus | FUN_00239890(sys, param+1) CP |
| 8 | 0xA16 | 1 | licence issued | course name (param+0xB) |
| 9 | 0xA17 | 1 | mysterious rival mail | |
| 10 | 0xA18 | 1 | battle mail | rival name FUN_00319FC0(s16 `sys+0x567A`) |
| 11 | 0xA19 | 1 | sponsor money received | param = income |

OK (cue 0): next page (state toggles 1<->2). On the last page the type-10 event is removed (FUN_002338F0 / 233860); if another type-10 remains it is loaded (state toggles), else state 0. The page/event bookkeeping is in the leave hook 23FC10.

Who queues them (FACT, FUN_002370C0): each newly met condition id sets bit id of `sys+0xCE40` (shown once) and queues (index, param): ids 0..3 -> (0..3, 0); 4, 5 -> (4, 0/1); 6..16 -> (5, 0..10); 17 -> (6, 0); 18..20 -> (7, 0..2); 21..28 -> (8, 0..7); 29 -> (9, 0); 30 -> (10, 0). Index 11 comes from the advance (3.2 j). OPEN: the conditions (FUN_00236DB0).

### 4.7 News (states 3/4, FUN_00240500)

Opened on arrival from 0x0D/-1 if a type-6 event (sub 0..7: used-car listing) or else type-7 (sub 0..2: dealer car) is in the copy of the queue; random background variants `scr+0x530/0x534` = rand%5 each. Packages 0x58..0x69, cue FUN_0020CFD0(7) on first draw, 3D car layer (FUN_0020F230 / 20F0E0), no help bar.

| Type | Data | Texts |
|---|---|---|
| 6 | listing `sys+0x3C28` slot `scr+0x52C`; layout by sub kind (cases 1/3/5, 2, 4, 7), price digits, car name | OPEN: message ids not listed |
| 7 | car record FUN_0031F8C0, price at +0x38 | 0x27C/0x286 + n, 0xF0D/0xEEF + n |

OK: remove the shown event, next type 6 then type 7 (state toggles 3<->4), else state 0.

## 5. What the port lacks

- Screen 0x0C as a whole (8/7 icons, mask, cursor memory, texts 0x1D..0x21, popup, news, BGM 1/3, END GAME states).
- Both advances: FUN_00239940 with 3.1 and 3.2 (e..m), and the weather/RNG.
- Event queue `+0xD0B8` (types 2, 3, 6, 7, 9, 10) with its producers and consumers.
- Night HOME (ported) acts on OK only for GARAGE, OPTION, KAIDO THEATER (home_state.cpp): GO DAY TIME, TODAY'S RESULT and the advance are missing.

## 6. Captures needed (PCSX2_ref only)

Both directions change the clock in RAM only (no card write); the user allowed GO DAY TIME on PCSX2_ref with SAVE_OK before and after. From the night HOME (after GARAGE: back to HOME with TRIANGLE/CANCEL):

| Shot | Path | Note |
|---|---|---|
| TODAY'S RESULT | RIGHT x3 (GARAGE, SHOP, GO PASS, GO DAY TIME; verify the order on screen), OK | no advance yet |
| Day HOME | then OK | popups/news may appear first and depend on RNG |
| Day HOME cursor states | RIGHT through the icons | help lines, mask |
| Day -> night | cursor on GO NIGHT TIME, OK | |

OPEN: rules of FUN_002374D0 and FUN_002370C0; news message ids; FUN_00243A40 layout details; the post-race caller 0x210BB0.
