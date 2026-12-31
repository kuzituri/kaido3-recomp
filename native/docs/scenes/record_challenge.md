# RECORD CHALLENGE (mode select, icon 1): screen 0x1E

CODE = read in the game's code, SEEN = seen in PCSX2_ref. Ported: the menu, the sub menu ATTACK PREPARATION / RANKING, OPTION, EXIT, the confirmation of TIME ATTACK with its notice, CAR CATEGORY, the choice of the car, course and ghost
(`record_state.cpp`, `record_art.cpp`, `record_scene.cpp`); everything else gives the "blocked" sound.

## 1. Object and states (CODE)

Constructor FUN_002CDD70, vtable 0x3E2910: packages FUN_002CBFF0 (list of instances 0x3C5990), animation in FUN_002CADE0, out FUN_002C9F90, state change FUN_002C6750,
input FUN_002C6340 (OK FUN_002C5C40, CANCEL FUN_002C5B80 by the table 0x3DB5F0), drawing by the table 0x3DB750.

| state | page | draw |
|---|---|---|
| 0 | menu: TIME ATTACK, CA ATTACK, GYMKHANA ATTACK, CUSTOM FACTORY, RECORD POINT EXCHANGE, OPTION, EXIT (`+0x1E9`) | FUN_002C9D90 |
| 1 / 2 | question "leave" (msg 0xA3A) / question "save" (msg 0xA01), cursor `+0x2FC` (0 = YES) | FUN_002C9D90 |
| 3 | sub menu ATTACK PREPARATION / RANKING (`+0x1EA`) | FUN_002C9B70 |
| 4 / 5 / 6 | RANKING of TA / CA / GYMKHANA | FUN_002C8090 / 78E0 / 6D10 |
| 7 / 10 | CONFIRMATION of TA and CA / of GYMKHANA: GO ATTACK, COURSE / GHOST, car (`+0x1EB`) | FUN_002C9380 / 8CA0 |
| 8 / 11 | category of the car (`+0x1ED`), OK goes to screen 0x1C | FUN_002C8AF0 |
| 9 / 12 | notice: no car chosen | as 7 / 10 |
| 14, 15 | sub menu and notice of CUSTOM FACTORY (screen 0x1F, at most 30 cars: s16 `sys+0xD56C`) | FUN_002C67D0 |
| 16, 17 | sub menu and notice of RECORD POINT EXCHANGE (screen 0x20) | FUN_002C6A70 |

OK of the menu: 0..2 state 3, 3 state 14, 4 state 16, 5 screen 0x16 (OPTION), 6 state 1. Question 1: YES goes to state 2, NO back. Question 2: YES writes the save (screen 1), NO goes to
the mode select (0xF). GO ATTACK: without a car (`+0x1F8` = 0) the notice, else the race (screen 0x34), prepared by FUN_003196A0 (compound of the tyres by course and weather) and FUN_002CD0A0.
The second item of a confirmation is COURSE / GHOST (screen 0x1D: course, start position with weather and time, ghost; SEEN rc4), the third the car (state 8 / 11: category, then screen 0x1C).
From another screen the object starts in state 7 / 10 (from 0x23, 0x1C and 0x1D), in state 3 after a race (course, category and car are kept, the ghost is NOT INDICATION again; CODE, SEEN rgv), 14 (0x1F), 16 (0x20) or on OPTION (0x16) and EXIT (1).

RP = s16 `sys+0xEC68`, drawn with msg 0x326. A hidden sequence of buttons (table 0x3C6B78) adds 999, to at most 999.

## 2. Packages, sequences, texts of the states 0 to 3 (CODE)

Instance 0x2E = 19308 (backdrop, title, RP), 0x2F = 19309 (menu), 0x30 = 19310 (sub menu), 7 = 19307 (question).
- Entering the screen: 19308 0xD in, 0xE loop. State 0: 19309 0xF in, 0x10 loop (group 3), 0x11 (group 1); highlight parts 0x1A + i; text part 0x17 = msg 0xA27 + item; help 0xA2E + item.
- State 3: 19310 0x12 in, 0x13; highlight parts 0x13 + i; texts 0 = msg 0xA35, 1 = msg 0x356; help 0xA36 + item of the menu, RANKING 0xA39. 19309 stays with its name plate and without
  the icons (parts 0x19, 0x1A, 0x1B off).
