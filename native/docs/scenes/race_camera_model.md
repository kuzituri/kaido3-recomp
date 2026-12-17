# cam2: chase camera in motion and body pose model (KAIDO3 SLPM-66022)

FACT = verified numerically against oracle data. GUESS = not verified. No tracked file touched, nothing committed.
Patch (relative paths, `git apply` OK in I:\repos\PS2Recomp): C:\Users\kuzit\AppData\Local\Temp\claude\s\277779142609\scratchpad\sonnet_cam2\cam2.patch
Scratch build: sonnet_cam2\ws (native copy + patch, CMake FFmpeg path made absolute only in the scratch CMakeLists), bld.sh, cap.sh, ev.sh.
Oracle run used: 1 (pose1, SAVE_OK before and after). Per-frame trace of FUN_0016CF00 (body matrix, position, throttle, clutch, wheel contact) and FUN_00138E70 is in build/native_ref/hr/pose1.err (parsed to sonnet_cam2\pose1.pkl and pose_tab.txt).

## 1. Chase camera in motion (FACT, error <= 3e-5 m at 8 dump vsyncs 4500..5000)

Objects in the dumps (drv1 run): camera controller M = 0xB6E100 (M[0] = car 0xB81A90, M[1] = camera record 0xB85FA0), scene camera 0x3F3080 (eye), 0x3F3090 (target), 0x3F30A0 (up = world (0,1,0) always).
FUN_00138E70(M): FUN_001378A0(0.055, 0.07, M), then FUN_00137B00 (wall avoidance, no effect on this straight), copy eye to M+0x150.

FUN_001378A0:
- q_car = rotation quaternion of the body matrix of the SAME frame (FUN_00139670 -> FUN_0016F1A0). It is stored in M[0x34..0x37] (M+0xD0); M[0x38..] (M+0xE0) holds the previous output.
- weight w = max(0.07, sign*0.055) = 0.07. qf = normalize(w*q_car + (1-w)*q_prev) (sign aligned by dot), stored back in M[0x34]; the previous qf is M[0x38]. Verified: pred vs dump q34 within 1e-6 at 4510, 4530, 4560, 4600, 4700, 4800, 5000.
- Seed (FUN_00138D40 / FUN_00137740): q_prev = q_car at the start.
- Camera record (mgr = 0xB85FA0): +0x470 = eye_local = (-d cos a, d sin a + h, 0) = (-6.423984, 2.007960, 0); +0x480 = target_local (0, 1.3, 0); +0x490 = up (0,1,0); +0x4B0/+0x460 = pivot (0.75, 1.8, 0).
- Formulas (local axes: x -> F, y -> U, z -> Right of the body matrix; W = mean of the 4 wheel hubs = P - 0.3118759 U):

      target = W + R_car * (0, 1.3, 0)                                  (unfiltered body frame)
      eye    = W + R_car * pivot + R_filt * (eye_local - pivot)         (R_filt from qf)

  So only the part of the eye offset after the pivot is filtered: a body pitch change of dtheta that qf has not yet followed moves the eye height by (eye_local - pivot).x * dtheta = 7.17 m * dtheta. No position lag/spring, no look-ahead, no speed dependent distance/height/FOV was found (eye_local, pivot, target_local are the constants above in the whole drive; the formula reproduces the dump eye to 3e-5 m at speeds 0..51 m/s). The filter state is the only camera memory.
- The renderer-facing camera is copied each frame from cam+0x420/0x430/0x440 (FUN_00155F20 -> 0x3F3080), same frame as the body matrix (no extra lag).

Why the old rigid native camera was off: it used the start frame (F0, U0) and fixed P.y = 0.3655. Oracle eye was 2..3.5 cm lower than native in motion (view pitch error up to 0.0048 rad = 2.9 px at kFocalX 614.7), i.e. the 1..3 px near-field offset.

## 2. Body pose in the oracle (FACT, from the per-frame trace)

The hubs are rigid in the body (hub local = (+-1.2, -0.3135/-0.3103, +-0.724/0.736) always); the body matrix is the rigid body orientation from the suspension simulation (FUN_00168DF0 etc.). Over the drive (V 4495..5199):
- Pitch (F.y; start 0.00242, nose up positive): about 0.0055..0.0059 (mean 0.00587, sd 0.00146) while the drive torque reaches the road (throttle 1, clutch 1), about 0 while coasting (throttle 0) and about 0 during the clutch-0 phase of every shift (about 12 frames). Not proportional to acceleration (coasting at -4 m/s^2 shows ~0, not nose-down).
- Body y (P.y): 0.36548 at rest -> mean 0.36206 (sd 0.0009) once rolling (driven and coasting alike, wheel hop +-2 mm).
- Roll (R.y) +-0.0002 noise, mean about 0 (start 0.00022): ignored.
- Heading yaw = atan2(F.x, -F.z): -0.09814 at the start, -0.0990 from about V 4650 on (drift -0.0009 rad, 0.00047 at V 4600 / 12.9 m/s, 0.00111 at 25 m/s then settles). Lateral deviation from a straight line at 5000: -0.36 m. Straight-line motion along the start heading is wrong by that much; the yaw model below removes it (dx <= 0.04 m).
- Wheel contact y (suspension) varies 0.042..0.057 (road surface bumps of a few mm); the pitch/height noise (sd 0.0015 rad, 0.9 mm..) comes from these bumps (road collision mesh) and is not reproducible without the course collision. Full suspension port not needed: see section 3.

