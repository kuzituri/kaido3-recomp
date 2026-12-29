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
- Battle, HAKONE, rival 1 (rp2, rp6): 28 - 36 dB from the line-up to the start camera, 27 - 38 dB on the road up to 13.5 s after GO. Later frames cannot
  be compared: the two drives part when the car hits the wall.
- Open: the light of the other car on the road is too weak and has another shape; the channels 0x130 and 0x138 are not read.

## Not ported
- REPLAY SAVE (error cue).
