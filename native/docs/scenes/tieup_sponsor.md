# TIE-UP SPONSOR (screen 0x2B, day HOME icon 3)

Status: built (`scenes/tieup_sponsor.cpp`, race in `garage_scene.cpp`). List, questions, result pages 42 - 49 dB; battle page 42 - 50 dB (car region aligned on its own, loading takes another time); countdown and race of a CAT and a TAC test 35.0 - 36.4 dB (even and odd rows are swapped in those captures). Not compared: a won race, the other kinds, the end of a race. FACT = read in the code, SEEN = picture of PCSX2_ref.

- Ctor FUN_002FCCC0, vtable 0x3E2C30: build 2FC6B0, enter 2FC670 / 2F9380, redraw and input 2FC5E0, 2F90E0, 2FB700, 2FB220, 2FAD90, leave 23EDF0 (roles to be confirmed).
- UI instances (list 0x3C5EA0[0x2B]): 0x25..0x27, 0xF1..0xF7, 0x117..0x122, 0x21, 0x143 and the common set.
- Sponsors 0..0x27. Known: bits `sys+0xCE4C`; under contract: bits `sys+0xCE54` (at most 16). `scr+0x220[40]` = the known ones in order (0xFF = none),
  `scr+0x248[16]` = those under contract, `scr+0x200` = number known, `scr+0x1EC` = cursor, `scr+0x1E8` = state after the race, previous screen 9: see "First state".
- Record of a sponsor FUN_0031F910(i) (TOC 3126, 0x28 bytes): s16 +0x22 = number of the test; rival of the test = record 0x18D + that number (FUN_0031F930, TOC 3101).
- Pages SEEN (save snapshot, day): list = three logos with arrows, name, CONTRACT FEE in CP, badge "not under contract", OK = TRY SPONSOR TEST, count n/16;
  OK -> battle page (as in GO PASS): course and direction, kind of battle (SP), HELP on TRIANGLE + R1, the car of the TEST turning (not the car of the player, see below), menu GO BATTLE / COURSE DATA;
  COURSE DATA = the COURSE INFORMATION screen of the other menus (course map, FULL / SECTION).
- Capture: day by writing 0 to 75A044 at stop 1800; inputs RIGHT 2200, 2250, 2300, OK 2400 (list from 2540), OK 2700 (battle page).

## States (FACT: input FUN_002F90E0, OK FUN_002F8940, CANCEL FUN_002F8780, enter jump table 0x3DC4E0, layout FUN_002FB700)

Default help message `scr+0x210` = 0x32E. A stack of (state, value) at `scr+0x3C`, depth `scr+0xBC`: CANCEL and "back" pop it. OK = pad mask 0x10, CANCEL 0x20, HELP (TRIANGLE + R1) 0x1000. Cues: move 3, refused 4, OK 0, CANCEL 2.

| State | Page | Instances / sequences (part, seq) | OK | CANCEL |
|---|---|---|---|---|
| 0 | list of sponsors | 0x117 (0, 0x15B); 0x118 (0, 0x134) (1, 0x135), arrows part 0x15 seq 0x2B; 0x119 (0, 0x136) (1, 0x137); scroll seqs 0x138 / 0x139 and 0x14B / 0x14C | FUN_002FCBA0(sponsor) != 0 -> 3; else the test rival is copied to `scr+0x258`, then 2 when `sys+0xCD8` != 0 and the byte `scr+0x2A0` is 0xB..0x12, else 5 | screen 0xC |
| 1 | popup (inst 6) | default popup | screen 0xC | screen 0xC |
| 2 | popup (inst 6), refused | default popup | back | back |
| 3 | question (inst 7) | 0x2C7 / 0x2C8 | `scr+0x1F2` = 0 -> 4, else back | cursor to 1 (NO) |
| 4 | popup (inst 6) | default popup | back to 0 | back to 0 |
| 5 | battle page | 0x11A (0, 0x13E) (2, 0x15A); 0x11B (0, 0x13A) (1, 0x13B); 0x11C (0, 0x13C) (1, 0x13D); two icons, cursor `scr+0x1F0` | icon 0 -> 6; icon 1 -> screen 4 (COURSE DATA) | after a race (FUN_0031CEE0 = 9) screen 9, else back; HELP -> 7 |
| 6 | question (inst 7): shift assist? | 0x2C7 / 0x2C8, item 1 at alpha 0.3 when `scr+0x204` bit 0 is clear; cursor `scr+0x1F1` from `sys+0x21D40` | FUN_002FC760, then the race (gate 0x34) | back |
| 7 | HELP of the kind of battle | 0x120 (0, 0x143) (1, 0x144); text `scr+0x208` | back | back |
| 8 | result page A | 0x11F (0, 0x141) (1, 0x142); 0x11D (0, 0x145) (1, 0x146) | back to 0 | back to 0 |
| 9 | result page with a choice | 0x122 (0, 0x150) (1, 0x151), choice object 0x24 | `scr+0x1F2` = 0 -> 0xB, else 0xA | cursor to 1 |
| 0xA | page | 0x121 (0, 8) (1, 9); 0x11D as state 8 | back to 0 | back to 0 |
| 0xB | list of the contracts (which one to end), cursor `scr+0x1F4` | 0x117..0x119 as state 0, 16 places | 0xC | back |
| 0xC | question (inst 7) | 0x2C7 / 0x2C8 | 0 -> 0xD, else back | cursor to 1 |
| 0xD | popup (inst 6) | default popup | 0xE | - |
| 0xE | new contract | 0x11E (0, 0x13F) (1, 0x140) (2, 0x14F); 0x11D as state 8 | back to 0 | back to 0 |

