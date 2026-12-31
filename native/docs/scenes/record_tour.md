# RECORD TOUR

Specification from static analysis of SLPM-66022 plus observation of the real game.
Marks: **FACT** = read from the code, **SEEN** = observed on the real game, **GUESS** = inference not confirmed.
Unmarked rows inside a section marked FACT are FACT. Numbers `0x...` in "msg" are message ids, five-digit
numbers are `BUILD.TOC` package entries. Very close to `record_challenge.md`; read that first for the shared widgets.

## 1. Overview

SEEN flow: mode select -> RECORD TOUR -> CONTINUE / NEW GAME -> group page (R / J / A / B / EXIT) -> car select
("No. 1/5") -> stage menu (STAGE 01 ...) -> race -> result pages -> popup (REPLAY / REPLAY SAVE / NEXT STAGE)
-> stage menu of the next stage -> ... -> after stage 11 the end screen.

FACT: the tour is 11 stages. In each stage the player and 11 generated rival teams (12 entries) get a place;
the best 6 score points; points add up over the tour.

| Screen | Content |
|---|---|
| 0x21 | the tour screen: group, car, colour, stage menu, ranking, questions (ctor FUN_002D3E50, vtable 0x3E2950) |
| 0x22 | end of tour (ctor FUN_00384660) |
| 0x26 / 4 / 0x16 / 1 / 0x34 | SETTING / COURSE INFORMATION / OPTION / save screen / race |

FACT: mode select item 2 goes to 0x21 with the same CONTINUE / NEW GAME sub menu as CONQUEST (`home.md`).
CONTINUE is enabled when s16 at sys+0x210F0 equals 1 (sys = FUN_00313B20(0)). The NEW GAME hook FUN_00316BE0 is empty;
the old tour is only replaced when a car is confirmed (section 3, "Leaving").

## 2. Packages (screen 0x21, list at 0x3C5AC0; FACT)

Common set as in other menus: instances 0..9 = 19301-19307, 19739 (id 5), 19580, 19614; 0x25-0x27 = 19425, 19426,
19484; 0xF1-0xF7 = 19429-19435; 0x143 = 19513. Instance 6 = 19306, instance 7 = 19307 (question box).

| Instance | TOC | Use |
|---|---|---|
| 0x0A / 0x0B | 19324 / 19325 | car select / colour select |
| 0x0E | 19448 | car spec panel |
| 0x13 | 19617 | (not traced) |
| 0x144, 0x145, 0x146 | 19544, 19545, 19546 | group page (0x146 also used by the other states) |
| 0x147 | 19547 | group plate (part 0 frame = group) |
| 0x148 | 19548 | stage menu: 6 icons and label |
| 0x149 | 19549 | (not traced) |
| 0x14A | 19733 | header: stage number, weather icon, course |
| 0x14B, 0x14C | 19550, 19551 | RANKING page (0x14C holds the text parts) |

Screen 0x22 (list at 0x3C5A80): common set plus 0x14D = 19689, 0x14E = 19691, 0x14F = 19692, 0x150 = 19690.

## 3. Screen 0x21 (FACT unless marked)

### 3.1 States (manager at obj+4; get FUN_0020C0B0, set FUN_0020C0C0)

| State | Page | Help message | Notes |
|---|---|---|---|
| 0 | group select, 5 icons | 0xA80 + cursor | label msg 0x26E + cursor (GROUP R/J/A/B), 0xA7F "EXIT" for item 4 |
| 1 | car select | 0x3BF | |
| 2 | colour select (groups A and B only) | 0x3CD | colour index from FUN_0031B590(car) |
| 3 | stage menu, 6 icons | 0xA8B + cursor | labels msg 0xA85 + cursor on part 0x14 of 0x148 |
| 4 | RANKING (menu label RESULT) | none | |
| 5 | question SHIFT ASSIST, msg 0x343 | | |
| 6 | question msg 0xA91 (end the tour?) | | cursor starts on NO |
| 7 | question msg 0xA01 (save?) | | cursor starts on YES |

Help 0xA80..0xA84: "join group R (RANK S) / J (A) / A (B) / B (C)", "end RECORD TOUR".
Stage menu labels 0xA85..0xA8A: SETTING, RESULT, COURSE INFO, GO RACE, OPTION, EXIT.

