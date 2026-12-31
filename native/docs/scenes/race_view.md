# View from the driver's seat, look-back button, mirror, lens drops (2026-12-24)

Rules and addresses only (SLPM_660.22). Checked against PCSX2_ref unless marked GUESS / FIT. Code: `src/game/driver_view.h`, `src/game/race_lens.h`,
`src/scenes/race_course.cpp` (`update_mirror`, `emit_mirror`, `emit_lens`), `src/scenes/race_hud.cpp`. Sound of the view: sound.md 4.

## 1. Buttons
Triangle changes between the camera behind the car and the seat. R3 held looks back from the seat, from both views; Triangle does nothing meanwhile.
Every change starts the filters of the new view again (FUN_00132B20). The car itself is not drawn from the seat.

## 2. Camera (FUN_001393B0, FUN_001391B0)
- Eye in the car frame: length / 10 behind the body origin, height / 2 up; target: length / 2 ahead at the same height (lengths in mm from the car data base).
- The view stays behind the car in a bend (it points where the car came from). A quaternion follows the car (0.95 old + 0.05 new per tick, not normalised); the angle is
  (1 - cos of the lag) * 2 towards the lagging direction, averaged over the last 30 ticks. SEEN 2026-12-31 (TIME ATTACK and VS BATTLE, traces of camera +0x430):
  native had it to the other side before.
- FUN_00137B00 lifts the camera behind the car when its eye goes below the plane of the road. Not in native; it did nothing in any capture.

## 3. Dials (sheet 19190)
Groups 5 shadows, 3 needles, 1 digits and hubs, 0 frame of the mirror; outside 6, 4, 2. There is a speedometer (needle part 22) besides tachometer and boost
meter. Part 9 (outside 18) is the warning lamp of the handbrake. A car without a turbo has no boost meter.

## 4. Mirror
- 256 x 64 at (192, 72), copied over the finished picture before the dials, left and right exchanged. Not shown while R3 is held.
- Draw distance, fog and background colour come from group 7 of the scene record (race_courses.md 3).
- It shows the course sections, gates and banners. It has no smoke, spray, lamp glows or headlights.
- FIT: focal length 122.943.

## 5. Drops on the lens (FUN_003835C0, FUN_003833F0, FUN_00382E40, FUN_00382BC0; rain and storm)
- 30 drops in rain, 50 in a storm. One missing drop comes back per tick, at a random place with radius 3 * (0.8 .. 1.4) pixels.
- The wind pushes a drop away from a point 600 pixels below the middle of the picture (above it when the car goes backwards) with speed / 20 km/h;
  gravity adds radius * 0.12. A resting drop starts to run above a push of 0.8, and rests again below a speed of 0.5. Resting drops fade at random after 60 ticks.
- Two drops that touch become one (radius = root of the sum of the squares, at most 8); each tick tests every second drop.
- Drawing (FUN_00382370, VU1 program 0x390590): a fan of 16 triangles that shows the picture turned over, from a copy of 64 x 64 pixels made
  before the drops. The program reads the copy as if it had 44.8 rows. The rim away from the direction of travel trails by 0.05 * speed.
- The places are random, so single drops never match PCSX2_ref.

## 6. Checks
Course 1, PSNR against PCSX2_ref: standing by day 30 to 31 dB; night 32 to 34 dB standing and 23 to 33 dB driving; rain 28 to 34 dB. Below 35 dB because of the edges of trees,
fences, wires and road lines, the random rain and drops, the star of the lamp glows and the light on the kerb in the mirror at night.
