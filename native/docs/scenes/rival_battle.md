# RIVAL BATTLE (KAIDO THEATER, item 3)

The same screen as RIVAL INFO (0x24, FUN_002DA380; info_screens.md 6), opened from screen 0x0E: field +0xC4 = 0xE. **SEEN** = PCSX2_ref, **CODE** = read.

## 1. States (OK FUN_002D4B70, CANCEL FUN_002D49D0, entry FUN_002D8DA0, drawing FUN_002D9990) (CODE)

| State | Page | OK | CANCEL |
| --- | --- | --- | --- |
| 0 | list | 8 | screen 0x0E |
| 1 | sort menu | 0 | 0 |
| 8 | rival (as 2) | 9; error cue for a rival without a loss (s16 at +2 of its row = 0) | 0 |
| 9 | profile (as 3); part 1 of 19404's profile package frame 1, part 0x34 on: BATTLE START; no honor needed | 0xA | 8 |
| 0xA | question msg 0xFA7, cursor on YES | YES 0xB, NO 9 | cursor to NO (nothing else) |
| 0xB | start position, weather, time | 0xC | 9 |
| 0xC | battle type | 0xD | 0xB |
| 0xD | shift assist, msg 0x343, cursor YES when sys+0x21D40 != 0 | race, screen 0x34 | 0xC |

- Leaving 9 for 0xA puts the four cursors of 0xB to 0; leaving for 0xC puts its cursor to 0.
- Backdrop 19694 (that of the theater, loop 0x341) and title 19699 in place of 19397; help bar without a text up to 0xA.

## 2. Page 0xB: 19314, course name 19700 (CODE)

- 19700: sequences 0x34D in, 0x34E out; part 0 frame = course of the rival. 19314: 0x1D in, 0x1E out; out of 19700 only when CANCEL leaves to 9 (it stays under 0xC).
- Rows: active row plate 0x3B + row, sequence 0x1F looped on it. Icons 0x1F+i (highlight) and 0x14+i for the direction, 0x21+i and 0x16+i weather, 0x25+i and 0x1A+i time.
  Part 0x47 frame = course. Snow courses (8, 9): part 0xD frame 0x1A, 0xE frame 0x1B, else 0x19 and 0x1C.
- Texts: 0 msg 1000, 2 msg 999, 4 msg 0x3A5; 1 msg 0x333 + direction, 5 msg 0x33F + night, 3 msg 0x339 / 0x33B / 0x33A (snow 0x33D) / 0x33C (snow 0x33E).
- Weather icons that can be chosen: bits 0xF; time: bits 3 (courses 11 and up: 1 and 1). Help: table 0x3DB9E0 by row.

## 3. Page 0xC: 19701 (CODE)

Sequences 0x34F in, 0x350 out; plate of the row 0x1F on part 0x15; highlight 0xB + i; text 0 msg 0xFA9, text 1 msg 0x35F of table 0x3DB9F0 [i] and 0x363; help 0xFA8.
i = 0 SP, 1 FL, 2 LF (kinds 0, 3, 4 of the race).

## 4. Race (FUN_002D9CC0) (CODE)

Rule block of the rival (FUN_00327940) with the kind chosen and byte 0xEE4 = 5; full course in the chosen direction, weather FUN_0022A200(course, icon), night, own car, rival's
car from its setup. The flow byte 0x3B1E94 = 1. The popup after the race shows CONTINUE and REPLAY, REPLAY SAVE pale (SEEN). CONTINUE goes back to the list with
the same cursor, scroll and order (FUN_0031CE80 / CEC0 / CEA0) (SEEN).

## 5. Port

`RivalInfo` with `theater` (pages kCourse, kType, kAssist), drawn by `rival_battle.cpp`; the race and the way back are in `GarageScene` (`theater_race_`), the phase is `kRivalBattle` of `MainScene`.
- The header of the result page shows the time of day of the race, not that of the save (SEEN).
- Nothing of the save changes after the race (GUESS: the branch of race type 5 in FUN_00210BB0 was not read).
- Measured against PCSX2_ref, both fields, rival 001, LF, lost: pages at rest 38 to 47 dB, popup after the race 40 dB, list after the race 45 to 47 dB. Below 35 dB: moments of
  the page changes. Not compared: a won race, SP and FL, night, rain, the circuits, RETIRE.
