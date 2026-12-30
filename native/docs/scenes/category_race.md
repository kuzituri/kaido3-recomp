# CATEGORY RACE (GO PASS, day): type list, event page (screen 2), race, award

**FACT** = read in the code (Ghidra, RAM addresses) or data. **SEEN** = PCSX2_ref capture. **GUESS** = inferred. **OPEN** = not determined.
`sys` = save payload. Shared: go_pass.md (GO PASS, race HUD, result page), practice.md (race request, CA points). Decompiles: `build/native_ref/re/ca/cr_*.c`, `cs2.c`, `cat*.c`. CP values in the data and in `sys+0xD70` are **units of 1,000 CP**.

## 1. Type list (GO PASS 0x0B, state 2)
| Item | Fact |
|---|---|
| Entry | GO PASS menu item 0 (day, course < 11). A queued type-2 event goes to state 4 (event popups) first (FACT) |
| Types (cursor `scr+0x1F2`) | 0 NORMAL, 1 GYMKHANA, 2 ADVANCE, 3 MASTER, 4 PADDOCK. Titles msg 0xED2+i, help 0xED7+i |
| Enabled mask `scr+0x1FC` | starts at 2 (GYMKHANA always); +1 if table 0 has an open event on the course, +4 table 1, +8 table 2. Bit 4 is never set |
| Shown | 4 icons, MASTER dim on the test save (SEEN) |
| Widget | the common list widget (FUN_0023f240), sequences 0x103 / 0x104 (package ac). Wrap and skipping of dim items: **OPEN** |
| OK | remember course, → screen 2 (FACT), fade to black (SEEN). Screen 2 reads course `+0x1F0` and type `+0x1F2` of GO PASS; no event is handed over |
| CANCEL | back to the GO PASS menu (history pop) |

## 2. Event table (TOC 3102, 73 records of 0x58, no header)

`FUN_0031F8C0(table, i)`: table 0 NORMAL = records 0..32, table 1 ADVANCE = 33..62, table 2 MASTER = 63..72. Screen type → table: 0→0, 2→1, 3→2.