Object fields: +0x1E9 group cursor (0..4), +0x1EA car record copy (car number at +0x1F2), +0x2AE stage menu cursor,
+0x2AF question cursor (0 = YES), +0x2B0 shift assist choice, +0x2B4 question mask, +0x2C0 car set (9 words),
+0x2E4 stage index (from save +2), +0x3C history stack of {state, flag}, count at +0xBC.

Entry state (ctor):

- from mode select (0xF): NEW GAME -> state 0; CONTINUE -> load the save, state 3, cursor 0.
- from SETTING (0x26): copy the edited car record into the tour block, state 3, cursor 0.
- otherwise load the save, state 3, cursor: 5 if previous screen is 1 (save), 4 if 0x16, 2 if 4, else 0.
- history is prefilled with states 0, 1, 2.

### 3.2 Input and transitions

OK = pad bit 0x10, CANCEL = 0x20. Sounds through FUN_0020CFD0: 0 on OK, 2 on CANCEL, 3 or 4 on a cursor move
(result type 0/1 -> 3, 2 -> 4). In states 0 and 1 a cursor move resets the car record byte +0x1EA; in state 1 the
default parts are applied again to the newly shown car.

OK (FUN_002CFD20):

- state 0: item 4 -> screen 0xF. Else build the car set (FUN_002D3120: cars 0..0x107 whose DB byte +0x2F7 equals
  the group; DB entry FUN_00185C10(car)), take the first car, default parts, -> state 1.
- state 1: group 2 or 3 -> state 2; group 0 or 1 -> state 3. State 2 -> state 3.
- state 3 by cursor: 0 screen 0x26; 1 state 4; 2 screen 4; 3 state 5; 4 screen 0x16; 5 state 6.
- state 4: back.
- state 5: both answers start the race (the answer is the shift assist flag): set tyres, build the race
  descriptor, go to screen 0x34. If stage index > 9, the screen after the race is set to 0x22.
- state 6: YES -> state 7; NO -> back.
- state 7: YES -> FUN_0031CE40(1), screen 1 (save); NO -> screen 0xF.

CANCEL (jump table 0x3DB840): state 0 -> cursor to EXIT; states 1, 2, 4, 5, 7 -> back (pop history);
state 3 -> cursor to EXIT; state 6 -> cursor to NO.

Question 5: entry cursor = (sys+0x21D40 != 0); mask = FUN_0031CCD0(car, 0): 2, or 3 if car DB s32 +0x1A0 <= 0;
with bit 0 clear, part 0x0F of the question is drawn at alpha 0.3. Draw uses FUN_0021D2C0(q, 0x2C7, 0x2C8, 0)
(YES / NO). SEEN: cursor on NO.

### 3.3 Leaving and new tour

FUN_002D0330: when leaving state 1 or 2 into state 3, FUN_00316BF0(save+0x210F0) starts a new tour (clear the block,
stage 0, group 0, generate the stage 0 record, default car, in-progress flag = 1), then writes the chosen group to
+4 and the car record to +6.

### 3.4 Per state content (anim FUN_002D20D0, draw FUN_002D2B60)

Sequence calls are FUN_00222850(instance, slot, sequence, loop).

- **State 0**: 0x145 (0, 0x1E1, 0) and (2, 0x1E2, 1); 0x144 (0, 0x1DF, 0); list group 0x14 on 0x144, cursor = group.
  Group name on part 0x11.
- **State 1**: car panel FUN_0021EC50 / FUN_0021E270 (car, set), spec panel FUN_0021EF50 / FUN_0021EE60; part 0 of
  0x147 frame = group; part 2 of 0x145 shown. 3D car: FUN_0020F230(2,4), (3,0), (4,0), (1, car record); (5,0) once loaded.
  Same 3D setup in states 2, 3, 5, 6, 7.
- **State 2**: colour widget FUN_0021D580(car, colour) on 0x0B.
- **State 3**: 0x148 (0, 0x1E3, 0), (1, 0x1E4, 0); list group 0x17 on 0x148 with cursor +0x2AE; 0x147 part 0 frame = group.
  0x14A part 0 = msg 0xA94 ("STAGE n", n = stage+1), part 3 frame = stage index, part 1 frame = weather icon:
  kind 0 -> 0x0C, 1 -> 0x0D, 2 -> 0x0E, 3 -> 0x0B, 4 -> 0x10, 5 -> 0x0F. Part 2 of 0x145 hidden.
