# Replay of a race

Marks: **SEEN** = seen in PCSX2_ref, **CODE** = read from the game, **GUESS** = not checked.

## Playback
- The item REPLAY of the popup after a race loads the same race again and feeds the recorded controls to the physics (**CODE**). The port records
  the `CarInput` of every step in memory; the race itself has no random numbers, so the drive comes out the same.
- Shown: the countdown words and digits, no other HUD, no banner at the end, no spectators (**SEEN** rp2, rp5). After the last fade the popup
  comes back with the cursor on REPLAY; the result is applied only when the race is left.
- TRIANGLE goes roadside -> driver's seat (with the mirror) -> behind the car -> roadside (**SEEN** rp5).
- START menu: CONTINUE, AGAIN, BGM VOLUME, SE VOLUME, VIBRATION, END REPLAY (package 19244, rows from table 0x3D5F80, one row type list per mode).
  The same package with RETRY and RETIRE is the menu of a PRACTICE race (**SEEN** rk9). The text AGAIN is message 983 of file 19076.

## Roadside cameras (FUN_00136DB0, FUN_001369E0, FUN_00134250, FUN_00135380; `game/replay_camera`)
- File of a course: `*(s32*)(0x394FB0 + course * 8 + direction * 4)`. File 0xC66: cameras of the line-up (210 frames), the start (180) and the
  goal (180), four of each. File 0xC56: curves of the camera shake.
- Layout: {parts, cameras, keys, 0}; part 0x14 bytes {road point from, to, -, -, first of two cameras}; camera 400 bytes = 50 channels
  {type, value or index of the first key}; key 24 bytes {time, value before, value after, slope before, slope after, type}.
  Key types: 0 hold, 1 line, 2 cubic Hermite, 3 last. The time of a curve runs from 0 to the time of its last key.
- Channels: 0x08 roll (degrees), 0x10 focal length in mm (fx = 640 * 50 / f), eye from 0x18, target from 0x78 (all places * 10):
  +0x00 fixed place, +0x18 offset from the car with weight +0x30, +0x38 offset from the road with weight +0x50 at road point +0x58. An offset
  (x, y, z) means z ahead, y up, -x across. The car is that of the frame before.
- Time: along the road (place in the part / number of its points), for the three fixed ones the frames. In direction 0 the fixed cameras are turned
  half a turn about the start or goal point.
- Which camera: race counter % 3 = 0 the first of every part, 1 the second, 2 a random one of the two. Line-up random; start and goal random among
  those allowed by the table 0x3D1B60 (38 rows of 0x54 bytes: course, direction, a mask per start entry, a mask per goal entry).
- Shake: channel 0x160, weaker with a long focal length, added to the target.
- The line-up and start cameras run two frames ahead of the countdown (**SEEN** rp2, rp6).
- The goal camera is used after a solo race (**SEEN** rk7). After a battle that ends on SP the roadside camera stays (**SEEN** rp6). A battle that ends
  at the goal line: **GUESS**, as on SP.

## Checked against PCSX2_ref
- Eye of the cameras against a memory trace (HAKONE, rival 1): at most 0.023 m off.
- PRACTICE, HAKONE P7 to P6 (rk7, rk8): 25 - 43 dB, most frames 35 dB or more.
- Battle, HAKONE, rival 1 (rp2, rp6): with the throttle pressed in the same frame of the countdown the car stays at the place of the memory trace to 0.0000 m for
  15 s; 35 - 42 dB from the line-up to 17 s after GO. Below: 7200 odd rows 30.0, 7280 34.7 (tyre smoke, random), 7600 30.5, and from 8100 on 21 - 23.
- Open: those frames; the channels 0x130 and 0x138 are not read.

## File (`formats/replay_file`)
Folder and file `BISLPM-66022-RCQ.00` to `.19`, with `icon.00` and `icon.sys` like the system save (FORMATS.md 8b). Offsets below count from the payload.
- Preview 0xFB0 bytes, u32 number of records, 512 records of 0x84 bytes, at 0x117C0 the choice of the roadside cameras (two words of bits, line-up,
  start, goal), zeros up to 0x117E0.
- Record {channel, values, run lengths}: channels 0 throttle, 1 brake, 2 handbrake, 3 steering (0x80 = straight), 4 who drives (0 pad, 1 steering
  controller, 2 the computer after the end): 64 values at +4, 64 lengths at +0x44. Channel 5 buttons: 42 u16 at +4, 42 lengths at +0x58. The first
  six records belong to the channels 0 to 5; a full one is followed by a new record at the end of the list; unused: channel -1.
