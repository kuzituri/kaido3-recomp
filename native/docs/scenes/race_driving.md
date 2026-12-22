# KAIDO3 race loop after GO: static study (FACT / GUESS, addresses are EE virtual addresses)

Method: Ghidra headless decompile of kaido3.elf (read-only) plus reads of RDRAM dumps
build/native_ref/trace_race/ram/rdram_v4589.bin and rdram_v4590.bin (after GO, no input, car still at start).
Oracle not run. Frame mapping V = F + 13.

## 1. What ends the countdown and releases the car

FACT (numbers from dumps):
- Race rule object 0xB84CF0 (returned by FUN_001B1880, pointer in 0x4C9700): +0x00 bit0 = race running,
  +0x1148 = global race frame counter (incremented once per frame by FUN_001B1900, which returns early unless
  race scene state byte 0xB6F9E0+0x704 == 6). Per-player record at +0x1008 + player*0xA0, with +0x100C = frames since GO.
  V4590: +0x1148 = 313, +0x100C = 103. V4589: 312 / 102. So +0x100C = counter - 210.
- The HUD countdown tick n (HUD mgr 0xB8FBB0 = *0x4C97F8, +0x398) and the rule counter started together,
  and the GO sound FUN_001D7510(2,0x60,0x3C) is at n = 210 (earlier agent, sonnet_cd/countdown.md).
  => GO = rule counter 210 (FACT numerically; the 210 = GO sound coincidence is the evidence).
- Race scene object 0xB6F9E0 state byte +0x704 = 6 (racing) at V4590. Scene state table 0x3954C0..0x395600:
  states 6, 4, 7, 0xB use update FUN_0013E090; state 2 enter FUN_0013FE50 (init physics/cars), state 4 enter
  FUN_0013F590 (physics reset), state 7 enter 0x140150, state 0xB enter 0x1400C0. FUN_00140300 builds the table.
- Driver object (size 0x15C0) at 0xB6ACE0: flags +0 = 0xB (valid|human|8), state byte +0x1510 = 6, player idx +0x1514.
- Input is produced by FUN_001BB250 (per driver per frame). Pad is read ONLY when the driver state is 8, 6 or 5:
  - human (flags&2): pad module FUN_001BDCF0(d+0xD0, &L, phys) fills L = {throttle, brake, steer, aux, buttons}
  - AI (flags&4): state 8 -> FUN_001C30F0 (hold: throttle 0, brake 1.0), state 6 -> FUN_001C3700 (race AI, line follower
    FUN_001C2AA0 / FUN_001C1200), state 5 -> FUN_001C4300 (launch/rev script).
  - any other driver state: input struct zeroed (FUN_001BD920 / FUN_001BB7A0).
  The values are quantised to pad bytes (throttle*255, brake*255, aux*255, steer/2*255+128) and decoded by FUN_001BD620
  into the 0x14-byte per-player input struct at *(0x4CA170 + idx*4) (slot 0 = 0xB85E90).
- Auto-brake hold: if throttle bits clear, speed < 3 km/h and phys+0x958 != 0, counter +0x326 reaches 60 then brake = 1.0.
  That is why the dump shows input [0, 1.0, 0, 0] and phys brake +0x134 = 1.0 at idle.

GUESS (not proven statically): the human driver is not in state {5,6,8} (or is in 8 / hold) during the countdown and goes to
state 6 when rule counter == 210. Driver-state transitions are event-queue driven (queue FUN_001B8DB0 push; FUN_001B9720 /
FUN_001B94A0 / FUN_001B9460 run entries; tables 0x3B2000..0x3B2300, 0x18-byte records). The writer of state +0x1510 sits at
0x1BC20C, which Ghidra does not recognise as a function, and the writer of +0x100C was not found by grep (only FUN_00132200
zeroes it at 0x1322D8). Next static step: Grep for stores to +0x1510 around 0x1BBC00..0x1BC400 and for readers of rule+0x1148
(FUN_001B1900 neighbours) comparing with 210 (li 0xD2).
Native shortcut that is safe whatever the mechanism: at rule frame 210 start feeding pad input and start the player clock.