| Off | Field (FACT unless marked) |
|---|---|
| +0x00 u32 | 1 = ignore the calendar |
| +0x04 u32 | calendar mask: bits 0..6 weekday `(day-1)%7`, 7..10 week `(day-1)/7 & 3`, 11..22 month `(day-1)/28 % 12`, 23..26 weather `sys+0xCD8` |
| +0x08 u32 | required C-Lv |
| +0x0C u32 | 1 = both entry conditions (AND), 0 = either (OR) |
| +0x10..0x13 | condition 1 {type, value}, condition 2 {type, value} (section 4) |
| +0x14 u8 | course 0..10 |
| +0x18 / +0x1A u16 | START / GOAL point 0..9 (as PRACTICE; direction = START <= GOAL) |
| +0x1C u16 | MASTER FL / LF: rival id - 0x1B5; else 0xFFFF |
| +0x1E u16 | race kind: 1 CA, 2 TA, 3 FL, 4 LF, 5 TAC (time attack with car damage) |
| +0x20 u32 | CA time limit, frames at 60 Hz (5400 = 1'30) |
| +0x24..+0x34 | five targets 1ST..5TH: CA points; TA / TAC times in frames |
| +0x38..+0x48 | five CP prizes (units of 1,000); FL / LF use only the first |
| +0x4C | C-EXP (class points) |
| +0x50 s16 / +0x52 s16 | item id / item type: 0 none, 1 PRIZE (trophy), 2 PARTS, 3 car |
| +0x54 u8 | table number 0..2 |

Open today (FUN_002318D0): table 0 always. Tables 1, 2: bit i of `sys+0xD044` / `+0xD048`, and (record +0 = 1 or all four calendar tests).
List of a course: FUN_00230830(sys, list, course, table) = open records with that course, in table order.
Event name = msg NORMAL 0x2A4+i, ADVANCE 0x286+i, MASTER 0x27C+i (i = index in the table). Description msg: NORMAL 0xEEC CA / 0xEED TA / 0xEEE TAC,
ADVANCE 0xEEF+i, MASTER 0xF0D+i.

NORMAL by course (C-Lv; CP 1ST..5TH x1000; C-EXP): 0..1: 1; 50,30,20,15,10; 1. 2..4: 2; 100,70,50,30,20; 2. 5..7: 4; 250,150,100,75,50; 4.
8..9: 7; 350,200,150,100,75; 10. 10: 13; 500,300,200,150,100; 30.
NORMAL has three events per course: CA, TA, TAC (index `course*3 + 0/1/2`). HAKONE CA CUP: START 4, GOAL 1, 5400, targets 4500,3500,2400,1800,1000.
ADVANCE: 2..4 per course, C-Lv 2..20, item type 1. MASTER: one each on courses 1..10, kinds 3 / 4 only (table index 0..9 = rival 0x1B5+i),
items: parts (courses 1..4) or cars (5..10).

## 3. Screen 2 (vtable 0x3E2130)

Ctor 253D20, build 251DB0, leave 24C430, update 24C130, redraw 251740, state enter 24FF00, in-poll 24F870, out-poll 24F390,
OK 24B9A0, CANCEL 24B8D0, R1 24B210 (pad 0x1000).

Packages (list 0x3C50C0), besides the common ones: f8..fc 19437..19441, fd 19613, fe..100 19442..19444, `101+c` 19462+c, `10c+c` 19473+c (c = course),
ac 19436, e 19448, ad 19445, ae..b0 19502..19504, 16 19652, 1e 19710.

### 3.1 Cursor on entry (FACT)

From GO PASS: state 0, first event (GYMKHANA: state 3). From screen 4 (course data): restored, state 1, icon 2. From the race: type from `desc+0xF81`,
cursor = `desc+0xF78` - first table index of the course, any queued award page on top (7.4).

### 3.2 States
| State | Page | OK | Sequences on entry |
|---|---|---|---|
| 0 | event choice, help "choose the race" (SEEN) | checks below → 1 | 0x105, 0x106, 0x107, 0x112, 0x10A (or 0x10C), 0x10B, 0x12E |
| 1 | three icons, cursor `+0x2D0` | 0 → 6; 1 → 10; 2 → screen 4 | 0x123, 0x124 |
| 2 | CATEGORY HELP (R1 from state 0; R1 or OK returns) | back | 0x125..0x128 |
| 3, 4, 5 | GYMKHANA level and TA/CA, icons, help | gymkhana.md | 0x11B..0x122, 0x285, 0x286 |
| 6 | shift assist YES / NO, msg 0x343 | request, → screen 0x34 | popup 0x2C7 / 0x2C8 |
| 7, 8, 9 | refusal popup | back to 0 | popup |
| 10, 11 | PADDOCK: today's rivals of this course and type (`sys+0x52D0 + course*0x54 + table*0x1C`, 7 ids), then one profile | 10 → 11 | — |
| 12..16 | award pages (section 7) | | |

CANCEL: from 0 (and 3) → GO PASS (opens on the type list); other states → previous state. Cues: OK 0, CANCEL 2, move 3, refused 4 (by the widgets).
Icons: label msg 0xEDD+i = ENTRY, PADDOCK, COURSE DATA; help 0xEE2+i. SEEN: ENTRY, a TV-like picture, a course sheet.
Shift assist opens on YES when `sys+0x21D40` != 0, else NO. Event change: left / right over the course's list (horizontal widget FUN_00213fc0). An arrow is shown only when there is a further event that way, so
it clamps (GUESS from the arrow code). SEEN arrows left and right.

### 3.3 OK checks in state 0, in this order (FACT)
| Test | State | Message |
|---|---|---|
| entry condition false (FUN_00231810) | 7 | 0xEE6 if the current car is a rival's car (record +0xC4 = 3); else 0xEE5 if maker 0x11; else 0xEE9 |
| item type 3 and garage full (`sys+0x3878` == s16 `sys+0xE44`) | 8 | 0xEEB |
| C-Lv < record +8 | 9 | 0xEEA with the level |

### 3.4 What is drawn (state 0: state enter 24FF00, draw 24EB30, common box 24C7B0, rows 24CB10; help 24D7C0)
| What | Content |
|---|---|
| Event logo | TOC 19462+c (8 pictures 160x96), parts 0, 1 (old / new): frame ADVANCE = index - first of the course, MASTER 4, NORMAL 5 + position |
| Event photo | TOC 19473+c (8 pictures 352x176), set with the value index - first (frame order GUESS) |
| Name, help | msg of section 2; help msg 0xEDC |
| 1ST..5TH rows | CP prize and target (CA points, TA / TAC time). **1ST CP is "------"** (0x371) for an ADVANCE event not yet cleared. FL / LF: one prize row, "------" until cleared |
| CLEAR mark | part 0x2B, shown when the event is cleared (SEEN) |
| Box | C-EXP = +0x4C; C-Lv (0xF1A), points / next threshold (at level 20: 0x370, 0x397) |
| PRIZE / PARTS | item name for type 1 / 2; "------" for other types and once cleared; a car is named in the PARTS row |
| Car box | top right (FUN_00222AF0, 0x30E) |
| CATEGORY HELP | level, name, description msg, CA time limit, C-EXP, item, 4 rows of the player's cars that pass the entry condition (scrolls) |

## 4. Entry conditions (FUN_002311F0(sys, car, type, value); `card` = car DB record)

A rival's car (record +0xC4 = 3) passes only types 0 and 7; a car of maker 0x11 (special) passes only types 0 and 4.

| Type | Passes when (value: event names of the data) |
|---|---|
| 0 | always |
| 1 | turbo (card+0x2C5 != 0 or car +0x11 = 1) equals value: 0 NA, 1 turbo |
| 2 | card+0x2F6: 0 FF, 1 FR, 4 4WD |
| 3 | card+0x2C4: value 0 straight (< 3), 1 V (5, 6), 2 boxer (3, 4), 3 rotary (7) |
| 4 | maker card+0x2F5 = value |
| 5 | weight (FUN_0031C800): 0 < 1000 kg; 1 1000..1499; 2 >= 1500 |
| 6 | car id: 0 {142,147..150,152,154}; 1 {141,143..146,151,153}; 2 82..93; 3 96..100 |
| 7 | rival's car (RIVAL CAR MATCH, SEEN) |
| 8 | card+0x288 cc: 0 < 1000, not rotary; 1 1000..2999 or rotary; 2 >= 3000, not rotary |
| 9 / 10 | power >= 350 (0) / 500 (1); torque >= 45 (0) / 50 (1) |
| 11 | maker 9..16 (European) |

NORMAL records are {0,1 ; 0,1}: open to every car.

## 5. Race request (253410; GYMKHANA 2526B0)

`DAT_003B1E94 = 1` (career race, same as a rival battle). Head as practice.md section 3: course, direction = START <= GOAL, weather FUN_0022A200,
`+7 = sys+0xD14` (0 = day), `+8 / +0xA` START / GOAL, `+0xC` = night ? `sys+0xCE4+4*course` : 0; player car with the weather compound for +0xC4 = 2 / 3.
No lap or CA count: the race is one section.

| desc | Value (FACT) | PRACTICE |
|---|---|---|
| +0xED0 | kind = record +0x1E | 1 / 2 |
| +0xEE4 | **1** | 4 |
| +0xED4 | CA: +0x20 time limit; TA / TAC: 1ST time | — |
| +0xED8 | CA: 1ST target points (HUD CLEAR POINT; SEEN 4500) | — |
| +0xF44.. | event block: +0x00 five targets, +0x18 five CP prizes, +0x30 sponsor bonus, +0x34 index, +0x38 C-EXP, +0x3C course, +0x3D table, +0x3E kind, +0x40 clear time | — |
| +0xF44+0x18 | 1ST CP prize set to 0 when the event has an item and is not cleared | — |
| shift assist | the answer (1 = YES) | same |

- Sponsor bonus (FUN_0032C910): sum over the car's 16 sticker slots of the sponsor's value for the slot class (table FUN_0031F910, 40 entries);
  x2 ADVANCE, x3 MASTER.
- Kinds 3 / 4 (MASTER): second car = rival 0x1B5+i (record `sys+0x49CC`, car from +0x4C, AI value +0x10 dry / +0x14 wet, id / mark as go_pass.md 3).
  All other kinds: the player alone, no ghost (FACT: one car is added).

## 6. During the race (rules FUN_001B3E40, per frame 001B1900; type 1)
| Kind | Rules | Ends; win |
|---|---|---|
| 1 CA | goal, CA points (practice.md 8), time limit | time over the limit → lost (clock clamped); goal inside the limit → won, whatever the points |
| 2 TA | goal | goal; no time limit |
| 5 TAC | goal, SP 12000 with wall damage x1.5 (go_pass.md 5) | SP 0 → lost; goal → won |
| 3 / 4 FL / LF | goal, gap rule, panel 19197 (go_pass.md 4, 5.3) | as the FL / LF battles |

- Points and time do not end the race; they are ranked at the goal (result screen 1DFFD0) and the award (22C2F0). Cap count = caps inside the section (practice.md 8).
- SEEN HAKONE CA CUP: 1.14 km, REST THE CAP 05, CLEAR TIME 1'30"000, CLEAR POINT 4500; at 1'30 the race ended by itself → OUT OF RANK.
- HUD: words CATEGORY / RACE (SEEN). Packages GUESS from the rival battles: CA TOTAL POINT, CLEAR POINT, REST THE CAP, CLEAR TIME, PLAYER'S TIME (19195, go_pass.md 5.4);
  TA CLEAR TIME, PLAYER'S TIME (19199). Frames of the two words in 19191 and the TAC top panel: **OPEN**. RETIRE = `desc+0xEC8` = 3.

## 7. Result and award

### 7.1 Rank (FUN_0022C2F0; 0 = 1ST .. 4 = 5TH, 5 = OUT OF RANK, 6 = RETIRE)
| Case | Rank |
|---|---|
| retired | 6 |
| win flag `desc+0xEC9` != 1 (CA time over, TAC broken) | 5, even with points |
| CA (FUN_001B0F00) | time over limit → 5; else first i with points `desc+0xDCC` >= target i; none → 5 |
| TA / TAC (FUN_001B0E10) | first i with time `desc+0xD90` <= target i; none → 5 |
| FL / LF won | 0 |

### 7.2 Award (FUN_00230940(sys, block, rank))
| What | Rule (FACT) |
|---|---|
| Statistics | counter at `sys+0x1C + table*0xC + {1ST:0, 2ND..5TH:4, out:8}` (+0xC, +0xBB0, +0xB74); none for retire |
| C-EXP | **only for 1ST**, every time: `sys+0xD0B4` += record C-EXP, cap 9999 |
| Fans | 1ST: +1 / +5 / +10 (NORMAL / ADVANCE / MASTER), or +1 if a level-failed bit of `sys+0xC88+4*level` is set; also `+0xC30`. Any other rank: -1 / -5 / -10, floor 0 |
| CP prize | rank 0..4: the record's prize; **rank 5: 1 (= 1,000 CP)**; retire: 0 |
| SPONSOR BONUS | only for 1ST (FUN_001B0DC0), else 0 |
| Not first win (already cleared) or rank > 0 | CP = prize + bonus. No item |
| First 1ST of an event | set cleared bit (`sys+0xD04C` / `D054` / `D058` for tables 0 / 1 / 2). Type 0: CP = prize 0 + bonus. Types 1..3: bonus only, plus the item |
| Item 1 PRIZE | `sys+0xC3C`++, FUN_003531E0(`sys+0xCE5C`, id) |
| Item 2 PARTS | `sys+0xC38`++, part bit (FUN_0035C4F0 / C520 at `sys+0x4650`) |
| Item 3 car | added (FUN_00239310) |
| CP written to | `sys+0xD70` (cap 999999999), `+0xC24`, `+0xC28`, `+0xC78` (added twice in the code) |
| Level up | if C-Lv rose: queue event type 1 |

C-Lv = number of thresholds (table 0x3D7DF4) <= `sys+0xD0B4`, max 20:
0, 4, 15, 40, 70, 100, 150, 210, 290, 390, 510, 640, 790, 970, 1170, 1390, 1640, 1930, 2280, 2680.

### 7.3 Result page, popup, next screen

- Page code 1E3E60: bar msg 0x35F = (0x391 NORMAL / 0x362 ADVANCE / 0x38E MASTER) + 0x398 RACE, event name (`desc+0xF78`), PRIZE (0x396) = prize of the rank,
  SPONSOR BONUS (0x3A0, 0x367), TOTAL PRIZE (0x3A6), C-EXP (0x368, format 0x3BA) = `desc+0xF7C` for 1ST else 0.
- SEEN (CA, timed out): course; NORMAL RACE (orange bar); event name; CA ATTACK; DOWNHILL / FINE / DAYTIME; "OUT OF RANK..." (banner frame 1 of 19225,
  go_pass.md 6.4); PRIZE 1,000CP; SPONSOR BONUS 0CP; TOTAL PRIZE 1,000CP; C-EXP 0pts.
- Popup: CONTINUE and replay only, no RETRY and no REPLAY SAVE (SEEN; row 0 of the item table 0x3D5BC0 = items 0 and 2, a battle has row 2 = 0, 2, 3). Part numbers and sequences of the page: **OPEN** (package object 8 of the race screen).
- After CONTINUE (FUN_00210BB0 case 1): FUN_0022C2F0, then screen 2 on the same event, state 0 (SEEN; CP +1,000).
- **The day is not used up**: nothing in the award writes `sys+0xD10` / `+0xD14`; the time goes on (FUN_00239940) only when a type-5 film event is
  queued, which category races do not queue (FACT + SEEN).

### 7.4 Award pages in screen 2 (FUN_00252190 on entry)

State 12 PRIZE item (ae, b0: msg 0xF1B {5, 4, id+1}, 0x9C6+id, event name, day 0xF1C); 13 → 14 car (turntable, then box 0xF1F); 15 part (box of
package 6, name + 0xF20); 16 C-Lv up (ae, af: 0xF1D, 0xF1E with the level). Item page first; OK → level page if queued, else state 0.
Same look as go_pass.md 6.5 (GUESS for sequences and timing). Ported in `battle_notice.*`; the native version keeps no event for the level.
Level page (19503 over 19502, sequence 0x18E): 0xF1D centred in part 0x14, 0xF1E in colour 3 in part 0x15, CANCEL lit. Out 40 frames, then at once
state 0, which starts only the loops: no 0x105, photo or data sequence, texts there from the first picture (`CategoryState::settled`).
Compared with PCSX2_ref (event 1 written into the queue, level 20): page 45 to 54 dB, the race page after it 40 to 52.
Not compared: the level page after a prize, part or car, and after a GYMKHANA level (same code, FUN_00252190 returns 0x10 there too).
RETIRE: the result page comes first, see race_pause.md (RETIRE).

## 8. GYMKHANA (first notes; gymkhana.md is the later and correct study)

Type 1 of the list → screen 2 states 3..5 (draw 24E130 / 24DDD0 / 24D420), request 2526B0; blocks built in code from course and level by
FUN_001B1000 / FUN_001B1200 (TA / CA, GUESS), kinds 7 / 8 (rules 001B3E40 cases 7, 8; end 001B7400), bits `sys+0xD05C` / `+0xD088`, table number 3.
SEEN: levels 1, 2, .. with TA ATTACK / CA ATTACK, 2 icons, own arena and HUD (LEVEL, 1ST TIME, map with numbers 1..9).

## 9. OPEN
| Item | How to close |
|---|---|
| type widget: wrap, dim items | capture; FUN_0023f240 / 0023cc30 |
| part numbers, motions, waits, lights of screen 2 and of the result page | 24FF00, 24F870, 24F390, 1E3E60; `kaido_ui.py` on 19437..19444 |
| writer of the win flag `desc+0xEC9`; sponsor table source | FUN_001B8E40 message 0xB; FUN_0031F910 |
| who sets the open bits `sys+0xD044` / `+0xD048` | writers of those words |
| TAC HUD, countdown word frames, FL / LF race of MASTER compared with a capture | captures |

## 10. Native port
- `game/category.*` (table, conditions, rank, award), `scenes/category_state.*` and `category_art.*` (screen 2), `GoPassState::Page::kCategoryType`
  (type list), `BattleResult::CategoryInfo` (result page), `HudState::sp` (SP panel 19200 of TAC). Layout: `category_race_layout.md`.
- By day the cursor of the GO PASS menu starts on CATEGORY RACE (SEEN).
- Countdown words: CATEGORY / RACE for CA; **TAC shows PREPARE / FOR / STRUGGLE** as a battle does (SEEN). TA uses CATEGORY / RACE (GUESS).
- Menu ids of the texts (reader of 19075): points 0x3B1 {colour, n, colour}, time 0x3B7. The ids 0x3BA and 0x3B5 of these documents are those of the race bank.
- CATEGORY HELP: three rows; a fourth one only while the list slides down; the car of a rival (index -1) stands first when it is the car in use;
  "PARTS" is frame 3 of 19443, "CAR" frame 1 (GUESS). The help bar stays open without a text.
- Popup of the result: 19221 with two icons, 36 pixels to the right.
- Compared with PCSX2_ref: event page 39-41 dB, icons 36-37, shift assist 45, CATEGORY HELP 44-46, result page 36, popup 36-40. Not compared: the race
  itself (TA HUD, damage of TAC), a result with a rank, the refusal popup in detail, the type list (its film runs at another moment).
- MASTER (kinds 3 / 4): the rival battle code with rival 0x1B5 + record +0x1C; the reward of a rival battle does not run. Run in native with the event opened by
  force (lost, and won with a forced rank); never compared with PCSX2_ref.
- Not ported: PADDOCK (never enabled in the game), page of a higher C-Lv, replay.