- One value per frame from the first frame of the line-up to 90 frames after the end. The frame in which the race ends is still ours.
- Preview: 0x04 course, direction, weather, night; 0x08 start and goal entry; 0x0C open CA areas; cars from 0x20, 0x6B0 bytes each (car record,
  then the parts of its entry in TOC 2870 that the race uses, wheels from TOC 2869; +0x6A0 1 own / 2 rival, +0x6A4 automatic gearbox, +0x6A8 s16 torque lost by the worn
  engine in percent (FUN_00172D40; the wear itself, record+0xC8, is not in the file), +0x6AA s16 the same for spec+0x608, always 0); 0xD80 number of
  cars; 0xD90 time; 0xDC8 and 0xE5C SP at the end; 0xE08 mean speed; 0xE10 top speed; 0xE1C km; 0xEC0 frames up to the end; 0xEC8 finished, won;
  0xECC difference in power; 0xED0 kind; 0xED4 time limit; 0xED8 points to reach; 0xEDC date; 0xEE2 nickname; 0xEE4 2 battle / 4 practice; 0xEE8 day;
  0xEEC CP; 0xEF0 rival, 0xEF4 ability, 0xEF8 mark, 0xEFC speed factor; 0xF3C SP at the start (an SP battle ends at GO without it).
- The record of a rival's car has the tyres for the weather of the race.
- Checked with the same PRACTICE race saved by the original: controls of all 1391 frames, both icon files equal. Different: mean speed (68.7 for
  68.3 km/h), distance (0.27 m), the word 0x3F8 (1.0, meaning OPEN), the date and the random cameras.
- Played to the end in REPLAY THEATER of PCSX2_ref: PRACTICE, SP battle, TA battle. Not tried: CA, FL and LF battles.
- 0xDC4 and 0xE18 (a count, OPEN) are left 0.

## Saving (`scenes/replay_save`)
- Check (30 frames), list (package 19274, details 19275), question with the cursor on NO, writing, result; the panel is package 19669. NO goes back
  to the list, CANCEL in the list and OK after the result to the popup. Messages: replay_save.cpp.
- A used place: its folder is copied to `mc0_backup` first; without the copy nothing is written.
- Against PCSX2_ref (sv1, sv3, sv4): 35 - 51 dB; two frames in the middle of a motion 31 and 33 dB. Not compared: overwriting, more than ten
  replays, damaged files, the failure messages.

## REPLAY THEATER (screen 0x23, `scenes/replay_theater_*`)
- Packages: 19664 backdrop and title, 19665 menu, 19666 list, 19667 details CONQUEST, 19668 details RECORD CHALLENGE, 19669 panel (title picture 22).
  Sequences (bank 19297): 0x39E backdrop loop, 0x2ED backdrop in, 0x2EE / 0x2EF title out / in, 0x2F0 / 0x2F1 menu, 0x2F2 / 0x2F3 list, 0x2F4 / 0x2F5
  scrolling, 0x2F6 / 0x2F7 and 0x2F8 / 0x2F9 details. Messages: replay_theater_art.cpp.
- Files: CONQUEST RCQ, RECORD CHALLENGE TA RTA, CA RCA (byte 0xEE4 = 0, one car). RECORD TOUR: file name not known, always "no data".
- TOTAL TIME of RECORD CHALLENGE = word 0xD90 + the penalties at 0xDC0.
- The steering byte is the byte of the pad itself (FUN_001BB250); playback goes through FUN_001BD620.
- END REPLAY: the menu closes (sequence 0x20), the picture stays 70 frames, fades in 20; then the menu of the theater again. At the end the replay
  starts anew.
- Against PCSX2_ref (th7 - th10): menu, list, question, loading, result 35 - 50 dB; replay of PRACTICE 39 - 45 dB. Single frames below 35 dB: the
  last text of the check panel (29, one field), press of CANCEL in the menu.
- Replays saved by the original: RTA.00 (tuned AE86, TIME ATTACK) equals PCSX2_ref in the bits of the speed in every sampled frame (every 20th) up to
  frame 8790 of the reference, 86 s after GO, many wall contacts included. RCQ.00 (battle, rival 1) equals it too: every 20th
  frame from 3700 to 7580, through the hard wall contact at 4958.
- OPEN: glow of our headlights in a replay (RTA.00, HEAD LIGHT grade 2 colour 2): PCSX2_ref shows a white cross with a wide halo.
- Not compared: more than ten replays, damaged files, a failed loading, RECORD CHALLENGE CA.

## Not ported
- (The game has no REPLAY SAVE after a category race: category_race.md 7.3.)
- Replays of GYMKHANA, of category races and of RECORD TOUR ("loading failed").

- Replay of a rival race, HAKONE at night, second half (after the cars collide): 23 - 26 dB (was 21 - 23) at 8100, 8300, 8600; the picture looks the same, the cars stand up to about 1 m
  further along because a last-bit difference grows with every contact (rival_drive.md 7.2). Before the collision 36 - 42 dB, except 7200 odd rows (30.0) and 7600 (30.5).

## RECORD TOUR (SEEN thx, a file saved by PCSX2_ref)

- Files REC.nn, shown under RECORD TOUR of REPLAY THEATER. The label TOTAL TIME is black there (blue for TIME ATTACK). The words of the countdown are RECORD / TOUR / READY. The replay starts again after its end.
- Played by the port the car has the speed of PCSX2_ref at all 99 points compared over the whole stage. Pictures: list 45 dB; roadside cameras 35 to 43 dB, and 25 to 34 dB where the camera turns fast past fences, grass and trees.