- 0xD -> 0xE: FUN_00238D20(sys, `scr+0x248[scr+0x1F4]`) ends the old contract, then bit of the sponsor in `sys+0xCE54` is set and `sys+0xC20` += 1.
- State 4 on entry also calls FUN_00238D20 for the sponsor of the list: state 3 is therefore the question to end a contract that is running.
- Kind of battle = byte `scr+0x288` (record +0x30). Picture of 0x11C part 0 / part 5: 0 -> 9 / hidden, 1 -> 5 / 3, 2 and 7 -> 10 / 4, 3 -> 7 / hidden, 4 -> 8 / hidden, 5 -> 11 / 4, 6 -> 6 / 3.
  HELP picture of 0x120 part 0x11 and message: 0 -> 4, 0xF34; 1 -> 0, 0xF35; 2, 7 -> 5, 0xF3A; 3 -> 2, 0xF38; 4 -> 3, 0xF39; 5 -> 6, 0xF36; 6 -> 1, 0xF37.
- With fewer than 3 known sponsors, a move beyond the end of the list wraps or is refused (cue 4) by the list object.
- 0x11D shows one of its parts 0, 1, 2 (state 0xE, 8, 0xA) with the picture of the sponsor (frame = number of the sponsor).
- FUN_002FCBA0(i) = the sponsor is under contract.

## The race of the test (FACT: FUN_002FC760)

- The player drives the car of the sponsor: setup of rival record 0x165 + s16 (sponsor record +0x20), at rec + 0x4C (FUN_003273F0). The other car is record 0x18D + s16 (+0x22), added only for
  the kinds 4, 3 and 0 of the race block. The battle page shows the car of record 0x165 + n (FUN_002FCB40 -> `scr+0x3DC`).
- Race block: mode 3 (`+0x14`), course = FUN_0022A0C0(rec 0x18D+n, byte +0x48), direction bit 0x20000000 of its word +0x34, start and goal s16 +0x2C / +0x2E, FUN_0022A200(course, `sys+0xCD8`), byte `sys+0xD14`
  and, when it is set, word `sys+0xCE4 + 4 * course`; +0x10 = number of the sponsor. Kind 7 (gymkhana): course 8, start 0, goal 1.
- Shift assist `scr+0x1F1` goes to the player's car block. Afterwards the game comes back with previous screen 9.
- FUN_00238D20(sys, i) clears bit i of `sys+0xCE54` and walks over the cars of the player (list `sys+0xD74`, count `sys+0xE44`, cars 0xD8 each at `sys+0xE48`): FUN_0032C880(car, byte +0x24 of the
  sponsor record) takes the stickers of the sponsor off.

## First state (FACT: end of the ctor FUN_002FCCC0; previous screen = manager +0x20)

- 0xC (HOME): state 1 when no sponsor is known, else 0.
- 9 (back from COURSE DATA is the same screen object; 9 = the race was built and left): state 5, cursor on the sponsor whose test it was, page cursor `scr+0x1F0` = 1, state 0 pushed on the stack.
- anything else (after the race): the oldest event of type 4 in the event list `sys+0xD0B8`: its sponsor (w3) sets the cursor, its kind (w1) the state (names of the words as in day_night.md 3.4):
  0 -> 0xE (contract signed), 1 -> 8, 2 -> 9 (won, but 16 contracts already: choose). Then all events of type 4 are removed.