## 2. Per-frame player-car chain after GO

FACT call chain:
FUN_0013E090 (scene update for states 6/4/7/0xB; per-car loop, slipstream factor +0x96C, toggle buttons at phys+0x18F0, light flags, replay injection)
 -> FUN_001708C0(phys, idx):
      1. FUN_001709A0(phys, *(0x4CA170+idx*4))   apply inputs
      2. Update = vtable(0x3E0570)+0x38 = FUN_0016CF00(phys, dt = 1/60 = 0x3C888889)
      3. FUN_00142CB0 copies, FUN_00171430 (derived HUD fields)
Same FUN_001708C0 is run 60 times per car at placement by FUN_0013EC20 (settle). That explains the 0.0024 rad start pitch/roll
and body y = 0.3655 vs wheel contact y values in the dump.

FUN_001709A0 input mapping (FACT):
- in[0] f32 -> vt+0x34 FUN_0016 (clamp 0..1) -> phys+0x12C throttle
- in[1] f32 -> vt+0x2C -> +0x134 brake
- in[2] f32 steer -1..1 -> vt+0x24 (analog, type byte +0x12 = 1/2: sin(x*maxAngle)/sin(maxAngle), maxAngle = spec+0x144)
  or vt+0x10 (type 0 digital: rate limited, spec+0x13C/0x140 rates)
- in[3] f32 -> vt+0x30 -> +0x138 (aux, 4th axis)
- u16 buttons at +0x10: 0x200 reverse throttle (vt+0x1C, L1; ramps phys+0x130), 0x1 / 0x2 shift up/down (FUN_00167C80 / FUN_00167C70) when MT (+0x8D9 == 0),
  0x2000 FUN_00167C60 when AT.
- Throttle/brake/handbrake ramps use spec+0x80 and spec+0x4F0 (vt+0x14, +0x18, +0x1C, +0x20).
- MT vs AT: phys+0x8D9 = (carRecord+0x6A4 != 0) (set in FUN_00170B60). The test run (MT, shift assist NO) needs +0x8D9 = 0 read from the dump (it is 0 at 0xB81A90+0x8D9).

Vehicle object layout, car 0 at 0xB81A90 (array at *(0x3F8520) + idx*0x1910, FUN_0016F9A0(idx)):
- FACT pose: rows of the car matrix at +0x10..; **position vec4 at +0x110** (0xB81BA0 = -210.649, 0.365484, 125.032, 1);
  matrix equals the render matrix 0x7DADC0. Rigid-body object ptr +0x158 (0x1EF3090 in dump; position at body+0x10, 0x1EF30A0 = -210.649, 0.3611, 125.032), collision ptr +0x15C (0xB723B0, vtable 0x3E06C0).
- FACT scalars: +0x40 speed m/s (FUN_0016FE10: x3.6 = km/h), +0x120 spec ptr (0xB82740 = copy of car DB data), +0x124 steer mode, +0x128 steer in,
  +0x12C throttle, +0x130 reverse throttle, +0x134 brake, +0x138 aux, +0x140 steer angle.