- **States 5, 6, 7**: question instance 7 over the 3D car (FUN_0021CDA0 for 6/7, FUN_0021C7A0 for 5).

SEEN in state 3: header "RECORD TOUR", weather icon, STAGE 01, HAKONE, turning car on a mirror floor, 6 icons with a label plate.

### 3.5 RANKING page (state 4; FUN_002D04E0, instance 0x14C)

| Part | Content |
|---|---|
| 0x72..0x75 | group name (0x26E + group), then the three car strings FUN_0031A010 / 30 / 40 |
| 0 / 1 | "TIME" / player's total without loss time |
| 2 / 3 | "LOSS TIME" / total loss time |
| 4 / 5 / 6 | "TOTAL TIME" (0x3A6 + 0x3A5) / total with loss / signed difference to the total of the current points leader (msg 0x3B8 "+", 0x3B9 "-", 0x3BA zero) |
| 7 / 8 / 9 | "TOTAL WINNING POINT" (0xA97) / player's points / signed difference to the leader |
| 0x22-2i | "STAGE n" for i = 0..10 (msg 0xA94; bank 3 for the last finished stage, 5 otherwise) |
| 0x23-2i | points the player got in stage i; msg 0xA96 ("--pts") if not run |

With no finished stage, parts 1, 3, 5, 6 show msg 0x374 (dashes) and 8, 9 show 0xA96. Times are msg 0x3B7.
Part 0x78 is hidden while the stage index is 0. SEEN: the 11 stages are in two columns (6 + 5).

## 4. Save block: sys+0x210F0, 0xC50 bytes (FACT)

| Offset | Content |
|---|---|
| +0 | s16 in progress |
| +2 | s16 stage index 0..10 |
| +4 | u8 group 0..3 (R, J, A, B) |
| +6 | car record, up to +0xC8 (car number s16 at +0x0E) |
| +0xCC + n*0x10C | 11 stage records (ends exactly at 0xC50) |

Stage record (0x10C bytes):

| Offset | Content |
|---|---|
| +0 .. +0x9B | ordered list of 12 entries: linked nodes of {s16 next, s16 entry} (12 of 4 bytes), list heads at +0x2C..+0x38 (free +0x30, used +0x34, count +0x38), entries {u32 packed time, s32 id} from +0x3C, 8 bytes each |
| +0x9C | rival reference: 10 words of section times, count (10) at +0xC4; not overwritten by the player result |
| +0xC8 .. +0xEF | player result: 10 words of section times |
| +0xF0 | number of sections (0 when retired) |
| +0xF4 | loss time (when retired: the stage's retirement time, section 7) |
| +0xF8 | hits |
| +0xFC | player's place in the stage, 0..11 |
| +0x100 | 1 = retired (set when the section count is 0) |
| +0x104 | u8 weather 0..3 |
| +0x108 | u32 random mask (below) |

Ids: 0..10 rival teams, 11 the player. The block is held in memory; it reaches the card only through the normal
save (stage menu EXIT -> YES -> save screen). The car is fixed for the tour; SETTING edits the record at +6.

## 5. Stages, weather, targets (FACT)

Course of stage 0..10 (FUN_0022A0C0): courses 1, 9, 0, 4, 10, 3, 12, 2, 6, 5, 11. Direction = the default of
FUN_00229D30(course, 0): entries {9, 0} (downhill) for passes, {0, 1} for circuits. Always daytime.
SEEN: stage 1 is HAKONE, downhill, daytime.

Stage record generation FUN_00317AD0(record, group), done when the previous stage is committed:

- Weather: 3 ints {A, B, C} at 0x3DCD90 + group*0x0C. With separate random draws: rand % A == 0 -> 3,
  else rand % B == 0 -> 2, else rand % C == 0 -> 1, else 0.
- Weather to kind (FUN_0022A200): 0 -> 0 FINE; 1 -> 3 CLOUDY; 2 -> 1 RAIN (2 SNOW on courses 5 and 6);
  3 -> 4 STORM (5 SNOWSTORM on courses 5 and 6). Kind names: FUN_00319E10, msg 0x339.. .
- Mask (FUN_003180A0): {lo, hi} at 0x3DCE20 + group*8; n = lo + rand % (hi-lo+1) distinct random bits out of 1..7.
  It goes to race parameter +8 unless the kind is 2 or 5. GUESS: gallery spots.

Target rows: pointer at *0x500440 + 0xA4, BUILD.TOC 3139 (1760 bytes: 11 stages x 4 weathers x 10 words,
row = stage*0xA0 + weather*0x28; FUN_0031F5B0). Unit 1/60 s. Word 0 is the retirement
time of the stage (section 7); words 1..9 are the section times.

## 6. Rivals (FACT)

Generated at every GO RACE (FUN_002D3220 -> FUN_003175B0); not saved until the stage is committed.

1. For i = 0..9: section[i] = time(word i+1 of the row) + random ms in [lo1, hi1). For i = 9 the code reads past
   the 40 copied bytes, and no write to that stack word was found. Implement it as 0 + random (GUESS, open point 3).
2. base = sum of the sections (FUN_00347C80).
3. Weighted random draw without replacement of the 11 team ids (FUN_00317EC0 / FUN_00317C90; 11 u32 weights at 0x3DCE80).
4. In draw order each team gets base, then base += random ms in [lo2, hi2). The first drawn team is fastest.

SEEN check (stage 1, FINE, group R): the gaps between places 7..11 lie inside [lo2, hi2) and the times agree with
base = sum of words 1..9 plus at most a few seconds.

{lo1, hi1, lo2, hi2} per group: 4 ints at 0x3DCEB0 + group*0x10. Random = FUN_00141480.

Team names: msg 0x66D + id + group*11 (44 strings, "TEAM ..."; the Latin set is in the bank of 19076); player = 0x699.

## 7. Placing and points (FACT)

- **Retired run**: the player result is blank (section count 0) except the loss time, which is set to word 0 of the
  stage's target row (converted by FUN_00314080; staged at 0x4C954C). So the time used is that value (several
  minutes, slower than every rival): the player is 12th and gets 0 points; +0x100 = 1.