## Result of the test (FACT: FUN_0022C2F0, case 3 = mode of the race block)

- The statistics of FUN_0022C2F0 are only for modes 1 and 2, so a test adds none (distance, time, wear of tyres). First FUN_0032DB60(sys+0x5258, rival) as after the other rivals.
- Number of the sponsor = rival - 0x18D.
- Won (`race+0xEC9` = 1): C-EXP `sys+0xC30` and `sys+0xD6C` += 15 (FUN_00327DE0), but only 1 when the last open course (table 0x49C4 with FUN_00327240) has one of its two level bits
  at `sys+0xC88 + 4 * course`. Fewer than 16 contracts: contract bit in `sys+0xCE54` set, `sys+0xC20` += 1, event {4; w1 = 0, w3 = sponsor}. 16 contracts: event {4; w1 = 2, w3 = sponsor}, nothing else.
- Not won: `sys+0xD6C` -= 3 (FUN_00327DD0), not below 0; event {4; w1 = 1, w3 = sponsor}.
- No prize money here. Only this function posts events of type 4.
- The same test can be started from the parking area (FUN_002711F0: rival of kind sponsor in the lineup; same race block, course = the one of the parking area).

## Next steps

1. The daily income of a contract is in `day_advance.md`.
2. `sponsor(i)` of `game/day_tables.h` and `SponsorRecord` of `game/gymkhana.h` already read TOC 3126; SPONSOR INFO (screen 0x28) already draws logos, names and the end of a contract: reuse.
3. Pictures of all pages are taken (tool `ts2.sh NAME KIND SPONSOR STOPS INPUTS`: day HOME, event of type 4 at 766474, previous screen D6CA80 = 0xD at stops 2440..2540; captures ts3 won, ts4 lost,
   ts5 16 contracts and replace, ts6 refuse and end a contract, ts7 list and CANCEL, ts8 HELP and shift assist).

## Pages SEEN (all in Japanese except titles)

- 0xE SUCCESS: "contract made with <name>", CONTRACT FEE, logo. 8 FAILURE: "no contract", logo. 9: "contracts are full ... end one?", YES / NO vertical, starts on YES. 0xA: "contract not made", logo.
- 0xB: list of the contracts, help line "choose the sponsor to end". 0xC and 3: "end the contract with <name>?", YES / NO, starts on NO, the list stays dark behind. 0xD and 4: "contract ended"; OK.
- Badge of the list: red "under contract" with TIE-UP CANCEL, or gold "not under contract" with TRY SPONSOR TEST. The count goes to 15/16 only when the list is entered again.
- HELP over the battle page (R1 held, then TRIANGLE); question of the shift assist starts on NO (from `sys+0x21D40`); behind both the car keeps turning.
- CANCEL in the list goes back to the day HOME with the cursor on TIE-UP SPONSOR.

## Texts and pictures (FACT: redraw FUN_002FA0A0 states 0..4, FUN_002F9A20 states 0xB..0xD, FUN_002FA900 states 8..0xA and 0xE)

Name of sponsor i = message FUN_00319FD0(i). `n` = known sponsors (states 0..4) or 16 (states 0xB..0xD, list `scr+0x248`).

| Where | Content |
|---|---|
| 0x118 text parts 2 / 3 | name of the sponsor shown by the turn / under the cursor |
| 0x118 text 4 | 0xF23 with (contracts, 16), right aligned (3); 5 = 0xF21, 6 = 0xF22 centred; 7 = fee, word +4 of the record (in 1,000 CP), format 3 |
| 0x118 part 0x15 | arrows, seq 0x2B restarted at a move; hidden when the state is not 0 / 0xB or is just starting |
| 0x118 part 0x1A, part 9 | picture 0 and 6 under contract (always in 0xB..0xD), 1 and 7 not under contract |
| 0x119 parts 0, 1, 2 | logo (picture = sponsor) of cursor - 1, cursor, cursor + 1, modulo n; part 3 = cursor - 2 or + 2 while turning left / right |
| n < 3 | no wrap: part 0 (and 0x118 part 1, arrow) hidden at the first, part 2 (and 0x118 part 0) hidden at the last, part 3 hidden |
| Help line | 0xF2F not under contract, 0xF30 under contract, 0xF31 in 0xB..0xD, `scr+0x210` (0x32E = empty) in 2..4 |
| Popup inst 6 | states 4, 0xD: name + 0xF27; state 2: 0xF33. Question inst 7, states 3, 0xC: name + 0xF26, cursor `scr+0x1F2` |
| 0x11E (SUCCESS) | text 0x17 = name + 0xF28; 0x16 = 0xF22; 0x15 = fee, format 3 centred |
| 0x121 (not made) | text 0x11 = name + 0xF2A |
| 0x122 (16 contracts) | parts 0x21 / 0x22 / 0x23 = 0xF25 / 0x2C7 (YES) / 0x2C8 (NO) |
| 0x11F (FAILURE) | text 0x14 = name + 0xF29 |
| Popup inst 6, state 1 | 0xF24 (no sponsor known) |