- FACT wheels: 4 x 0x170 bytes from +0x1B0 (FL, FR, RL, RR order assumed from loops: first 2 front); +0x274 brake torque, +0x2A4 wheel spin, +0x2B4/+0x2B8 slip, +0x2C4 load, +0x2D8 drive/brake torque limit, +0x2DC/+0x2E0 lateral/longitudinal force, +0x310 drive torque share.
- FACT drivetrain: +0x8A0 engine torque accum, +0x8B0/+0x8B4 engine angular speed, +0x8BC rpm (800.5 at idle in dump), +0x8C4 rpm/max, +0x8DC gear (-1 R, 0 N, 1..6), +0x8E8 clutch (1.0 at rest), +0x8EC shift timer, +0x910 total ratio, +0x920, +0x938 dt (1/60), +0x93C 60, +0x944 substep dt, +0x948 / param_1[0x252] = 10 substeps, [0x251] = 1/600, +0x950 drive layout (0: front-wheel drive, 1: rear (the code treats 1 as rear only), else 4WD; the dump has 4 = 4WD GUESS on the labels), +0x95A flag.
- Game-layer derived fields (FUN_00171430 every frame): +0x1810/+0x1818 world x/z, +0x187C heading deg, +0x1890/+0x1894 lateral road position 0..1, +0x18A8 distance, +0x18B0 speed km/h, +0x18C0.. course section/lane, +0x18F0 flags, +0x18F1 event bits (collision/off-road), +0x18F4/+0x18F8 AI target. HUD reads speed +0x18B0, gear +0x8DC, x/z +0x1810/+0x1818, heading +0x187C+90 (FUN_001DAFB0).

## 3. Physics map (Update FUN_0016CF00, vtable 0x3E0570 +0x38)

Order inside Update (FACT, from decompile): SetDt FUN_0016D240; FUN_0016CB70; FUN_0016C750; FUN_0016C5D0 (sort wheels by load, FUN_00167710 per wheel);
vt+0x50 FUN_0016C410 (traction control, spec+0xB4); **FUN_00167C90 gearbox/clutch/shifting (3291 B)**; vt+0x54 FUN_0016C200 (steering model, speed dependent limit);
FUN_0016BD20 (steer, toe, camber -> wheel axes); FUN_0016BB80 (per wheel lateral/drive forces); FUN_0016BB00; FUN_0016B8B0; FUN_0016B5D0; FUN_0016B3C0;
FUN_0016B070; FUN_0016ACB0 (suspension/contact via FUN_00157CD0, FUN_00158180 collision queries). Then 10 substeps of:
vt+0x4C FUN_00165DA0 (ABS), FUN_00165C90 (brake torque per wheel), FUN_00165650 (tyre slip + friction forces), integration, FUN_0016AF40, FUN_0016A190 (drivetrain/engine speed integration).
Then vt+0x44 FUN_0016AA50 (aero drag/downforce, spec+0x708..0x718, slipstream +0x96C), FUN_0016A810, FUN_0016CB70, FUN_0016C750, FUN_0016BD20,
FUN_00169670, FUN_001693F0, FUN_00169110, FUN_00168FF0, FUN_00168DF0 (rigid-body integration, FUN_0016F1B0/F220/F380), vt+0x40 FUN_0016CEE0.

