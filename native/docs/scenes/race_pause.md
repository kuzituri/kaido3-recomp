# Race: menu of the START button, RETIRE, wrong way

Code: `game/race_pause.h` (state, input), `RaceHud::draw_pause` / `draw_wrong_way`, `GarageScene::tick_race`, `game/corner_arrows.h` (`WrongWay`).
Original: object `*0x4C97F0`, FUN_001EBBA0 .. FUN_001ED820; wrong way FUN_00171430 and FUN_001DAFB0.

## Menu
- START works from GO on, not during the countdown. The race makes the step of that tick, then it stands still (car, camera, needles, skid marks, rain).
- Package TOC 19243, motion bank 19077: sequence 0x1F opens (30), 0x20 closes (10), 0x21 / 0x24 last lit square of a volume row, 0x29 mark of
  the row (both 30, looping with length + 1). While it opens and closes: no texts, no mark, all squares white.
- Rows of a TEST RUN: CONTINUE, BGM VOLUME, SE VOLUME, VIBRATION, RETIRE. The cursor starts on CONTINUE and wraps. The square bar of a volume has the
  picture bank of its value; white squares cover what is not lit. The chosen one of ON / OFF is red (font bank 3).
- Buttons: OK only on CONTINUE and RETIRE. CANCEL closes and brings the old values back, START closes and keeps the new ones. A held LEFT / RIGHT acts
  again after 27 ticks, then every 7. LEFT and RIGHT both switch VIBRATION. Volumes are heard at once.
- Sounds: 9 open and START, 5 OK, 6 CANCEL, 7 move and change, 8 at the end of a volume.
- The race goes on in the tick in which the closing sequence starts.
- Values: system save +0x21D6C (BGM), +0x21D6D (SE), +0x21D64 (vibration, 32 bits); changed in memory only and handed to HOME.

## Sound
Car sounds stop, the race music waits and goes on where it stopped. The second word of the ambience table (`FUN_001E0C40`) is heard from its beginning while the
menu is open, the first one starts again afterwards. It goes on after RETIRE (heard in PCSX2_ref 40 frames later);
everything stops when the screen is black.

## RETIRE

Races against a rival and CATEGORY RACE (SEEN): the menu closes, the word RETIRE (19212, frames 6 and 7, sequence 0x1E) comes over the standing race,
fade after 67 frames, then the result page. Rival: YOU LOSE, BATTLE TIME = message 0x69B RETIRE; the battle counts as lost (stake paid), back to the
parking area. CATEGORY RACE: banner RETIRE, all prizes 0. Popup: CONTINUE; REPLAY and REPLAY SAVE at alpha 0.3, the cursor does not go there.
Native: `BattleResult::open_retired`, `BattleHud::draw_banner`. Compared with PCSX2_ref: CATEGORY RACE (CA) 36 to 52 dB with the word (37 dB), the race
page after it 36 to 40; rival race: page and popup 36 to 52 dB, the word not compared (another rival, so another picture).
PRACTICE (TIME ATTACK, SEEN): the same, TOTAL TIME = RETIRE; popup RETRY, dark REPLAY and REPLAY SAVE, EXIT, 36 to 42 dB (that the cursor skips the dark icons there is a GUESS). GYMKHANA: not looked at in the original.

TEST RUN:
Menu and dark layer vanish at once, the picture stays 67 ticks, fades out in 20, then TEST RUN opens with its cursor on TEST COURSE. PCSX2_ref is black
for 107 frames after LONG COURSE and 111 after TEST COURSE (loading); native waits only with `--load-waits on` (107). Course and HUD are unloaded.
The song of HOME starts 16 ticks after the first picture of TEST RUN.

## Wrong way
- Angle between the velocity of the body and the course line (nearest segment, in race direction). Wrong = faster than 4 km/h and more than 125 degrees
  (90 while the flag is set). A counter runs while this differs from the flag and stands still otherwise; at 30 the flag changes. Never on
  TEST COURSE and on the gymkhana.
- Sign REVERSE: TOC 19192, sequence 0x1C (alpha 1, 0.3, 1; period 41). Sound 3 in the second tick and every 40 ticks. No corner arrows meanwhile.
- Under the open menu neither the sign nor corner arrows are drawn. The sign starts anew, with its sound, when the race goes on; the flag stays.

## Compared with PCSX2_ref
- TEST COURSE, car at rest, 196 pictures: opening, all rows, held LEFT, limits, CANCEL, START, RETIRE until black: all at least 39.8 dB, rows of the open
  menu 45 dB. The tiles afterwards (their loading time taken out): 39 dB or better, except counts 6157 to 6159 at about 34 dB, where PCSX2_ref
  skips one frame while it loads.
- LONG COURSE: car position and speed equal after three pauses in a row; REVERSE appears in the same frame and keeps its phase for 260 frames, also after a
  pause in between.
  The picture as a whole has 28 to 35 dB there, with and without the menu: single pixels of trees, fences and wires. Counts 5553 to
  5556 of the reversing run show a petal close to the camera (race_courses.md 4.1).
- In the runs to LONG COURSE the even rows of PCSX2_ref belong to the `--field-phase-odd` capture and the odd rows to the normal one, also on the
  tiles after RETIRE; in the run to TEST COURSE it is the usual way round. Try both.
- Not compared: the menu of a real race (other rows), corner arrows under the menu (from the code), the pause ambience against a recording.