Redraw by state: 0, 2, 3, 4 FUN_002FA0A0; 1, 8, 9, 0xA, 0xE FUN_002FA900; 5, 6, 7 FUN_002F93F0; 0xB, 0xC, 0xD FUN_002F9A20.

Battle page (states 5, 6, 7; FACT: FUN_002F93F0):

- 0x11B: text 8 = 0xF2B / 0xF2C (name of the icon under the cursor), icons = choice object 0xB. Help line 0xF2D / 0xF2E in state 5, else 0x32E.
- 0x11C: text 7 = course name in Latin letters (FUN_00319F10(record +0x48)), for kind 7 course 0x14; text 8 = direction FUN_00319EE0(goal s16 +0x2E >= start s16 +0x2C), for kind 7 message 0x371 (colour bank 3).
  Text 4 = target: kinds 7, 5, 2 the word +0x18 as a time; kind 6 the sum of the points of the course gates (table 0x3C7070, 0x24 per entry, index = word +0x18); kind 1 the word +0x20 as a number; others none.
- Line of the car at the top right: FUN_00222AF0(`scr+0x3DC`, 1, 0x30E), the same line as on HOME.
- 0x120 HELP: text 0x12 = 0xF32 with the name of the kind (FUN_00319D00(kind)), text 0x13 = `scr+0x208`. Question of state 6: inst 7, 0x343, cursor starts on 1 - `scr+0x1F1`.
- 3D: object 2 of the environment set to 4, 3 to 1, 4 to 0, 1 = the car setup (FUN_0020F230), 5 to 0 (start of the turntable) when it is loaded.
- Packages (FACT: table of the instances at 0x3C3BE0, 12 bytes each, TOC first): 0x117 = 19449 backdrop, 0x118 = 19450 panel, 0x119 = 19451 logos, 0x11A = 19456, 0x11B = 19452, 0x11C = 19453,
  0x11D = 19458, 0x11E = 19454, 0x11F = 19455, 0x120 = 19457, 0x121 = 19459, 0x122 = 19460, 0x25 = 19425, 0x26 = 19426, 0x27 = 19484, 0xF1..0xF7 = 19429..19435, 0x21 = 19715.
  SPONSOR INFO already draws 19449 and 19451.
- SEEN: the backdrop 19449 stands at the end of its entry (dots) behind all pages; its entry plays again with that of the list after every result page, also for 0xB. The help line is there from the
  first label of the entry. Texts of the result pages are centred in their box, 22 lines apart. The light of YES / NO in 0x122 = parts 6, 7 (group 2); the loop 0x14F of SUCCESS runs from the first label.

## Kinds of the race (FACT: FUN_002711F0, FUN_001B3E40, FUN_001B1900, race type byte 3)

- Only the kinds 0, 3 and 4 have the rival's car; 1, 2, 5, 6, 7 are driven alone, no ghost. Sponsors 0..39 use the kinds 0, 2, 3, 4, 5, 6, 7 (none has kind 1).
- 5 TAC: goal, SP 12000 with wall damage x1.5, time limit = word +0x18; panel 19200.
- 6 CAT: goal and caps, no time limit; word +0x18 = row of 0x3C7070 (0x24 bytes: number, points of up to 8 caps). When a cap is left with fewer points than its mark the race is lost, else the count of good caps in a row starts again
  and the next mark is shown; panel 19196 = NEXT CAP CLEAR POINT (parts 0..5, frames from 3) and REST THE CAP (7, 8, frames from 14) (FUN_001F2880). The battle page shows the sum of the marks with "pts".
- SEEN: the words of the countdown are SPONSOR / TEST / READY (frames 25, 26, 22 of 19191).
- SEEN: the battle page uses camera preset B and room 4; the car turns from the moment it is loaded; parts 4, 5 of 19452 = gold tiles.