- RP: text 0x11 of 19308.

## 3. The other packages (CODE)

RANKING: 0x3B = 19326 with 0x3C = 19327 (TA) or 0x3D = 19485, lists 0x41 = 19487, 0x42 = 19489; sequences 0x15C to 0x166, 0x178, 0x190 to 0x192.
CONFIRMATION: 0x43 = 19491 (0x184 in, 0x185 and 0x18C loops), 0x44 = 19492 icons (0x186, 0x187), 0x45 = 19493 (0x188, 0x2C6), 0x46 = 19494 TA and CA (0x189, 0x2C7, 0x18B), 0x47 = 19495
GYMKHANA (0x18A, 0x2C8, 0x18B). State 8 / 11: 0x36 = 19316 (0x22, 0x23).

SEEN (rc1, rc2): save with 37 RP; confirmation page without a car and its notice.

Measured (rc3, both fields): menu, sub menu, both questions and the way back to the mode select 35.3 to 40 dB at rest. The song of the title goes on (GUESS). YES of the save question opens
the save screen of END GAME; it was not run from here. CANCEL in the menu puts the cursor on EXIT, in the first question on NO (CODE, SEEN).

## 4. State 7, the confirmation of TA and CA (FUN_002C9380, CODE)

Texts of 19494: names (blue) 2 msg 0xA3F, 4 0xA40, 6 0xA41, 8 0xA42, 10 0xA44, 12 0xA45, 14 0xA46, 19 0xA47; values 3 course FUN_00319F10, 5 start position FUN_00319EE0, 7 weather
FUN_00319E10 of FUN_0022A200(course, icon), 9 time FUN_00319E80 (7 and 9 msg 0x370 on the circuits, courses 11 to 18), 11 ghost 0x357 + `+0x1F2` (2 = NOT INDICATION), 20 0xA51 + `+0x2C0`
(MT / AT), 13 category 0x35A + `+0x1ED`, 15 / 16 / 18 maker, name and type of the car (FUN_0031A010 / A030 / A040 of the car number `+0x204`), 17 0x349 + drive of the car (FUN_00185C10 `+0x2F6`).
Without a car 0x371, 17 0x36F. BEST: 0 msg 0xA50 (CA 0xA43), 1 the record of the course (table `sys+0xD4C4`: FUN_00315280 TA, FUN_00315330 CA; empty: 99'59"999 or 0) with msg 0x3B7.
Text 11 of 19492: 0xA4D + item. Highlighted rows: COURSE / GHOST parts 0x33 to 0x37, car 0x38 to 0x3B. Icons: parts 0xE + i. RP: text 10 of 19491. Help 0xA48 + kind, 0xA4B, 0xA4C.
Notice without a car: msg 0xA55. The word TIME ATTACK at the top is part 9 of 19491, frame 0x10 (CA 9, GYMKHANA 0xE); title part 0 of 19493, frame 0 / 1 / 2.
A new visit from the menu starts with course 0, position 0, weather 0, day, no ghost, no car, category 0, AT / MT of `sys+0x21D40`.

The record of the course: `sys+0xD4C4` + 0x89AC + course * 0x630 + position * 0x318 + category * 0x108 (course 20: 0x11D3C, no course term), empty when u16 `+0x30` is 0; time FUN_003478F0:
list of penalties at `+0xD4`, their number `+0x28` in it, the time itself `+0x2C`; a time is minutes * 2 (bit 0 the sign), then thousandths * 64 + seconds.
Measured (rc2, rc5, both fields, at rest and with the notice): 41 to 52 dB. CANCEL of CAR CATEGORY brings the old category back (CODE FUN_002C6750). The way back from here to the menu was seen only in the
port.
SEEN rc5: CAR SELECT is category, maker, car, colour, question SHIFT ASSIST (much like the NEW CAR DEALER), then the confirmation with the cursor on CAR SELECT.
SEEN rc4: COURSE / GHOST is course with map and preview, then position, weather and time as in TEST RUN, then GHOST with three icons, the middle one pale without a ghost.

## 5. Screen 0x1C, the choice of the car (CODE; ported for NORMAL CAR and PLAYER'S CAR)

Constructor FUN_003443A0, vtable 0x3E2F40: packages FUN_00346E90 (list 0x3C5910), animation FUN_00346260, input FUN_00347290, out FUN_00346020 / FUN_00345E60. Category at `+0x1E9`.

| state | page |
|---|---|
| 0 | makers (NORMAL CAR only): sequences 0x24 in, 0x3B2 loop, 0x25 title; logo and row as in the NEW CAR DEALER (dealers.md) |
| 1 | cars of the maker, as state 1 of the dealer |
| 2 | PLAYER'S CAR: the owned cars |
| 3 | CUSTOMIZED CAR: the cars of CUSTOM FACTORY (s16 `sys+0xD56C`) |
| 4 | colours, as state 2 of the dealer |
| 5 | question SHIFT ASSIST (msg 0x343); NO only if the car database has +0x1A0 <= 0, else its text has alpha 0.3 and the cursor is on YES (SEEN rc6) |

Word at the top: part 0xD of the maker's package, frame 0x13 / 0xD / 0x11 (TA / CA / GYMKHANA by the kind at `+0x1E9` of this object, GUESS), part 4 of the car page's, frame 0xB / 4 / 9.
SEEN rc5: after the question the confirmation comes back with the cursor on CAR SELECT.
Cars: set `sys+0xD4C4` (264 bits), makers = those with a car in it. The question opens on YES if `sys+0x21D40` is set. Maker 17 has no colours. Help 0x3BE makers, 0x3BF cars, 0x3CD colours.
Packages: 19317 makers (word part 13, RP text 14), 19318 title, 19319 car pages (RP 2, header 3, word 4), 19320 R1 CAR LIST (sequence 0x333). The car mirrors room 4 at full weight (index 4 of 0x3CAAC0).
On the question over an owned car the game draws the help bar twice (its shadow is darker).
CANCEL on the first page leads back to CAR CATEGORY (SEEN rc6).
Port: `DayShop::open_record`, hosted by `GarageScene::start_record_cars`. Measured (rc5, rc6, both fields): 35.2 to 50 dB, one frame while the question opens 33.7. Not compared: the list of R1 (drawn
with the header of HOME, a guess), colours other than the first, other makers.

## 6. Screen 0x1D, course and ghost (CODE, SEEN rc4)

Constructor FUN_00340AD0, vtable 0x3E2F00: packages FUN_00343D50 (list 0x3C5950: 19311 to 19315, CA / replay pages 19379 to 19381), animation FUN_003430A0, input FUN_00344040, draw FUN_00343C60,
out FUN_00342D30 / FUN_00342A40. Kind `+0x1E9`, course icon `+0x1EA`, row of the options `+0x1F4`, night `+0x1F7`, ghosts `+0x1F9` (the pale icon).

| state | page | sequences |
|---|---|---|
| 0 | course | backdrop 0x18, 0x19, loop 0x1A; page 0x14 in, 0x15, arrows group 8 0x2B; map 0x1B, loop 0x1C; change of the course on part 0x13: 0x16 / 0x17. Word part 9, frame 0xC (TA) / 8 (CA) |
| 1 | start position, weather, time | 0x1D in, 0x1E, plate of the row (part 0x3B + row) 0x1F; icons groups 0x1C (2), 0x1D (4), 0x1E (2); weather icon part 0xD frame 0x19 rain / 0x1A snow, part 0xE 0x1C storm / 0x1B snowstorm; course name part 0x47 = frame of the course |
| 2 | ghost | 0x20 in, 0x21; icons group 0xF |
| 3, 4 | GYMKHANA: course and options | 0x66 to 0x70 |

The film behind is that of the course preview of TEST RUN (night film only where the course has one, FUN_0022A380).

Ported in `record_course.cpp` (hosted by `record_scene.cpp`). OK on the ghost page keeps the choice and goes back to the confirmation, CANCEL on the course page drops it. The icon of
the saved ghosts opens page 0x23 (15). Help of the ghost page: 0x3C7 load, 0x3C8 last run, 0x3C9 none.

Compared with rc4 (HAKONE, no change of a value): even rows 43 to 52 dB at rest and 35 or more in the fades. Odd rows: 2D parts 44 to 52 dB with native rows 2r, the film 51 dB with
native rows 2r + 1 (it has no field phase of its own). Single frames while a page changes are lower: 3340 26 dB, 5500 29 dB, because the film and the page are one or two labels apart.
Not compared: other courses, circuits, moves on the option page, the pale and the first ghost icon.

## 7. The race of TIME ATTACK (CODE, SEEN rc7, rc8, rc9)

GO ATTACK: state 0xD, race of mode 0 and kind 2 (FUN_002CD0A0) on the full course, no spectators, words ATTACK FOR TA STYLE. `GarageScene::start_record_race`, `Phase::kRecordRace`.

- Panel 19204 (row 11 of 0x3D6140, FUN_001F02B0): BEST TIME 25.., PLAYER'S TIME 32.., LOSS TIME 48.. (sign 69), HIT 55..57, names 59 maker, 60 type, 61 car, icon 67 = 36 + drive.
- Rules (flags 0x10000 and 0x20000 at the block +0x9C; FUN_001B1900, FUN_001B6EB0): a touch of a wall starts 60 ticks; the impulses of these ticks divided by the mass are summed; then
  HIT + 1 and LOSS TIME + 0.5 s x step, step 1 to 8 at 1, 5, 10, 15, 20, 30, 40 m/s. A hit still waiting at the goal counts there. The record is the sum of the sections and LOSS TIME.
- Pause menu: CONTINUE, BGM, SE, VIBRATION, RETIRE (no RETRY).
- Sections (flag 4, FUN_001B7F80; entries 1 to 8 of the goal list of the course): `CourseInfo::splits`, `BattleSpState::sections`; the time between two ticks as at the goal. For 60 ticks the
  panel shows "CHECK POINT n" (part 58: 21 picture 26 + n, 6 to 12 time, 13 to 20 difference in bank 1 slower / 2 faster / 0 equal; without a record only the time, parts 23 and 22 at x -64 and 84).
  Seen beside rc9: same layout and colour, and time + difference give the same record; the two runs differ, so no PSNR.

Compared with rc7 (HAKONE, daytime, before the start): 36.9 to 39.8 dB in both fields. **Not ported**: the ghost, the replay file.

**The car just before the race (CODE FUN_003196A0, called by FUN_002C5C40; SEEN in the memory of the game).** A NORMAL CAR gets other tyres than its own: part id 0x23F fine, 0x245 rain or storm, 0x24C snow
or snowstorm, 0x239 fog and always on the LONG COURSE; the brake pads 0x227 (not for maker 0x11); SPRING RATE at the rear (`+0x5D`) by the drive at DB+0x2F6: 0 -> 5, 1 or 2 -> -2, 4 -> 4; HAND BRAKE WORK
(`+0x66`) 2. Cars of maker 0x11 in the other categories get 0x241 / 0x247 / 0x24D / 0x23B and the two settings, no pads. Port: `game::fit_record_car`. With it the 140 values of the car that the physics uses equal
the ones in the memory of the game, and the first 80 frames of a race have the same speed to 0.0001 m/s.

## 8. Result of TIME ATTACK on a long course (CODE FUN_001E3130, FUN_001E1050, FUN_001EB450; SEEN rc8)

- Page kind 5, popup kind 3 (table 0x3D5BC0): RETRY, REPLAY, REPLAY SAVE, GHOST save, EXIT; after RETIRE only the first and the last can be chosen. `BattleResult::RecordInfo`, `BattleHud::draw_record_result`.
- 19216 backdrop and header: 6 title (lies over the shade of the popup), 7 kind of the car 0x35A.., 8 RP (0x6A8), 9 type, 10 maker, 11 car (font 19067, step 10).
- 19233: 76 to 79 conditions, 80 to 88 SECTION n, 89 TOTAL TIME, 90 LOSS TIME, 91 to 99 times, 100 hits, 101 total, 102 to 110 differences to the record, 111 loss, 112 total difference.
  Colours: slower than the record bank 3 with 0x3B6, faster bank 6 with 0x3B7, equal bank 0 with 0x3B8. Without a record the differences are dashes. TOTAL = sections + LOSS TIME.
- 19222 popup: sequences 0x3A / 0x3B, icons 0 to 4, plates 5 to 9, 24 label, 25 the password of 20 characters (FUN_001B0010, FUN_00386920), dashes after RETIRE.

Compared with rc8 (after RETIRE): page 47 to 48 dB, popup 39.4 dB. The page of a finished run was compared by eye (rcf: 302 hits, 12'31"424, RP +1; the port with the same input 309 hits, 12'40"741, RP +1). **Not ported**: saving the replay and the ghost.

**Circuits** (page kind 9, CODE FUN_001E24D0; SEEN xkr): the course is raced once, so there is one time. Package 19271 in place of 19233: 0x1A to 0x1D conditions, 0x1E TIME, 0x1F LOSS TIME, 0x20 TOTAL TIME,
0x23 time, 0x21 hits, 0x24 loss, 0x22 total, 0x25 difference to the record. Popup, RP and PASSWORD as above. Compared with HAKONE NANAMAGARI, 4"324 with one hit (start moved close to the goal by a changed
checkpoint word, `KAIDO_DEV_START` in the port): page 46 to 47 dB, popup 47 dB, the PASSWORD of the same numbers is the same. The small map of the race has its line and arrow on the circuits too (table 0x3C7350,
21 courses). A held throttle gives the same speed to 0.0001 m/s until the car touches the wall; from there the two runs differ.

## 9. RP and the new record of TIME ATTACK (CODE FUN_001B2C00, FUN_001B2570, FUN_00314D90, FUN_00316470)

- RP of a finished race (desc + 0xEB8; 0 after RETIRE): 1; +5 when the run is the new best (rank 0); + desc 0xF94 when the sum of the sections is below the target desc 0xF98 + 4 * direction;
  with no hit (desc 0xDC4 = 0) +15 on a long course, +5 on a circuit (11 to 18), +1 on course 19 / 20. desc 0xEBC adds up over the retries; on leaving it is added to the RP of the save
  (0xD4C4 + 0x17A4 = 0xEC68, s16, at most 999).
- The best list (0x108 bytes, copied to 0x4C9190 for the race and back on leaving): 10 nodes of {s16 next, s16 entry}; 0x28 first free node, 0x2C first used node, 0x30 count (s16);
  0x34 + 16 * entry: {u16 car, u8 weather, u8 time, u32 hits, sum of the sections, LOSS TIME}; 0xD4 13 words: the sections of the best run, 0xFC their number, 0x100 LOSS TIME, 0x104 hits.
  Order: by sections + LOSS TIME, a new run goes after an equal one. With 10 entries the last one is dropped first. The sections are only replaced for rank 0.
- Bonus and targets: BUILD.TOC 3138, 24 bytes a course: {price, RP, TIME ATTACK target of both directions, CA ATTACK target of both directions}; the times in 1/60 s.

Ported in `game/record_times.cpp`; the save is changed in memory only, when the result page is left. Run in the port: third place, RP 37 to 38. A new best run and a full list have not been run.

## 10. PASSWORD (CODE FUN_001B0010, FUN_00386920)

12 bytes: kind of the race, time, course, direction, weather, sum of the sections, car, category, LOSS TIME / 500 ms, then a checksum in the last two bytes; a block cipher of three words with 64 rounds;
5 bits a character from "2 to 9, A to Z without I and O". `game::record_password`. The letters are spread over the box (kind 0x18) with the same gap between them.
With the numbers of rcf the port gives the same 20 characters; the bar is 52.6 dB. Desc 0xDCC (21 bits of the first word) was 0 there and is taken as 0.

## 11. Courses that can be chosen (CODE FUN_00315870, SEEN rcl)

A mask of the courses at save + 0xD4E8 (0xD4C4 + 0x24; the nine words before it are the cars). At the start the courses whose price in BUILD.TOC 3138 is 0 are open (0 to 9);
LONG COURSE and the circuits are bought with RP in RECORD POINT EXCHANGE. Not the mask of GO PASS (0x49C4). With the reference save the page goes round HAKONE to ASO, 10 courses.

## 12. REPLAY SAVE of TIME ATTACK
- Same pages as the save of a battle (replay.md, "Saving"), with backdrop 19216 (title and RP, no car and no bar) and the information panel 19276 (sequences 0x46 in, 0x47 out; part 40 hidden, 43 shown, badges 18 and 19). Title part 41 = 0x69F + 0x3A3 ("RECORD CHALLENGE TA"), part 12 = TOTAL TIME, part 13 = the time with the losses.
- Race block of the file: 8 / 0xA = the resolved entries (downhill 9 and 0; uphill 0 and 9 is from the course table, not seen), result + 4.. = the time of each section, + 0x2C = their number, + 0x30 = loss time, + 0x34 and + 0x88 = hits, + 0x78, 0x7C, 0x80, 0x8C = 0; 0xEB8 = RP won, 0xED0 = 2, 0xED1 = 2, 0xEE4 = 0, 0xEE5 = 4, 0xEE8 = 1, 0xF8C = car category, 0xF8D = 2 (seen without a ghost), 0xF90.. = the six words of the course in BUILD.TOC 3138.
- Checked on HAKONE downhill against the record the original holds in memory on the save page: only the values that depend on the run and the date differ. Neither file was loaded in the other program.
- Pictures: confirm page 46.0 / 45.0 dB, list page 46.5 / 47.2 dB without the digits of the time (the two runs have different times), 34.3 / 34.5 dB with them. Page changes not measured.
- The files are those of the set RTA (RCQ is CONQUEST, RCA is CA): list, folder name and the title of icon.sys (table 0x3C78A0: 1 CQ, 2 TA, 3 CA, 4 RT, ghosts 5 TA and 6 CA; names 0x3C78E0 + 0x20 each: SYS, RCQ, RTA, RCA, REC, T, C).

## 13. GHOST SAVE of TIME ATTACK
- The file is the replay file, byte for byte (SEEN rgt: only the second and minute differ from the replay of the same run).
- Folder: BISLPM-66022-T (CA: C) + three letters 'A' + course, 'A' + direction, 'A' + weather (FUN_00229BE0; HAKONE downhill, fine = TBAA) + number. Every such race has a list of its own with 20 places. Title 5 / 6 of 0x3C78A0.
- Pages as REPLAY SAVE; title picture 25, name 0x3E6 in the texts, rows 0x380 + DATA + number, popup text 0x380 + 0x39C.
- Compared with rgt, rgu: saved page 49.8 / 50.4 dB; list page 34.3 dB in one field with the digits of the time, which differ; popup by eye (password and times differ). The ghost of a race at night is in the same list as by day (CODE).

## 14. Racing against a ghost
- JUST BEFORE DATA (icon 1 of the ghost page): the last finished run of the session, as a second car on our start place, driven by the controls of its replay (`BattleSetup::ghost_steps`). It touches nothing and is drawn as the ghost of a rival.
- It can be chosen for the same course, direction, weather and time of day as the last race only (FUN_002CC0A0).
- Guesses: after RETIRE the run before stays the last one; RETRY takes the newest run; no ghost in the REPLAY of the race.
- Checked with rgv (HAKONE; inputs timed so that the accelerator goes down in the same step of both runs): distance of the two cars 0.94 / 2.64 m at 2.75 / 4.75 s, PCSX2_ref 0.95 / 2.63 m. The ghost repeats the run it was recorded from exactly.
- Pictures: before GO 36.2 / 36.4 dB; driving 18 to 31 dB (**below 35, not accepted**): the press of the accelerator cannot be put on the very same frame, the views are up to one frame of travel apart; by eye the same.
- With a ghost the race block has two cars and 0xF8D = 1 (the row of the ghost page). The replay file of such a race is written here with one car and 0xF8D = 2: what the original writes is not known.

## 15. The saved ghosts, LOAD GHOST DATA (screen 0x23 from the ghost page; SEEN rgl, rgy, rgc)

The pages of REPLAY THEATER (`replay_theater_state.h`, `open_ghosts`) without its menu: check of the card, list, question (opens on NO), loading, done. Differences:
- backdrop 19491 with RP as on the confirmation; title picture 24; name 0x435 in the texts, 0x380 in the list; the race panel is that of RECORD CHALLENGE TA (19668).
- Only the files of the chosen course, direction and weather are listed (their name, 13).
- OK after the loading goes to the confirmation with LOAD GHOST DATA; CANCEL in the list goes back to the ghost page, whose icons take the cursor about 60 frames later (the backdrop comes in again).
- The page closes while the picture fades out. The confirmation fades in after every other screen (20 frames).
- Guesses: no ghost of this course (text 0x43C, OK goes back to the ghost page) and a damaged file were not seen in PCSX2_ref.

Compared (HAKONE, one ghost): check, list, question, loading, done 41 to 52 dB in both fields, the confirmation after it 43 dB or more. The ghost page after CANCEL while the film
comes in: the film starts some frames earlier or later from run to run; with `--film-delay -5` for this capture 36 to 52 dB (field 1 against rows 2r + 1). The race against a loaded ghost was run in the port only (same code as 14).

## 16. RECORD POINT EXCHANGE (sub menu states 16, 17; screen 0x20; SEEN xec, xer, xeb)

Sub menu: 19310 as in state 3 with msg 0xA56 EXCHANGE CAR, 0xA57 EXCHANGE COURSE, help 0xA58 + item. Nothing left to exchange: notice 0xA5A (cars), 0xA5B (courses).
Screen 0x20: constructor FUN_00353520, vtable 0x3E3000, drawing FUN_00353B00 (courses) and FUN_00354120 (cars), animation FUN_00354960, OK FUN_00355660, CANCEL FUN_00355290.

| state | page | parts |
|---|---|---|
| 0 | cars: maker | 0x37 = 19317 (0x24 in, 0x3B2), 0xC, 0xD |
| 1 | cars: model | 0x39 = 19319, 0xE, 0xA, price 0x4E = 19554 |
| 2, 3, 4 | cars: question 0xA5C, added 0xA5D, RP missing 0xA60 | instances 7, 6, 6 |
| 5 | courses | 0x31, 0x32, 0x33 = 19311 to 19313 as on screen 0x1D, word part 9 frame 10; price 0x4D = 19553: text 0 msg 0xA79 (bank 3), text 1 msg 0x3FD (0, price, 4) |
| 6, 7, 8 | courses: question 0xA5E, added 0xA5F, RP missing 0xA60 | 7, 6, 6 |

- Courses: bits 0 to 18 that are not in the mask save + 0xD4E8; price = word 0 of BUILD.TOC 3138. Cars: those with a price >= 0 in the table `*0x500440 + 0x9C` (s32 a car, 0x108 cars) and not in
  save + 0xD4C4 (9 words). The table is BUILD.TOC 3137 (0 = offered from the start).
- The question opens on YES, up and down go round. YES with too few RP: notice, then the page again. After "added" the picture goes black, RP and mask change, and the next course that is left is shown;
  with none left the screen closes.
- CANCEL on a question only moves to NO (FUN_00355290), on a notice it acts as OK.
- Cars (SEEN xeh, xei): no title MAKER SELECT, no arrows with 7 makers or fewer, the backdrop of the makers comes in every time; no choice of the colour; environment 3 (the shops), not 4 as in the choice
  of the car. After "added" the picture goes black (the notice stays): the maker's next car, else the makers that are left, else the menu. The frame of the maker stays lit while the page leaves.
- Back in the sub menu the backdrop is in place from the first picture, only the two names come in.
- Ported: courses `Course::open_exchange`, cars `DayShop::open_exchange`, in memory only. Not seen: the last course or car, the notices "all added", RP missing for a car, makers after a car that was
  not the first maker's (guess: the cursor starts at the first one).
- Measured, cars (xeh, xei): makers 40 to 48 dB, car 37 to 39, question and notice 36 to 48; 23 to 34 dB while a window opens or closes (fields of a moving window) and one frame while the ring starts 29.4.
- Compared (both fields): sub menu 35.1 to 52 dB, the left part (names, price, questions, notices) 44 to 54 dB. The film starts later than on the page of
  TIME ATTACK (`film_wait` 41, FIT) and has no field phase of its own (field 1 against rows 2r + 1). With `--film-delay 6` for this capture (xec) whole frames have 35 to 53 dB; 26 to 34 dB is left in
  single frames while a window opens or closes (3826, 3828, 4412 to 4422, 4426, 4428; the two at 3270 and 3280 34.6 and 34.9), because window and film are one or two labels apart. Measured again (xe1, every second frame of both windows) with the film one label earlier or later for each frame: 36.4 to 52.9 dB in both fields, so the windows are right and only the phase of the film differs, which changes from run to run in PCSX2_ref too. Change of the sub menu after the exit 34.7 and 35.2 dB at best in one frame (6700).
- Correction to section 14 (driving with a ghost, 18 - 31 dB): the cause was one missing step before GO (race_driving_stage2.md, "Steps before GO"). and one last bit in the held car (same
  file, "Held car"). The ghost near the camera was left
  out (it is only cut at the near plane) and its shadow was half through (it is drawn on every row). Now 35 - 42 dB in 91 of 95 frames of the first 24 s. Below: 11000 (31.4, a banner
  over the road one row off), 11780 (34.5, the sliding turn arrows), 11960 (34.9), 12080 (34.8, LOSS TIME one step behind for a frame).

## 17. CA ATTACK

Second entry of the menu. SEEN = one run in PCSX2_ref (HAKONE downhill, fine, full throttle, no points); CODE = read only.

- **Menu**: the pages of TIME ATTACK with the word CA ATTACK (19313 frame 8, 19317 0xD, 19319 4, 19491 9) and the title 19493 frame 1. BEST CA POINT is message 0xA43, the value 0x3FD ("0pts" without a record). SEEN.
- **Records** (CODE FUN_00315330, FUN_00316070): save 0xEC70 + course * 0x600 + direction * 0x300 + category * 0x100. Same layout as the time lists, with points for the times of the sections and the time of the goal as the last word of an entry; no LOSS TIME and hits. Most points first, a new run goes after equal ones (FUN_003163B0).
- **Best cap ever**: save 0xEC6C. Every cap that is passed with more points than it becomes the new one and counts (FUN_001B7250), without the bonus of a row.
- **RP** (CODE FUN_001B2C00): 1, +2 for each new best cap, +5 for the first place, the points of the target row when the total reaches the CA target (words 4 and 5 of the row in TOC 3138), and the bonus for no contact as in TIME ATTACK. SEEN: +6 for a first run without points.
- **Sections**: at the check points of TIME ATTACK; the value is the total so far minus the sections before (FUN_001B75D0).
- **Contacts** cost no time. They are counted for the PASSWORD.
- **PASSWORD** (FUN_001B0010): bits 0-1 of the first word are 1, bits 11-31 the points (GUESS: 0 in the run that was seen), the third word holds the contacts in place of LOSS TIME. SEEN: the port gives the same 20 characters for the same run.
- **HUD** package 19203 (FUN_001F0F80): TOTAL POINT part 43, BEST POINT part 23, REST THE CAP 36/37, the clock from part 26, the panel of a check point part 44 (0xD the number, 5..0 the points, 11..6 the difference, 12 its sign).
- **Result page** package 19232 (FUN_001E2D70): 0x4A..0x4D conditions, 0x4E.. SECTION n, 0x59.. points, 0x62.. differences, 0x6B TOTAL TIME, 0x6C and 0x6D TOTAL CA POINT. More than the record is written in bank 6, less in bank 3 (FUN_001E0EB0).

Compared: confirmation 49.7 dB or more, driving mostly 35 to 42 dB over the whole 7'07"441 (two frames under banners 19 and 24), result page 46.4 dB or more, popup 33.8 to 34.3 (the blinking icon in another phase). Not compared: a run with points, the panel of a check point with a record, ghosts, RETIRE.

**Circuits** (page FUN_001E2230): package 19270 in place of 19232: 0x14..0x17 conditions, 0x18 and 0x1B TOTAL TIME, 0x19, 0x1A and 0x1C TOTAL CA POINT. SEEN cam (HAKONE NANAMAGARI, start moved close to the
goal in both): 35.2 to 36.1 dB, with other digits in the time (5"041 there). Open: after the same first 0.8 s (36 to 39 dB) the car drifts sideways a little in one of the two; speed, gear and clock stay equal until 3"3,
then only the car of the original touches the wall. The long course has no such difference in 7 minutes. Not known whether the changed start or the course is the cause.