- Player's time = sections plus loss time (FUN_003478F0). FUN_003172E0 inserts it after all entries with a smaller
  time (a tie favours the player), stores the place and the player result.
- Points for place index i (0-based): max(6 - i, 0), i.e. 1st = 6 ... 6th = 1. FUN_00316CD0 adds them to the entry
  with the same id and sorts (FUN_00316F10); totals are rebuilt from the stage records each time (FUN_00316B50,
  initial list FUN_00317100).

## 8. Race

FUN_002D3220: tyres first (FUN_002D2CF0): kind 0/3 or course 0xB -> part 0x23B on both axles, 1/4 -> 0x247,
2/5 -> 0x24D. These tyres stay on the car: FUN_002C3A50 (tyres of special cars for the weather) is not called (SEEN in a file: type 0, level 5 on HAKONE). With them and the mask a whole stage (15500 steps,
172 wall hits) of the port has the speeds, sections and LOSS TIME of PCSX2_ref. Game mode (0x3B1E94) = 3; race parameters: course, direction 0, weather kind, night 0, entries, mask,
+0x0C = -1; descriptor type +0xED0 = 2 (as TIME ATTACK); descriptor +0xF8B = group, and the stage index is stored.

Default parts at car select (FUN_002D2E70): part 0x169 or 0x168 by car DB byte +0x2C5; groups A and B add a set
chosen by DB byte +0x2C4 (classes 0-2, 3-4, 5-6, 7) and a fixed list; groups R and J use FUN_00186DE0.

HUD (FUN_001FD860, situation 8): top panel 19205, further packs 19217, 19237, 19223, plus 19234-19236, 19279 and a
course name picture pack. Draw FUN_001EFDE0 (row 13 of 0x3BF580): PLAYER'S TIME, LOSS TIME, HIT (max 999), car
strings (parts 0x44..0x46), a list of the last 4 sections (numbers parts 0x3F..0x42, frame 0x22 + section; times at
parts 0x2C, 0x25, 0x1E, 0x17). SEEN: 4 lines, dashes before the start, "RECORD TOUR" lettering at the countdown.

Loss time: penalty rules of TIME ATTACK (`record_challenge.md` section 7) (GUESS that the flags are identical).
Pause menu: CONTINUE, BGM, SE, VIBRATION, RETIRE (no RETRY).