Spec source (FACT): FUN_00172D40(phys+0xCB0, carRecord) copies from carRecord+0xD0.. (FUN_00360CD0(x)=x+0xD0, record = race+0x20+i*0x6B0, stride 0x6B0,
the record holds the tuned car DB data from FUN_00185C10(id) = *(0x3F8648+0xC) + (id&0xFFFF)*0x1C00 (TOC 2870) with tuning applied (FUN_00173630, FUN_00174ED0, 0x6A8/0x6AA wear/damage %
scale spec+0x28C and +0x208). Then FUN_00165140, FUN_001646D0 derive inertia, wheelbase, axle weights. Tables at 0x396AA0 (tyre/surface), 0x3966F0..0x3968E0 (tyre grade factors).

Concrete spec values in the dump (spec = 0xB82740, car TOC 2870 record id of the test run; FACT values, GUESS meanings):
- +0x00 908 (mass, kg), +0x04/+0x08/+0x0C = 2.4 / 1.47 / 1.51 (length, width/track, height-ish)
- engine: max rpm +0x4F8 = 12800, redline +0x500 = 10500, idle fraction +0x65C = 0.0625 (= 800 rpm, matches the dump rpm 800.5), +0x504 = 0.8203 (= 10500/12800)
- **torque curve: 32 normalised points at +0x50C..+0x588 (0.308, 0.409, 0.542, ... peak 1.0 at index 19, ... 0 at index 31) over rpm 0..max rpm, scaled by peak torque spec+0x5C? (547.5 N*m at +0x58C/+0x590 GUESS)**; curve evaluators FUN_00166050 / FUN_00165F10.
- gear ratios at +0x61C..: reverse 3.133, 1st 3.133? (GUESS; 3.133, 2.045, 1.481, 1.161, 0.97, 0.81), final drive +0x640 = 4.756, gear count +0x4F4 = 6.
- +0x144 max steer angle, +0x13C/+0x140 steer rates, +0x80 pedal ramp.

Tyre model (FACT shape, FUN_00165650): per wheel slip ratio and slip angle from wheel-local velocity (FUN_0016F000 transforms),
normalise by speed (floor 0.0006/substep dt), pass through a clamped smooth curve with constants at 0x396660..0x39667C
(lateral: 26.66, 1.5, 1.0, 0.643; longitudinal: 7.11, 1.41, 1.0, 0.0815; 5.4, 1.855, 1.0, -0.207 = another curve),
multiply by load (+0x2C4), friction circle limit (scale to length 1 when |F|>1), per-wheel grip +0x2E8, rolling resistance term -mu*v*|v|*(surface at wheel+0x270).
Brake/drive torque limits per wheel: FUN_00165C90 (brake bias spec+0x108/0x10C/0x110, brake force spec+0x1D0/0x2E0, fade +0xCA4).

Gearbox (FACT, FUN_00167C90): gear at +0x8DC, clutch +0x8E8 (1 = open at rest?), shift timer +0x8EC, requests +0x8FC/+0x8FD; AT logic vs MT logic split on +0x8D9.
Drive torque to wheels: FUN_0016A190 (open/locked diff variants by +0x950, final drive +0x640, drivetrain inertia spec+0x60C/0x618), engine speed rpm clamped to [idle, max].

Course collision: GUESS. Wheel contact via FUN_0016ACB0 -> FUN_00157CD0 / FUN_00158180 / FUN_001581A0 (ground query). The collision ptr +0x15C (0xB723B0, vtable 0x3E06C0 slots 0x157F50...) is the collision body.
Road surface data are probably TOC 14190 (polyline) / 14189 (course lines) / 14188 (HIDE boxes) per race_start.md s9; unverified. FUN_001923E0(section,offset) is the course line lookup (table 0x3F8680, section lengths, total 668 at +0x3F8684) used by AI and by FUN_00171430 for +0x1890/+0x18C0.

Chase camera after GO: NOT FOUND. Camera object *(0x3F2710)+4*player = 0xB85FA0; FUN_00132B20 (mode select by byte param_1+5: 0..4 -> FUN_001393B0 / FUN_00138F00 / FUN_001373F0 / 0xA10 block) sets up the camera class,
FUN_00135D80 is a camera follow update (reads car, sets FOV via FUN_00155B20/FUN_00155A50, copies pose into camera+0x420/0x430/0x440/0x450), FUN_00139670 captures the car pose (FUN_0016F2B0 = matrix, wheel positions averaged, FUN_0016F1A0 = rotation quaternion, FUN_0016FDC0 data) into the camera class.
Parameters measured in race_start.md: eye = P - 6.424*f + 1.696*u, target = P + 0.988*u (P = car position). These can be used directly in the native camera; verify later by comparing with oracle frames.

## 4. Staged native plan

Stage 0 (trivial): at rule frame 210 enable input and start the per-player race clock (+0x100C analog). Keep the car matrix path as is (matrix rows 0x7DADC0 are written from phys +0x10..).
Stage 1: car rolls straight with throttle on the flat start. Translate FUN_001709A0 (inputs, ramps), FUN_00167C90 (gearbox, MT with assist NO), FUN_0016A190 (engine/drivetrain), FUN_00165C90 + FUN_00165650 (longitudinal only first), FUN_0016AA50 (aero), FUN_00168DF0/FUN_00169670.. (rigid body integration), FUN_0016C410 (traction control), engine torque curve read from spec+0x50C. Wheel contacts: flat plane at the start y, no course collision. Compare to oracle: phys+0x40 speed, +0x8BC rpm, +0x8DC gear, position +0x110 (z advance), wheel loads +0x2C4, per-frame with an input script (the oracle needs a recorded throttle trace).
Stage 2: steering + course. FUN_0016C200, FUN_0016BD20, FUN_00165650 lateral part, lane/road lookup FUN_001923E0 + FUN_00171430 (+0x1890..+0x18C8), road height/normal from TOC 14190 data (needs the surface query FUN_00157CD0 chain decoded), off-road friction (surface at wheel+0x270). Compare heading +0x187C, lateral position +0x1890 and the matrix.
Stage 3: full parity: suspension and contact (FUN_0016B070..FUN_0016B8B0, FUN_0016ACB0), collision with walls/other cars (collision body +0x15C), damage, slipstream (+0x96C), ABS FUN_00165DA0, chase camera FUN_00135D80 / FUN_00139670 plus camera class bodies, the game-layer flags (+0x18F0/+0x18F1), HUD derived fields from FUN_00171430.
Units: simulation fixed at dt = 1/60 with 10 substeps (+0x948). Use the same float32 operation order; the 60-step settle at placement (FUN_0013EC20) must be reproduced to reach the exact start pose.

## 5. Open items (not done statically)
- exact driver-state transition at GO (writer of driver +0x1510; code at 0x1BC20C not a recognised function) and the +0x100C writer
- FUN_00168970, FUN_0016CB70, FUN_0016C750, FUN_00167710 and course/surface query FUN_00157CD0 chain (not read)
- chase camera update call site per frame
- meaning labels of many spec fields remain GUESS

## 6. Stage 1 native

Implemented in `native/src/game/car_physics.{h,cpp}` and wired into `GarageScene`, `RaceCourse`, `Garage3D`, and `model_xform.h`:

- **Input & GO release**: `GarageScene::tick()` zeros driving input until countdown `n = L - race_first_ >= 210` (rule counter 210 = GO; the tachometer needle of a PCSX2 recording leaves the rev limiter on the matching frame. 211 was tried and was wrong: only the gear / speed digits were shown a tick too early. The shift itself is FUN_00167C90 0x001687C0: gear 0, throttle > 0, brake hold released). Reads R2 (throttle, 15-tap FIR -> `u8/255`), L2 (brake, 4-tap FIR), CROSS (shift up, edge-triggered), SQUARE (shift down, edge-triggered).
- **Spec & Physics (`CarPhysics`)**: Loads unmodified car DB values from BUILD.TOC 2870 (`cardb::kCarDbToc`, stride `0x1C00`). Runs 10 substeps of `1/600` s per `1/60` s frame:
  - **FACT**: 15-tap throttle filter + `u8/255` quantisation (`FUN_001BF180`/`FUN_00229700`/`FUN_001BD620`), MT gearbox with auto-engage 1st from N on throttle and 0.3 s launch clutch ramp (`FUN_00167C90`), 32-point torque curve (`FUN_00167B20`), boost (`FUN_0016B070`), engine torque + engine braking (`FUN_0016B3C0`), 4WD centre diff (`FUN_0016B5D0`), Pacejka peak grip (`FUN_0016B8B0`) and longitudinal tyre force (`FUN_00165650`), rolling resistance (`FUN_0016AF40`), coupled drivetrain integration (`FUN_0016A190`), aero + induced drag (`FUN_0016AA50`), semi-implicit Euler body integration (`FUN_0016E9B0`), wheel spin angle (`FUN_00168FF0`).
  - **Stage 1 drv2 fixes (A..I)**:
    - **A (FIT)**: `FUN_0016A190` wheel angular update scales `dw_wf`/`dw_wr` by `0.5` (empirical: axle-sum torque / full axle inertia, not yet confirmed from code; coupled solve keeps half-axle inertia).
    - **B (FACT)**: `FUN_0016AF40` per-substep rolling resistance `d = kSubDt * |L_w * 0.015 * R_w| / I_w` opposing `wheel_omega`.
    - **C (FACT)**: `FUN_0016AA50` induced drag `(downforce_f + downforce_r) * v^2` added to aero drag when `v > 0`.
    - **D (FACT)**: `FUN_001BF180` 15-tap throttle (and 4-tap brake) FIR filter updated at the end of `step()` so gearbox and torque see the previous frame's filtered throttle (launch 0->1 at step 4501).
    - **E (FACT)**: `FUN_0016B3C0` runs before `FUN_0016B070`, so engine torque uses the previous frame's `boost_fac`.
    - **F (FACT)**: `FUN_00167C90` launch N->1 keeps current `clutch` instead of resetting it to 0.
    - **G (FACT)**: `FUN_0016B8B0` grip multiplied by surface `mu = 1.28` (asphalt surface table `+0xC`).
    - **H (FACT)**: `FUN_0016B8B0` grip multiplied by alignment camber factor `1 - |camber_rad| / (pi/2)` (`0.0349066` front, `0.0596321` rear).
    - **I (FACT)**: per-axle inertia `2.82969` front (`T_f+0x6C`), `2.62757` rear (`T_r+0x6C`).
  - **GUESS**: `total_mass = mass + 108` kg (car 247: 908 -> 1016 kg); flat-road static + longitudinal weight transfer (`a * 0.45 / wheelbase`) instead of full 4-corner suspension/pitch dynamics; simple brake deceleration when L2 is pressed; unmodified DB spec values (plus live asphalt `surface_mu` and car-247 `camber_f_rad`/`camber_r_rad`).
- **Rendering & HUD**: `RaceCourse::update_car_pose()` moves the car (`Garage3D::race_draws`) and rigid-follow chase camera using `make_start_camera` offsets, updates tail-lamp quads, and spins wheels via `modelxf::wheel_obj(..., spin_rad)`. `RaceHud` updates `speed_kmh` and `gear`.
- **Logging**: `KAIDO_LOG_PHYS=1` (stdout) or `--log-phys FILE` prints `<vsync_eq> spd<m/s> z<z> x<x> rpm<rpm> g<gear> thr<0..1> clu<0..1>` where `vsync_eq = tick + input_vsync_offset` (default `+16`, matching `InputScript` time `vsync/60`; oracle frame `F = vsync - 13` approx).
- **TODOs**:
  - `car_physics.{h,cpp}`: apply save-dependent tuning and wear (`FUN_00173630`, `FUN_00174ED0`).
  - `race_course.cpp`: apply chase-camera quaternion filter `FUN_001378A0` (`0.07*q_car + 0.93*q_prev`).
  - `garage_scene.cpp`: map `rpm` and `boost_bar` to `RaceHud` `tach_deg` / `boost_deg` once needle angle mapping is verified.

## 7. HUD meters, tail lamps and display timing (2026-12-16)
- Needles are 19190 group 4 shapes (parts 24 boost, 25 tach), rotated by prop 14; meter formula FUN_001DAFB0 (tach 0..11000 rpm -> -114..127 deg, boost b90-1 -1..2 -> -180..90 deg, slew 10 deg per frame). Pivot (-1,-1) px is a FIT.
- Brake lamps: intensity +-0.2 per frame (FUN_0013AE20), on while the brake input is nonzero, including the auto hold (throttle 0 and speed < 3 km/h).
- Timing: oracle trace row V = native tick + 17. Native frame F shows the car, the needles, the speed digits and the gear at tick F-6, as PCSX2 does (native keeps a per-tick snapshot ring). The oracle shows the digits and the gear one tick earlier (F-5). Shift buttons act one tick after the press edge (press vsync + 2).
- Pre-GO start view: F4262..4506 min 38.25 dB, F4500..4704 39.44 dB. Driving (frames_drv1) is still about 22..27 dB: near-field geometry 1-3 px off while moving (camera filter / body pitch not simulated), asphalt and field blending sensitive to sub-pixel error.

## 8. Stage 2 native

Implemented in `native/src/game/car_physics.{h,cpp}`, `native/src/game/course_collision.{h,cpp}`, and `native/src/scenes/garage_scene.{h,cpp}` (spec: `native/docs/scenes/race_driving_stage2.md`):

- **Input & digital steering (`FUN_00166B40`, `FUN_0016C200`)**: `GarageScene::tick()` passes D-pad left (`in[2] = +1.0`) and right (`in[2] = -1.0`) into `CarInput`. Digital ramp rates `1.5001 /s` and `3.5011 /s` selected by `sign(steer_angle - slip_est)` produce `steer_s` (`C+0x128`), and speed-limited lock `L = clamp(12 * 0.62832 / (12 + max(0, |v| - 1.3)), 0, 0.62832)` with countersteer widening (`ca = 0.6 * slip_est + 0.4 * dot(omega, U_body)` in native `B = N x F = -B_game` coordinates, matching `SLPM_660.22` `FUN_0016C200`) produces road-wheel angle `steer_angle` (`C+0x140`, positive = right turn). Steering input also ramps during pre-GO countdown.
- **Road surface (`CourseCollision`, TOC 14189)**: Ports `gq.py` (`FUN_0018FA40` / `FUN_00190800` / `FUN_00190430`) into a 128x128 XZ spatial grid over the 7557 vertices and 10769 triangles/quads of TOC 14189, returning road `surface_y` (`+0.05` m offset), unit normal, and surface kind (`FUN_00191DA0`).
- **4-corner suspension, 2D tyre model & 6-DOF rigid body**: Replaces the stage-1 fitted pose (`update_pose`) after GO with a 600 Hz 6-DOF rigid-body integration (`FUN_0016E9B0`, mass `1016` kg, inverse inertia `{0.003132, 0.000732, 0.000787}`), per-wheel suspension spring/damper + anti-roll bar (`FUN_00167710`), wheel frames with toe + lateral compliance (`FUN_0016BD20`), Pacejka longitudinal/lateral tyre forces with friction circle (`FUN_00165650`), and surface-kind grip (`FUN_0016B8B0`). Pre-GO (`!control_active`) preserves the settled start pose so start-view output is unchanged.
- **Wall collision (`CourseCollision`, TOC 14189 edge & strip tables)**: The walls are not the TOC 14227 slab quads. They are the 8-byte edge records (`u16 v0, u16 v1, u16 type, u16 flags`) in TOC 14189 at section offset `+0x50 .. +0x54` (vertices from `+0x40`, only `type == 0` collides; `FUN_00195120`, query code 2), indexed by 28-byte road strips at `+0x48 .. +0x4C` (`+0x04 wall_count`, `+0x06 wall_start`). `query_walls()` traverses the current strip `s`, then `s + 1`, then `s - 1` (`FUN_00195630` / `FUN_001956D0`), followed by any remaining edges in the XZ spatial grid cell, deduplicating `(v0, v1)` pairs with a 64-entry per-query visited table (capped at 50 contacts). Each edge becomes a vertical quad (`min(y0,y1) - 1` to `+100`), normal `(-dz, 0, dx) / len`. The car shape is an oriented box (half-extents `2.0894 x 0.5825 x 0.9145` along F, U, R, center `+0.3945` along U). `FUN_00142C60` in `SLPM_660.22` is strictly a 3-lane dot product (no `w` lane on real PS2 / PCSX2; earlier 4-lane `vel_w` behavior in PS2Recomp oracle traces was a recompiler bug), so SAT (`FUN_00195BB0`), Sutherland-Hodgman clipping (`FUN_00195AA0` / `FUN_00196200`, `kClipAbs = 0.0005` FIT), heuristic depth (`FUN_00194D00`: 3-lane `|disp|_3` and `cs = |unit(disp).n|`), and wall impulses all use pure 3-lane dot products. `merge_wall_contacts()` (`FUN_001579E0`) merges equal `id` contacts by averaging `point`, preserves merged-list order (no depth sort), and tracks `depth > 0.01`. `wall_step()` runs the `2 x 2 x 2` pass loop (`FUN_00158960`), pushes out along the deepest contact normal using `std::max(c.depth, c.pen)` (`FIT` floor) and updates `box_pose(cur)` (`FUN_00159520`), then per contact applies `j = -dot3(v_rel, n) * k` with `P.y = st_.pos[1]` (`FIT` vs `FUN_00194D00` `c.point[1]`), normal impulse `Jn = j * (1 + 0.05)`, angular vector `0.85^|v|_3 * Jn * n`, Coulomb friction `min(1.25 * Jn, |vt| * kt)` (overwriting `k = kt`, no torque), immediate `apply()` (`omega` clamped to `4.0 rad/s`), and the separation boost (`FUN_0016E000`, 3-lane `vn2` in `[0, sqrt(2) * 9.8 / 60]` adds `vlim * k` with full lever arm).
- **Stage-2 fixes (2026-12-18)**: the tyre slip uses the displacement velocity of the previous frame (`phys+0x40` = |dpos|/dt of frame V-1), not the instantaneous substep velocity (oracle drv1: speed within 0.11 m/s, position within 0.46 m to V5170); hub anchor heights front `+0.0003`, rear `+0.0061` m (FIT) reproduce the static pose at the standstill hold (y 0.3655, pitch 0.0024); the brake byte is forced to 1.0 before GO and while the filtered throttle is 0 below 3 km/h (FUN_001BDCF0); before GO the throttle revs the engine in neutral (clutch 0, rev limiter), at GO the first gear engages with the launch clutch ramp `1 - timer / T` where `T` = 0.3 s from idle and the 0.2 s shift time when the engine is above half the redline (FUN_00167C90 flags 0x8F4 / 0x8F5, threshold GUESS). Wall slide (wall1 oracle, part 2): the wall contact point height is the rigid-body y (every oracle node has r.y = 0); `phys+0x40` is the 4-lane speed `sqrt(|v|^2 + w^2)` of the end-of-step velocity (w = rb+0x2C), so it plateaus near 57 m/s while the true speed is 51 m/s; the anti-stick boost fires only when `k >= m / (2 (1 + e))` = 484 (after the linear impulse the 4-lane normal speed is `vn (1 - 2 (1 + e) k / m)`; the angular part goes to the torque accumulators, not to omega inside the call) and it is the source of the visible yaw steps; tyre torque acts per wheel (the axle value uses the sum of both tyres, each wheel then gets its own torque minus the axle mean; oracle front/rear pairs differ by up to 18 rad/s on partly loaded frames); in the oracle the car hops along the wall (vy falls by g/60 per frame, wheel loads 0 on most frames and 5000 to 17000 N on the contact frames), the loads fall progressively as the w lane grows (12 kN, 7 kN, 4 kN, 1.5 kN, 0.3 kN after the first five contacts, 0 from the sixth), probably because w enters the damper velocity; this is not modelled (a plain "no ground force after a contact frame" rule made the slide worse and was dropped).
- **Logging**: `--log-phys` / `KAIDO_LOG_PHYS=1` now also outputs `y<m> hdg<rad> yr<rad/s> sa<rad>`.