## 3. Minimal model implemented (fits the trace: pitch rms 0.00146, mean error -0.0002)

In `CarPhysics` (car_physics.cpp `update_pose()`, called at the end of step(); new state in `CarPhysicsState`: rot[9] rows F,U,Right, cam_q[4], start_rot, pitch_off, y_off, launched):

    launched      = throttle > 0 or |speed| > 0.5 (latched)
    t_drive       = throttle * clutch * (gear > 0)
    pitch_target  = launched ? 0.0003 + 0.0055*t_drive - F0.y : 0        (F0.y = start 0.00242)
    pitch_off    += 0.3 * (pitch_target - pitch_off)
    y_target      = (launched and |speed| > 1) ? -0.00342 : 0
    y_off        += 0.3 * (y_target - y_off);   pos.y = start_y + y_off
    dyaw          = -0.0009 * clamp(speed/20, 0, 1)                         (shifts atan2(Fx, -Fz))
    rot rows      = start rows rotated about world Y (yaw), then F,U rotated about Right by pitch_off
    forward (motion dir) = horizontal part of the new F  (pos += forward*speed*dt: removes the lateral drift)
    cam_q         = normalize(0.07*q(rot) + 0.93*cam_q)  every tick (seeded in reset() with the start rot)

`reset(pos, fwd, start_rot)` now takes the settled start rows (garage_scene passes start_camera().car rows).
`RaceCourse::update_car_pose(g, pos, rot, cam_q, wheel_spin, lamp)` builds the camera with the section 1 formulas (pivot (0.75,1.8,0), kBodyAboveMeanHub = 0.3118759, target 1.3) and puts the pitched/yawed rows into cam.car (car mesh and lamps follow). The snapshot ring already stores CarPhysicsState, so pose and camera filter are shown with the same display lag (tick F-6).

## 4. Results (compare_native.py --deinterlace-aware --drop-last-col --skip-missing --native-odd, vs frames_drv1 F4470..5180, whole frame)

| case | min | mean |
|---|---|---|
| before (HEAD 51380c3) | 21.98 | 24.06 |
| this patch (model) | 23.23 | 26.61 |
| debug: oracle pose table for pos + body rot + filter (upper bound of pose work) | 26.50 | 30.60 |
| debug: oracle positions only (model orientation) | 25.56 | 29.47 |
| debug: oracle orientation only (native positions) | 23.27 | 27.04 |

Other regions: HUD 440,245,625,425 min 23.97 mean 27.93 (was 22.62 / 26.61); lamps 215,295,420,340 min 24.82 mean 32.10 (was 22.09 / 31.34).
Pre-GO start view unchanged: S F4500..4704 vs frames_race_ref whole 39.49 (was 39.44); S F4262..4506 vs frames_race_ref1 excl car_excl_4269_4482 min 38.29 mean 40.68 (was 38.25 / 40.89, within the same noise).
Not reached: 35 dB. Even the exact oracle pose gives only 30.6 mean; the rest is asphalt/kerb texture scrolling plus interlace field blending, speed digits (glyph flips), needles at shifts (see drv3.md section 5).

## 5. What still limits

1. Longitudinal position: native z lags the oracle by 0.08 m at V4630, 0.25 m at 4900, 0.46 m at 5170 (speed 0.04..0.07 m/s too low after the first shift at V 4598..4610: native 12.85 vs oracle 12.92 m/s at 4600, stays -0.04..-0.06 afterwards). Using oracle positions alone gains +2.9 dB (26.6 -> 29.5), so the first-shift speed gap is the biggest remaining item (drv3 already noted shift timing).
2. Pitch/height jitter from the road surface (sd 0.0015 rad ~ 0.9 px, 1 mm): needs the course collision mesh and wheel contact (FUN_0016ACB0/FUN_00157CD0); about +0.5 dB at most (oracle-rot-only test: +0.4).
3. 0.5 px goal: the model's pitch mean is within 0.0003 rad (0.2 px) of the oracle; instantaneous error is dominated by (2).

## 6. Code changes (full diff in cam2.patch)
- native/src/game/car_physics.h: state fields rot, cam_q, start_rot, start_y, start_yaw, pitch_off, y_off, launched; `reset(..., const float* start_rot = nullptr)`; private `update_pose()`.
- native/src/game/car_physics.cpp: `quat_from_rot`, pose model constants (kPitchBase 0.0003, kPitchDrive 0.0055, kPitchAlpha 0.3, kRideDrop 0.00342, kYawDrift 0.0009, kYawSpeed 20), `update_pose()`, reset seeding.
- native/src/scenes/race_course.{h,cpp}: new `update_car_pose` signature and the camera formulas of section 1 (replaces the rigid follow and its TODO about the quaternion filter).
- native/src/scenes/garage_scene.cpp: pass `st.rot, st.cam_q`; pass start rows to `reset`.
Constants are specific to car 247 on the test course start (Fit values for pitch / ride drop / yaw drift; the camera formulas are general).