End of race (FUN_001B2C00, mode 3): player result from descriptor +0xD94 (blank, section 7, unless +0xEC8 == 1), FUN_003172E0, add
points; result data in 0x4C9550 (totals), 0x4C95F0 (stage list; +0xFC at 0x4C96EC), 0x4C95EC (player's total rank),
0x4C968C (reference sections). No record or RP handling. Leaving the race (FUN_00210BB0, once) commits each run
race with FUN_003169A0: copy into the record of the current stage, stage++, generate the next record.

## 9. Result pages (race overlay, FACT)

Page variable +0x1574, order: 2 PLAYER RESULT -> 3 STAGE RESULT -> 4 TOTAL RESULT -> 0 place page -> 1 popup
(5..8 = memory card pages of REPLAY SAVE). OK advances (FUN_001E5CC0); CANCEL goes back one page (FUN_001E5BE0),
and is refused on page 2. Sounds FUN_001D7510: 5 OK, 6 cancel, 8 refused.

| Instance | TOC | Page |
|---|---|---|
| 0x0C | 19217 (GUESS) | background and "RECORD TOUR" tag |
| 0x0E | 19234 | PLAYER RESULT |
| 0x0F | 19235 | STAGE RESULT |
| 0x10 | 19236 | TOTAL RESULT |
| 0x08 | 19237 | place page, not 1st |
| 0x11 | 19279 | place page, 1st |
| 0x09 | 19223 | popup |
| 0x12 | per course | course name picture |

### 9.1 PLAYER RESULT (FUN_001E1C30)

| Part | Content |
|---|---|
| 0x4F | group name |
| 0x50, 0x51, 0x52, 0x53 | maker, car name, type, direction |
| 0x54, 0x55 | time of day (FUN_00319E80), weather |
| 0x56..0x5E | "SECTION n" (0x3B4) |
| 0x5F, 0x60, 0x61 | PENALTY (0x394), TOTAL TIME, WINNING POINT |
| 0x62.., 0x6D.. | section times and differences to the reference sections (FUN_001E1050) |
| 0x6B, 0x6C | hits (max 999) or msg 0x69B RETIRE; loss time |
| 0x76, 0x77 | total (cap 99'59"999), total difference |
| 0x78 | points, max(6 - place, 0) (msg 0x3BA) |

Retired: rows show dashes. SEEN only for a finished run with a capped (99'59"999) time, not for RETIRE. FUN_001E8F40 also sets: part 0x0C frame 0x12/0x13 day/night, part 0x0D course, part 0x11
weather frame (kind 0..5 -> 3, 4, 5, 2, 7, 6), part 0x12, part 0x0B (hidden when descriptor +0xEE5 == 4).

### 9.2 STAGE RESULT (FUN_001E1800) and TOTAL RESULT (FUN_001E1560)

12 entries, 6 rows visible, scrolled by a list widget; initial cursor = the player's index; the player's row has a highlight.

| Item | STAGE (0x0F) | TOTAL (0x10) |
|---|---|---|
| group name / course | 0x81 / 0x82 | 0x86 / - |
| name, row i | 0x0E + 3i | 0x15 + 2i |
| "pts" | 0x0F + 3i (msg 0x397) | 0x16 + 2i |
| time | 0x10 + 3i (msg 0x3B5 / 0x374) | - |
| rank frame | part i = rank + 0x0D | part i = rank + 0x0D |
| points digits | part i+7 frame max(6 - rank, 0) + 0x19 | parts 7+2i (tens, hidden below 10) and 8+2i, frame digit + 0x19 |
| highlight | 0x86 + i | 0x8A + i |
| up / down arrows | 0x25 / 0x26 | 0x24 / 0x25 |
| list widget | part 0x85, sequences 0x30 / 0x2F, (2, 0x2E) | part 0x89, sequences 0x33 / 0x32, (2, 0x31) |

### 9.3 Place page

The player's place in this stage: digit parts 0 and 1 (frames n/10 + 4, n%10 + 4), suffix part 2 (frame 0x11 ST,
0x0E ND, 0x0F RD, 0x12 TH), group letter on part 5 (19237; frames for R, J, A, B = 0x0C, 0x0B, 9, 0x0A) or part 8
(19279, when 1st; frames 3, 2, 0, 1), plus the course name pack. SEEN: "GROUP R, HAKONE, 12TH".

### 9.4 Popup

Kind 4 (items at 0x3D5BC0 + kind*5): {2, 3, 6}. Help msg = 0x6A9 + item.

| Item | Label | Help | Action |
|---|---|---|---|
| 2 | REPLAY (0x39A) | 0x6AB | play the replay, then return to this popup |
| 3 | REPLAY SAVE | 0x6AC | card flow as in `replay.md`, then back |
| 6 | NEXT STAGE (0x390 + 0x3A1) | 0x6AF | leave: commit the stage, back to screen 0x21 state 3, cursor SETTING |

Icon groups {0x0E, 0x0D, 0x0F} (table 0x3D5BE0 + kind*0x0C), sequences 0x3C (in), 0x3D (table 0x3D5C30 + kind*8),
label on part 0x0B. After RETIRE, REPLAY and REPLAY SAVE are disabled. When returning from a replay the cursor is on
item 2. NEXT STAGE does not save to the card. After stage 11 leaving goes to screen 0x22.
SEEN: the replay save list has NEW DATA and an info panel (RECORD TOUR, date, 105KB, car, course, conditions, TOTAL TIME).

## 10. Screen 0x22, end of tour

| State | Instances and sequences | Content |
|---|---|---|
| 0 | 0x14D (0, 0x334, 0), 0x150 (0, 0x339, 0); 0x14D part 0 frame group + 0x0C | table of all stages |
| 1 | 0x14E (0, 0x335, 0), (2, 0x336, 1); part 0x0F frame group + 5 | total rank is 1st |
| 2 | 0x14F (0, 0x337, 0), (2, 0x338, 1); part 0x10 frame group + 5 | any other rank |

- State 0 advances (FUN_003858A0) to 1 or 2 by the player's final rank, either when its intro has finished or on
  pad bit 0x40.
- States 1 and 2: OK and CANCEL (sounds 0 and 2) both go to mode select (screen 0xF); leaving clears the tour block
  (FUN_00316C20, and FUN_00316BF0 first on CANCEL), so CONTINUE is disabled. No save prompt on this screen.
- State 2 shows the rank number: part 0 frame 0x0B and part 1 frame (rank+1) % 10 + 10. With the 0-based rank
  below 9, part 0 (tens) is hidden; otherwise it is shown.

State 0 table (FUN_003848D0, instance 0x14D): parts 2, 3, 4 = car strings; then per stage a block of 11 parts from
5 + 11i: course name, weather, "STAGE RESULT" (0xA98), place (0xA9A..0xA9C = 1ST..3RD, else n + 0xA9D "TH"),
stage time (0x3B7), stage points, "TOTAL RESULT" (0xA99), total time so far, total points so far. A retired
stage shows 12TH and msg 0xA9E "RETIRE".

SEEN (a tour with ten stages run was put into the memory of the original, then the last stage was retired from):

- The last item of the popup after stage 11 reads TOTAL RESULT (0x3A6, 0x6A2) with help 0x6A9 + 7.
- State 0 is a roll: seq 0x334 moves part 0x8D of 0x14D from y 0 (label 180) to -5376 (label 3300); 0x339 fades the pictures of 0x150.
  Black over the pictures (part 0x8C) comes in from 3040 on; the column with its texts is drawn over it, the shades of its ends (0x8A, 0x8B) last.
- The roll ends by itself after 3300 labels, or on START; the page with the place fades in 42 labels later. Its loop (0x336 / 0x338) starts 61 labels after its intro.
- OK or CANCEL there: mode select with the cursor on the first icon.

## 11. Open points

1. (Settled, SEEN: after the last race the popup leads to screen 0x22.)
2. (Settled: pad bit 0x40 is START.)
3. (Settled, SEEN in memory: the tenth rival section is 0 + random; list nodes are {next, entry} with -1 at the end, the heads are {node, -1}.)
4. BGM of each screen, the countdown words and the result jingles were not traced.
5. Packages 0x13 and 0x149; the sequences of the RANKING page (instances 0x14B / 0x14C) and of state 1/2.
6. (Settled, SEEN in a file of the original: name REC, title 4; 0xED1 = 3, 0xEE4 = 0, 0xEE5 = 4, 0xEE8 = 1, 0xF8C and what follows 0, +0xC = stage mask. The port writes the same bytes but for the date,
   the random cameras, 11 steering values after the goal and four bytes that the original leaves uninitialised.)
7. Msg 0xA92 / 0xA93 (warning that SETTING is unavailable without saving) has no traced user.
8. The 3D room/environment: FUN_0020F230(2, 4) is assumed to pick the same car room as the RECORD CHALLENGE car page (GUESS).
9. (Settled: the stage mask is the set of open CA areas, race + 0xC: loose ground on the road there.)
