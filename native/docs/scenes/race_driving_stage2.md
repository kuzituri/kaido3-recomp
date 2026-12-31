# Driving stage 2 spec (steering, lateral tyre force, course surface, body pose, walls)

Labels: FACT = read from the disassembly/decompile or from an RDRAM dump/trace; GUESS = inferred.
Addresses are RAM addresses of KAIDO3 (SLPM-66022). Car 0 object C = 0xB81A90, spec = 0xB82740,
rigid body = *(C+0x158) (0x1EF3090), collision body = *(C+0x15C) (0xB723B0, vtable 0x3E06C0).
Stage 1 (throttle/brake/engine/aero, per-wheel tyre longitudinal) is in `stage1.md` (scratchpad sonnet_drv).

## 0. IMPORTANT corrections to older notes
* FACT: the road collision mesh queried by FUN_0018FA40 is object 0x3F8670 -> section data 0x12E6DC0 = **TOC 14189**.
  TOC 14190 (object 0x3F8680) is the *course-line/lane table* used by FUN_001923E0 (half-float lane data). The
  GUESS labels in race_start.md 9.1 and race_driving.md 3/4 that name 14190 as the road-surface source are wrong:
  load 14189 for road height/normal/kind.
* FACT: TOC 14189 has NO steep triangles (all |n.y| >= 0.8). Walls are not in this mesh (see section 6).
* FACT: anti-dive/squat coefficients spec+0x71C/0x720/0x724 are all 0.0 in the dump, so FUN_0016BB80 contributes
  nothing; skip it.

## 1. Frame structure (FUN_0016CF00) and call order  (FACT, from stage 1 + this task)
dt = 1/60 per frame, 10 substeps ds = 1/600. vtable 0x3E0570:
+0x10 FUN_00166B40 digital steer, +0x24 FUN_00166840 analog steer, +0x34 throttle (->C+0x12C), +0x2C brake (->C+0x134),
+0x38 update, +0x3C SetDt (clears per-wheel force accumulators C+0x9E0..0xA2C), +0x48 FUN_00168D30 (per-frame reset of
four per-wheel counters C+0x278, 0x3E8, 0x558, 0x6C8 and copies spec+0x8C / +0x90 into C+0x7E0 / C+0x860),
+0x54 FUN_0016C200 steer geometry.
Per frame: input (FUN_001709A0) -> steer value C+0x128 -> FUN_0016C200 (steer angle C+0x140) -> 10 x
{FUN_0016BD20 wheel frames, FUN_0016C750 ground query + suspension + tyre, accumulate forces/ds ratio, FUN_0016A810 apply to body,
rigid body FUN_0016E9B0 integrate} -> collision world step (walls, section 6).

## 2. Steering input
### 2.1 Path (FUN_001709A0)  FACT
Input struct byte +0x12 selects: 0 = digital (vt+0x10 FUN_00166B40, args target=in[2], dt, car), 1/2 = analog (vt+0x24 FUN_00166840).
Pad module FUN_001BDCF0 sets +0x12 = 1 when pad-mode byte piVar6[0x2EC] == 3 else 0. The emulated pad reports DualShock
analog (marker 0x73) but **the oracle trace shows the DIGITAL path: input byte +0x12 = 0, C+0x124 = 1 (int) for the whole run**, so only 2.2 is
needed for the d-pad. FACT (drv2 trace): a d-pad RIGHT press (pad mask 0x0020) makes the 1709A0 input struct field in[2] = -1.0 (while held; the effect shows
one frame after the PADSCRIPT mask); no press -> 0.0. A d-pad LEFT press (0x0080) ALSO produced in[2] = -1.0 (2 of 2 tests), so the oracle cannot steer left via the
script (unexplained, GUESS: the pad bit->action table at 0x77B094 maps bit 7 to the same steer action; the native port should treat left as in[2] = +1.0, which is
what the code path implies). Sign rule used below: in[2] = -1 -> C+0x128 = s < 0 -> C+0x140 (steer angle) > 0 -> the car turns RIGHT (heading psi = atan2(fwd.x, fwd.z) increases).
Steer FIR length N=1 (no filtering). One-frame delay: a 1-tick pad press at tick T shows in[2] at V = T+1 and s at the 16CF00 entry of V = T+1.
### 2.1a Pad values to controls (FUN_001BDCF0 / FUN_001BF180, port: `src/game/drive_input.cpp`)  FACT
* Type byte +0x12 = 1 (analog steering, 2.3) only when the *second* input device (object +0xB90, type 3; GUESS: a steering wheel) is used. A DualShock 2 gives 0 also with the
  stick: the stick only sets a **partial target** for the ramp of 2.2, and the speed-dependent lock of 3.1 stays. RAM check: type byte 0 with a DualShock 2.
* Stick: half axis = 2 * |byte - 127| / 255 (FUN_0014BD40), then the response curve of the control: 0 below lo, 0.5 at mid, 1 from hi on, linear between.
  Curves {lo, mid, hi} in the ELF, read at run time: throttle 0x3D5450, brake 0x3D545C, handbrake 0x3D5468, d-pad 0x3D5474, stick 0x3D54A4. The throttle and the brake use the
  button pressure. Per side the stronger of d-pad and stick counts; in[2] = right - left, stored as a byte.
* Default buttons: R2 throttle, L2 brake, CIRCLE in[3] = **handbrake** (phys+0x138: FUN_00165C90 adds aux * preload * spec+0x110 (= spec+0x94, DB+0x138) on the rear wheels outside
  the ABS factor; FUN_00167C90 holds the clutch open while it is pressed), L1 bit 0x200 = reverse throttle (phys+0x130, section 12), CROSS / SQUARE shift.
* Holding throttle and full lock from the countdown puts the car against the wall nearly head-on. The way it comes off the wall is chaotic: a few frames of difference in the
  start of the throttle, or one frame in the N -> 1st release (phase of the rev limiter at GO), change the rest of the run. Hold the input from before the countdown to
  compare with such a recording.
* Checked against PCSX2 (car object read once per frame and per substep, full throttle + full left held from before GO; this PCSX2 run reproduces the user's recording):
  native follows it past the second wall contact. Two things had been missing: the hand-over between the wheels of an axle in FUN_001698D0 (see its entry below) and
  the exact chassis values (5.4). Some branches depend on rounding residues (one wheel in the air; wheels stopped at the launch), so a change in the last bits of the
  state can move a run to a slightly different line; judge a change of the physics by several runs with a perturbed start, not by a single one.

### 2.2 Digital steering FUN_00166B40 (rate-limited ramp)  FACT
```
C+0x124 = 1
a = spec+0x13C * dt   (spec+0x13C = 1.5001 /s)
b = spec+0x140 * dt   (spec+0x140 = 3.5011 /s)
delta = C+0x140 - C+0x6C        ; C+0x6C = slip-angle-derived angle (section 3.2), C+0x140 = current steer angle
err = target - C+0x128
if err > 0:  rate = (delta <= 0) ? a : b ; step = min(err,  rate)
else:        rate = (delta >= 0) ? a : b ; step = max(err, -rate)
C+0x128 = clamp(C+0x128 + step, -1, 1)
```
Plain reading: the steer value moves at 1.5001/s when it is moving toward the "gentle" side and 3.5011/s when
it is moving back toward centre/against the slip angle. dt = frame dt (1/60), called once per frame, so one
frame of full target adds 0.025 (1.5001/60) or 0.0583 (3.5011/60).
### 2.3 Analog steering FUN_00166840  FACT
`C+0x124 = 0; C+0x128 = sin(x*spec+0x144) / sin(spec+0x144)`, x = analog stick in [-1,1] (spec+0x144 = 0.62832). No rate limit.

## 3. Steering geometry and slip angle
### 3.1 FUN_0016C200 (steer value s=C+0x128 -> steer angle C+0x140)  FACT
Constants: M = spec+0x144 = 0.62832 rad (36 deg), c = spec+0x148 = 12.
```
C+0x150 = old C+0x140
L = M                                   ; analog mode
if C+0x124 == 1 (digital): L = c*M / (c + max(0, |speed| - 1.3))    ; speed = |C+0x40|, m/s
L = clamp(L, 0, M)
ca = C+0x6C*0.6 - yawrate_normal*0.4    ; 0.6 = DAT_00396690, 0.4 = DAT_00396698 ; yawrate_normal = dot(omega, U_body)
lo = max(-pi/2, min(-L, ca))      hi = min(+pi/2, max(L, ca))
angle C+0x140 = (s >= 0) ? lo*s : hi*(-s)        ; C+0x144 = lo, C+0x148 = hi
C+0x14C = (C+0x14C + clamp(C+0x140, -M, M)) * 0.5
C+0xC34 = C+0x140 * C+0x190 / spec+0x4   ; spec+0x4 = wheelbase 2.4 (feedback only)
```
Sign (verified in `SLPM_660.22` `FUN_0016C200` / `FUN_0016C750` / `FUN_0016BD20`): in the game, `B_game = A x N` (right), so left-turn drift has `C+0x6C < 0` and `yawrate_normal > 0`, making `ca < 0` (widening the countersteer bound). Native uses `B_native = N x F = -B_game` (left), negating `steer_angle`, `slip_est`, and `ca` while keeping `yaw_rate = dot(omega, U_body)` positive for CCW/left; therefore native computes `ca = 0.6 * slip_est + 0.4 * yaw_rate`. Steering input ramp (`FUN_00166B40`) and geometry (`FUN_0016C200`) also run during pre-GO countdown so holding steer before GO starts at lock.
VERIFIED: over 740 frames with s != 0, ang(V+1) = f(fields(V), s(V)) reproduces the logged C+0x140 with median error 4e-8 (max 2.5e-4): the angle logged at the entry of 16CF00 in frame V+1 is the one computed
from s and (C+0x6C, C+0xC30, C+0x40) of frame V, and that angle is the one used for frame V's substeps (apply it with a one-frame delay or compute it inside the frame; both match).
The speed-dependent limit (digital only): L(v): v=10 -> 0.62832*12/(12+8.7)=0.364; v=30 -> 0.62832*12/40.7 = 0.185; v=50 -> 0.113.
So in the corner (30-40 m/s) a full-scale press s=1 would be 0.185..0.14 rad of road-wheel angle; the corner needs ~0.01-0.02 rad
=> s about 0.05-0.07 (a few frames of press).
Note ca term: lo/hi widen to include the countersteer estimate (so counter-steering into a slide is not limited, while inside lock stays bounded by L).
### 3.2 Slip-angle-ish fields (FUN_0016C750)  FACT
C+0x6C = -(min(|v|^2, 10)/10) * beta, beta = lat/fwd if |lat| < 0.3|fwd| else atan2(lat, |fwd|) (lat/fwd = body velocity in the road-plane
frame). C+0x68 = body roll relative to the road. C+0xC30 = yaw rate about the road normal.
### 3.3 Wheel frames FUN_0016BD20  FACT
A = C+0x80 (road-plane forward), B = C+0x90 (road-plane right/lateral). Wheel angle delta_w = steer angle (front only) + toe term
(wheel+0x1D4). Wheel forward dir (wheel+0x240) = cos(d)*A - sin(d)*B; wheel lateral dir (wheel+0x230) = sin(d)*A + cos(d)*B.
Front toe+compliance: wheel+0x1D4 = spec+0x220 (0.00039321) + wheel+0x2CC*3.5618966e-6 - atan2(...)*0.1 (lateral-force compliance);
rear: spec+0x330 (0.0011796) with compliance -1.78e-6*Fy (rear toe-in/steer-under-load).
Camber wheel+0x1D0 = static (front -0.034907, rear -0.059632 rad at S+0xCC) - S+0x30*atan2(x, hub z) (sign flipped on the right side);
camber enters the grip (4.2).

## 4. Tyre lateral force (FUN_00165650, same function as stage 1)
### 4.1 Slip and force  FACT
```
sr = (omega*R - vx) / den   (longitudinal)    sl = (0 - vlat) / den    (lateral)    vx, vlat = wheel-contact velocity in wheel forward/lateral axes
den = max(0.36, max(|wheel vel|, |patch vel|))      ; 0.36 = 0.0006/ds
Magic-formula-like curves (B,C,D,E): longitudinal (26.66, 1.5, 1.0, 0.643); lateral (7.11, 1.41, 1.0, 0.0815); grip curve (5.4, 1.855, 1.0, -0.207)
Fx = mu_x*|dvx|/max(0.36,|dv|),  Fy = mu_y*|dvz|/den2 ; if hypot(Fx,Fy) >= 1 -> normalise (friction circle) ; multiply by grip C+wheel+0x2E8 ;
rolling resistance: F -= grip*v*|v|*surf[+0x14]
```
Force per substep: wheel+0x2C8 += Fx*(ds/dt); wheel+0x2CC += Fy*(ds/dt); world force into C+0x9E0+16w += (Fx*fwd_w + Fy*lat_w)*(ds/dt).
The effective lateral stiffness per wheel: Fy/(load) ~ B*C*mu_surf*... ; from V4600 data +0x2E8 = 6.25k/6.31k front, 4.96k/4.61k rear;
times B*C (7.11*1.41 ~ 10): Cf ~ 126 kN/rad per axle, Cr ~ 96 kN/rad (GUESS from grip, small-angle).
### 4.2 Grip FUN_0016B8B0  FACT
`grip = C+0x970 * pk * S+0x90 * S+0x8C` with `pk = T+0x60 * max(0, (1 - |(C+0x68 + wheel+0x1D0)/(pi/2)|) * surfmu * S+0x94 * curve2(load*0.2/(S+0x90*S+0x8C)))`.
S+0x8C = 1.2 (0xB82890+0x8C = 1.2), S+0x88 = -0.24454, preload S+0x80 = 2489.2 N per wheel.
### 4.3 Surface table  FACT (car+0xA78 flag; per-kind pointers C+0xA7C+4k front / C+0xAFC+4k rear; 0x18-byte entries)
[0] height offset, [1] ~0.01 or 0.009, [2] bump amplitude (0.005, kerb kind 7: 0.01), [3] grip mu (kind 0 = 1.28, kind 1 = 0.972, kind 2 = 1.152,
kinds 4..7 = 1.216), [4] mu^2, [5] unused. FUN_00166570 adds a sinusoidal bump on rough surfaces (kinds >= 1 and kerb).
### 4.4 Application
FUN_0016C5D0 sorts wheels by load, calls FUN_00167710 per wheel (load from suspension), FUN_0016A810 applies the per-wheel world force at the hub
contact point +0x250 via FUN_0016E900 (torque += (p - pos) x F, force += F); if dot(U,up) < 0.9 an extra torque (U x n) is added; flag C+0xB80 cancels horizontal force.

## 5. Course surface (ground query)
### 5.1 Query chain  FACT
FUN_00159200 -> pointer 0x3F2734 -> FUN_0032AD10 (single point) / FUN_0032AD60: result {+0 height-ish, +0x10 normal, +0x30 kind, +0x34 hint},
inputs (wheel+0x200 hub position, hint wheel+0x1C4). FUN_0032AD60 calls FUN_0018FA40(0x3F8670, pos with y+0.5, hint, 0, normal_out).
Result height = hub.y - (surface_y + 0.05) (the 0.05 = surface offset; -0.02 more if the tri was not found directly, 0.005 on kind 1).
FUN_0016C750: wheel+0x210 = height (+ surf[0]); wheel+0x254 = hub.y - wheel+0x210 (contact point y).
### 5.2 Mesh format (TOC 14189; ~1 section)  FACT
Header {1, 8, 0xC, ...}; section at file+0xC: u16 cellcount (205), 6 neighbour links x 6 bytes at +4; then section-relative offsets at +0x40:
vertex 0xD38 (7557 x 12 bytes: x,y,z f32), colour 0x16F74, cells 0x1AA80 (205 x 0x1C bytes = 14 u16: count, first tri, then neighbour/limit values), tris 0x1C0EC (10769 x 12 bytes).
Tri = u16 v0,v1,v2,v3 (0xFFFF = triangle else quad), u16 type, u16 flags (0xFFFF).
Types: 0 asphalt (4156 tris), 7 kerb with bump (1221), 15 off-road (5392; kind 8).
Type -> kind (FUN_00191DA0): 0xF -> 8, 8..14 -> 0, 0x10..0x16 -> 5, 0x17..0x1D -> 6, 0x1E..0x24 -> 4; 0..7 pass through; weather bit forces kind 8.
Point-in-tri (FUN_00190800): edge functions in XZ with tolerance 0.001; height from the plane via the normal (FUN_001906D0); quads (FUN_00190430): average of the two
diagonal planes with averaged normalised normal. Cells are consecutive track segments (index decreases along travel; start in cell 2 -> cell index increases with z; clockwise oval).
Python port `gq.py` (scratchpad sonnet_stage2; `query(x,z)` -> [(cell, tri, type, height+0.05, normal)]) reproduces the dump (height 0.05, normal (0,1,0), kind 0 at the 4 wheels at V4600).
Native implementation: build a uniform XZ grid from the triangles (7.5 k vertices, 10.8 k tris), pick the highest tri containing (x,z) below y+0.5; no need for the hint/cell logic.
### 5.3 Course geometry (oval, clockwise)  FACT
Start (-210.65, 0.365, 125.03) heading -z. Straight flat (surface 0.05). Asphalt centre x: -217 (z=100), -227 (0), -237 (-100), -246 (-200), -252 (-300), -260 (-400), -263 (-500);
width 20-24 m. First corner (right hander) begins at z about -420..-500, radius ~285 m, heading change ~17.5 deg per 85 m; **banked ~20 deg falling toward the inside**; apex ~ (1,-753), cell 156.
Per-cell asphalt centre/half-width: scratchpad sonnet_stage2 `road.json`.
### 5.4 Suspension per substep (FUN_00167710 / FUN_00167880)  FACT
Per-axle struct S: front = spec+0x150, rear = spec+0x260. The values come from the car DB record (FUN_00172D40, FUN_00174ED0, FUN_00165140, FUN_001645E0, FUN_001646D0);
native computes them in `derive_chassis` (car_physics.cpp), checked against the spec block in PCSX2 (equal, up to 1 ulp in one hub height and the engine inertia). DB = record offset, r = tyre radius:
```
+0x00 hub anchor        (+-wheelbase/2, 0, -track/2)
+0x50 contact point     (x, -(r + width/2 * sin(camber)), z - r * sin(camber))
+0x60 mass              1 / (1/m + x^2 * Ipitch^-1 + z^2 * Iroll^-1), m = car mass without the wheels (FUN_0016E650)
+0x6C spring            9.8 * 1000 * DB+0xE0 / +0xF4
+0x70 / +0x74 dampers   DB+0xE4, +0xE8 / +0xF8, +0xFC times sqrt(4 * mass * spring) (compression / rebound)
+0x78 bump-stop travel  DB+0x98 / +0xD8
+0x7C min travel        clamp(DB+0x9C / +0xDC, -static load / spring, 0)
+0x80 static load       0.5 * 9.8 * total mass / 2
+0x84 anti-roll         9.8 * 1000 * DB+0xF0 / +0x104
+0xC8 wheel inertia     wheel mass * r^2 (both wheels)
+0xCC camber, +0xD0 toe DB+0x60, +0x64 / +0xA0, +0xA4 (degrees) plus the settings of the save car record (+0x5A, +0x58 / +0x5B, +0x59)
```
Total mass C+0x44 = car mass + 2 * (front + rear wheel mass); body inertia = 0.8 * DB+0x10..0x18 * total mass. Not ported: part upgrades (FUN_00173630) and the spring, damper,
anti-roll, ride height, brake and steering settings of FUN_00174ED0 (neutral in the reference save).
Per substep, FUN_00167880 runs a 10-step mini-integration of the wheel spring/damper and returns the force on the body; the contact flag is wheel+0x1C1, the load is wheel+0x1B8. Dump at V4600: loads 2600/2632/2006/1848 N, hub y ~0.054.
Native minimal subset: a stiff linear spring+damper per wheel, 4 contact points, plus anti-roll (differential of compression x anti-roll coefficient).
### 5.5 Rigid body FUN_0016E9B0  FACT
Body fields: +4 mass 1016, +8 inv mass 0.00098425, +0x10 pos, +0x20 vel, +0x30 max speed 103, +0x40 force accumulator, +0x50 quaternion, +0x60 omega, +0x80 torque accumulator,
+0xA0 speed, +0xA4 linear damping, +0xB0 linear momentum P, +0x180 angular damping, +0x190 angular momentum L, +0x1A0 world inverse inertia, +0x1F0 gravity force (0,-9956.8,0),
body-frame inertia diagonal (319.28 roll about F, 1365.6 yaw, 1270 pitch), inverse (0.003132, 0.000732, 0.000787) stored at 0x1EF3200.
```
L += dt*torque ; (angular damping) ; omega = Iinv*L, clamp |omega| <= body+0x70
q = q * rot(axis omega/|omega|, angle |omega|*dt)       (FUN_0016F1B0/FUN_0016DDC0)
F += gravity ; P += dt*F ; (linear damping) ; v = invmass*P ; clamp |v| <= 103 ; pos += v*dt
```
Local axes: x = forward F (rows C+0x10), y = up U (C+0x20), z = right (C+0x30). dt here is the substep 1/600.

## 6. Walls  (TOC 14189 edge table, FACT with documented FIT items)
### 6.1 Data (TOC 14189, not TOC 14227)  FACT
* Earlier notes pointed to TOC 14227 (visual wall slab geometry), which is not used for collision. The actual collision walls live in **TOC 14189** alongside the road mesh:
  * Section `+0x50 .. +0x54`: 8-byte edge records `{u16 v0, u16 v1, u16 type, u16 flags}` indexing the 12-byte road vertex table at section `+0x40` (`FUN_00195120`). Only `type == 0` edges collide with the car box (query code 2).
  * Section `+0x48 .. +0x4C`: 28-byte road strips (`+0x04 u16 wall_count`, `+0x06 u16 wall_start`) indexing contiguous ranges of the raw `+0x50` edge array (`FUN_00195120` / `FUN_001956D0`).
* Each colliding edge is extruded into a vertical quad from `lo = min(v0.y, v1.y) - 1.0` to `lo + 100.0`, with inward unit normal `n = (-dz, 0, dx) / len`.

### 6.2 Box, sweep and clip (FACT)
* **Car box** (`FUN_00159720`, `FUN_0015B4E0`): the bounds of all vertices of mesh 0 of the car's LOD1 package (a race loads the levels 1 to 4, mask 0x1E; bit 0 of a height is the strip flag and takes no part in the sum), lowered by the mean height of the four hub nodes of the shared package (the nodes numbered 2 to 5: some cars have no node 1)
  (`FUN_0017AD80`). Its bottom follows the lowest wheel (body+0x80). It is placed with the body origin, not with the centre of mass. `load_box`, `CarPhysics::box_pose`.
* **Order of the edges** (`FUN_00195630` / `FUN_001956D0`): the road strips `s`, `s + 1`, `s - 1` of the four box corners. An edge is tested once per query; at most 50 contacts.
* **Sweep** (`FUN_00195BB0`, `FUN_00195E80`): separating axes = quad normal, 3 box axes, 4 x 3 edge cross products. The box moves by `cur.c - prev.c`; the result is the first contact time `t` in 0..1.
  The previous box is the one of the last world step including its push-out, not a box recomputed from the last pose.
* **Clip** (`FUN_00195AA0`, `FUN_00196200`): the quad against the six box planes, `sign = -1` for the 3 axes, then `+1`. The contact point is the mean of the vertices that remain.
* **Depth** (`FUN_00194D00`): an estimate from the motion (mean of the centre's and the first corner's), the angle to the wall and `0.85 - t`; it is not the geometric penetration.
* **Merge** (`FUN_001579E0`): contacts of one edge are averaged, the list order stays, the deepest one above 0.01 m gives the push-out.

### 6.3 Response (`FUN_00157340` -> `FUN_001574B0`, once per frame, FACT)
1. The body, its origin and the box move by `normal * depth` of the deepest contact.
2. For every merged contact, one after the other: the point gets the height of the centre of mass (0x0015791C); normal impulse with restitution 0.05 (`FUN_0016E540`); its moment is
   scaled by `0.85 ^ speed` (the speed before the first contact); friction up to 1.25 x the normal impulse, without a moment (`FUN_0016E0F0`); then momentum, spin (at most 4 rad/s) and velocity are updated (`FUN_0016EC70`).
3. When there was a push-out and the point leaves the wall slower than the limit of `FUN_0016E000`, a small extra push along the normal follows. It uses the effective mass that was computed last (the friction's when there was one).

### 6.3b Order around a wall contact  FACT
The steering ramp (`FUN_00166B40`) runs before the world step and reads C+0x6C as the end of the previous car step left it (`FUN_0016CF00` runs
`FUN_0016CB70` and `FUN_0016C750` a second time at its end). The steering geometry (`FUN_0016C200`) reads the value after the contact.

### 6.3c Road strip of a wheel  FACT
Each wheel has a record at C+0x1450 + 0x60 * wheel whose first two halfwords are {section, strip}. After every car step `FUN_001713A0` calls
`FUN_00191EC0` -> `FUN_0018F4D0`: the strip whose own quad (strip record +0x0C: four corners in the {x, z} table at section +0x02; +0x14 height,
+-1000) contains the hub; tested are the last strip, +1, -1, +2, -2, +3, -3, the joints of the section, then everything. The polygons of
neighbouring strips overlap by half a strip, so the strip decides which polygon carries the wheel (`FUN_0018FDD0`: this strip, +1, -1, +2, -2, joints)
and in which order the walls are tested (`FUN_001956D0`: for each wheel its strip, +1, -1, joints). Two contacts in one frame act one after the other.

### 6.4 Native implementation
`native/src/game/course_collision.{h,cpp}` (`query_walls`, `merge_wall_contacts`) and `native/src/game/car_physics.cpp` (`box_pose`, `wall_step`).

## 7. Implementation plan (recommended)
1. Replace the FIT pose by the real rigid body with 4 contacts: gravity, spring/damper per wheel (5.4), tyre force (4) at 600 Hz, aero (stage 1), steering (2-3).
2. Ground = quad/tri mesh of TOC 14189 (5.2), kinds from types (surface table 4.3). Contacts: query at 4 hub points per substep.
3. Digital steering ramp (2.2) per frame; geometry (3.1); wheel frames (3.3); keep slip estimates C+0x6C/C+0xC30.
4. Validate on the drv2 reference (section 8) at frames of interest.

## 8. Oracle reference runs (2 of 2 used)  — files are under I:\repos\PS2Recomp\build\native_ref (not committed)
Run script prefix (stage-1 variant B, GO ~V4487, R2 held 75.0 s..85 s): `20:start:150,26:cross:150,31:cross:150,34:cross:150,38:right:150,40:cross:150,43:right:150,45:right:150,47:right:150,49:right:150,52:cross:150,57:cross:150,63:cross:150,68:cross:150,75:r2:10000,76.6:cross:150,77.7:cross:150,79.4:cross:150,81.7:cross:150,84.6:cross:150`
then probes `78.3317:right:10,78.8317:left:10,79.9983:right:43.3,80.4983:left:43.3` (1-tick right @V4700, 1-tick left @V4730, 3-tick right @V4800, 3-tick left @V4830), then the corner pulse train.
Pulse recipe: start = (tick-0.1)/60 (5 decimals), hold = (N-0.4)/60*1000 ms. Full scripts: `script_drv2.txt` (run 1) and `script_drv2b.txt` (run 2) in this scratchpad.
* drv2  (run 1): brake l2 V5240..5318, 270 right pulses from V5390 (planned by a bicycle sim), R2 again V5800..5860, exit vsync 6250. Trace `hr/drv2.err` (MEMF, 1755 frames, V4495..6250, 28k lines), RDRAM dumps `drv2_rdram/rdram_v5400/5560/5760/5980.bin`, frames `frames_drv2/frame_05320..06110.ppm` every 10 (80 files; ignore ring_*.ppm). Frame index F = V-13.
* drv2b (run 2): brake V5262..5278, 304-entry script, exit 6250. `hr/drv2b.err`, `drv2b_rdram/rdram_v5450/5700/5950.bin`, `frames_drv2b/` (80 frames). Run 2 used the rebuilt oracle (PS2X_VU1_TRANSLATED=1); validity checked: V4495..4699 rows of drv1, drv2 and drv2b are bit-identical (205 frames x all common fields, 0 mismatches).
* Both runs: SAVE_OK before/after. Run 1 reached the wall at V5491 (63 contact samples); run 2 hit the wall ~V5427 and left the track at V5800 (x<-270, past the end of the first wall section), so **neither run is a clean full corner**. Reason: the oracle car understeers far more than the planned model and the script cannot steer left to correct.
  Use: V4495..5400 (straight, probes, brake, turn-in, steady yaw) in both runs; wall contact V5427..6063 in run 1 / 5427..5775 in run 2.
* MEMF layout (script `mkmemf.py`; entry+ret lines `fn=16CF00 when=entry|ret base=...`): base 00B81A90 = car (a0): +10..+58 matrix rows, +68/+6C/+70..., +80/+90 frames, +A0..+B8, +110/114/118 pos, +124 mode, +128 s, +12C/130/134/138, +140 angle, +144/148/14C/150, +180..+198, +1C0, +7D8, +858, +8BC/8DC/8E8, +950..+978, +9E0..+A28 force accumulators, +B80, +C30, +C34, plus 263 wheel fields `0x1B0..` at stride 0x170 (loads +1B8, hub +200..+208, +210, +240 fwd axes, +2C8/+2CC forces, +2E8 grip ...);
  base 01EF3090 = rigid body (pos +10, vel +20, quat +50, omega +60, L +190, ...); 00B7F010 = contact node list head (a0*15c*e4, 0 when none); 1709A0 a1 base 00B85E90 = input struct (in[2] at +8 = steer target). Parser: `p2.py` (pickle), `p3..p9.py`, `fit1.py`.
* Verified on these traces: (a) digital steering law and a/b rate selection exactly (V4701 used b=3.5011/60 because delta<0, V4731 used a because delta>=0; release decays -0.075 -> -0.0167 -> 0 at rate b); (b) geometry formula angle(V+1) with median error 4e-8; (c) car y = gq road height + 0.312 over V5195..6155 (including the banked rise to y=1.1) so the 14189 ground query and the pose offset are right; (d) wheel order w0,w1 = front, w2,w3 = rear.
* Lateral dynamics: a linear bicycle model (m 1016, Iz 1365.6, a=b=1.2) driven by the logged road-wheel angle reproduces measured yaw rate within ~5 % in the V5395..5480 window with Cf = 129 kN/rad, Cr = 370 kN/rad per axle (understeer; rms yaw-rate error 0.005 rad/s); the same fit in run 2 hits the rear bound, so the linear model is only good for small slip. Real implementation must use the magic-formula tyre of section 4 per wheel with load transfer; the linear fit is an acceptance check only (GUESS for the stiffness values, FACT for the measured data).

## 9. Tyre smoke, dirt dust and tyre marks (read from the code and the data tables)
* All tuning values are read at run time from the user's SLPM_660.22 (native/src/game/race_fx_params.cpp); only addresses and rules are written here.
* Emitters FUN_00372F90, parameters 0x3CB570. slip_n = slip speed above the dead zone (+0x14), spin_n = wheel+0x2A4, both clamped to 0..1; intensity = max of the two.
  Asphalt: rate +0x08 + +0x0C * slip_n, scale +0x10, type 0. Dirt (kind 8): rate +0x18 * intensity, type 5; after leaving the dirt +0x1C * intensity for as many frames as spent on it (capped).
  Rear plume (both rear wheels on dirt): rate from +0x18 and the mean intensity, type 8. Types 5/8 belong to effect object +0x1A1 = 7 or 11 (7 on the TEST COURSE, from a RAM dump), the others use 6/7.
* Particle descriptors: table 0x3CC700 (descriptor, picture number of TOC 19740). Curves (+0xBC alpha, +0xC0 size) are {time, value} pairs ended by a negative time. Spawn FUN_00377960, square box FUN_00376DE0, alpha fade 1 - u^3 (FUN_00377210).
* The curves are read before the age is counted up (FUN_003778C0): a drawn particle has the alpha and size of the age before. Checked against the particles in the memory of PCSX2_ref: number, place,
  speed and size agree; drawing the particles of the game gives 35 to 36 dB around the car (Altezza). What stays different is mostly the place of each particle (random numbers): six seeds give 32 to 37 dB against PCSX2_ref and 33 to 43 dB among themselves.
  The four Altezza frames below 35 dB (5830, 5910, 5920, 6000), drawn again with the dust of the game moved to the time of the picture (position - n * velocity, age - n) and its flame angles: 36.3 to 39.0 dB
  in the even and odd rows, ground 34 to 41 dB. NSX-R 6060 37 to 38 dB and Impreza 6060 36 dB (particles not moved, picture not yet mirrored). So the rest in normal runs is the place of each particle.
- Smoke belongs to a car (FUN_00372F90 takes the index of the car from its object, +0x20). VS BATTLE shows the smoke of both cars in both halves (SEEN); the same is done for the rival of a one-player race (GUESS: no reference picture with a slipping rival).
- Order: the game draws its effect objects one after the other (FUN_00373F00: slot 0 = smoke and dust, 1..4 = flames of the pipes) without a sort between them, so a flame is never covered by dust.
- The turned picture (draw type 0x10) is mirrored left to right: found by comparing (flame shape, and the dust in all 8 fields got closer). Not checked for the upright pictures (spray, mud; type 0x20).
* Tyre marks FUN_00371CE0, descriptor 0x3CB550: life, width, alpha, fade frames, draw distance (FUN_0037AC00). A wheel slipping on asphalt above +0x98 stores one node per frame
  from slipping frame +0x9C to +0xA0; ring of +0x94 nodes, no new node while full (FUN_0037B1D0). Picture 2 of TOC 19740 (FUN_0037B550).
  GUESS: one picture per segment, u along the mark (the vertex data has no texture coordinates; the VU1 program was not read); no GUESS any more: the smoke quad side is 2 x particle size, confirmed in the VU1 program 0x38BC10. Emitters by weather and the wet road: race_courses.md 6; grip by weather: race_courses.md 5.
* Limited-slip differential FUN_001698D0: with a wheel in the air d0 is mathematically 0 and the branch `c.le d0, 0` depends on the EE rounding toward zero (ps2_fpu.h). Rounding to nearest made left-hand donuts run wide.
  After the split, a wheel that would cross zero stops and the acceleration it did not use is taken from the other wheel (0x00169BC4..0x00169D24, two passes). At the launch this leaves
  a residue of a few 1e-8 rad/s on one wheel of each axle, and the centre split wr / (wf + wr) of the next frame is computed from those residues.

## 10. Arithmetic, placement and frame order (FACT, checked against PCSX2)
* **Rounding**: a spinning car amplifies the last bit of any value to metres within seconds, so the car, ground and wall code uses the arithmetic of the EE (`native/src/game/ps2_ee.h`): FPU add, subtract and
  multiply are chopped and drop the bits of the smaller operand below one guard bit; FPU divide and square root round to nearest; VU0 is chopped everywhere. `sin`, `atan`, `pow` ... are ports of the game's C library.
  The order of the operations matters as much as the rounding: keep it when editing this code.
* **Placement** (`FUN_0016FE30`, `FUN_0013EC20`): the car is set 0.3 m above the road under the point of the centre line, then moved by 1.5 m times the unit vector to the edge if it starts in a lane; its axes come from the neighbours of that point on the centre line (also in a lane) and the course edges (TOC 14190). The rounding of these steps changes the drive by decimetres after 10 s. 60 steps without
  input follow: the car settles on its suspension and the engine starts from 0 rpm. The first step takes the body origin as given; later steps derive it from the centre of mass (`FUN_0016DF60`).
* **Frame**: world step (section 6) on the pose of the previous frame, then ground, suspension, gearbox, steering, tyres and differential, integration, tyre wear.
* **Tyre wear** (`FUN_00169110`): from the slip speed and the ground, the same value on the four wheels (their mean); the grip falls with its 4th power.
* **Standstill** (phys+0xB80): a braked car without throttle is held in place. Before GO every car is held (C+0x958).
* **Steps before GO**: 211 steps from the first one of a race to 1st gear (SEEN: TIME ATTACK with and without a ghost, VS BATTLE; the files of replays have 210 entries before GO). A race that is loaded
  in the tick of its first label runs step 0 together with step 1, else the rev limiter (period 7 steps) is in another phase at GO and the launch with a held throttle differs by about 8 frames after 2 s.
* **Held car** (FUN_0016ACB0, C+0xB80): the vertical speed goes through the setter FUN_0016F0B0, momentum = v * mass, then v = momentum * (1 / mass), which can cost the last bit. Before this was
  ported the pose after the 60 settling steps differed in one last bit and a spinning launch came apart a second after GO. Now all 60 steps equal the game's code (run in an EE interpreter
  on a dump) to the bit, and a TIME ATTACK with held throttle and wheel spin equals PCSX2_ref to the bit through 11 wall contacts (24 s, speed, rpm, clutch, pose).
* Checked: with full throttle and full left lock from before the start, every value (position, velocity, spin, wheels, engine, suspension, steering) is equal to PCSX2, bit for bit, on all
  frames of the settling phase, the countdown and the first 43 s of driving, including the frames with wall contact.

## 11. Controller vibration (read from the code; the strengths were not compared with PCSX2)
* Builder `FUN_001BAB50`, once per frame for the player's car; sender `FUN_001BD9A0` -> `FUN_0014BB50` (sceVibSetActParam). Only the large motor is used (0..255, the absolute value of the strength).
  Native: `native/src/game/race_vibration.h`, `LiveInput::set_vibration` (SDL low-frequency motor).
* The first cause that applies in a frame wins:
  1. landing after 10 or more frames with no wheel on the ground (C+0x18D8, `FUN_003298A0`), stronger with the time in the air;
  2. wall contact: the largest normal impulse of the contact list;
  3. rough ground (surface kinds 3, 4, 7, 8 of the wheels): grows with the speed up to 100 km/h, then falls. The game flips the sign of odd values and drops everything up to 8, so the motor pulses.
* The self-aligning force of the steering is the last entry of the list. It drives a steering-wheel controller; on a pad it switches the motor off. The steering wheel is not ported.
* The word at `FUN_00313B20(0)` + 0x21D64 of the system save = 0 drops all entries but the last: this is taken as the vibration setting.
* Native sends vibration only in live play with the window focused, never with `--fixed-step` or `--input-script`. `--log-phys` writes the strength as `vib`. The game sends each value one frame later; native sends it at once.

## 12. Reverse (L1) (2026-12-23, read from the game code, checked against PCSX2_ref)
- Reverse throttle C+0x130 (setter 0x00166A08): while L1 is held it rises by dt * spec+0x4F0 (= 1 / DB+0x53C) up to 1, on release it is 0 at once. No FIR, unlike R2.
- Gearbox (FUN_00167C90), in this order:
  1. L1 held, gear -1 and clutch 1: return at once. The shift timer is not touched, so a rounding rest of it can survive; when L1 is released below 2000 rpm without R2 the "launch aborted" rule then puts the car into N, otherwise the car stays in R.
  2. The launch abort (rpm < 2000) needs both throttles at 0.
  3. L1 with the speed along the road below 1 m/s, or in N: shift to -1 with the normal shift time of the old gear. Faster forward: nothing happens until the car is slow enough. R2 in N wins over L1.
  4. R goes to N when the clutch is closed, the revs are below 1.5 x idle and either R2 is 0 or L1 is up. R2 pressed while rolling backwards therefore keeps R (engine braking) until the revs are down, then N for one frame, then the launch into 1st.
- Drivetrain (FUN_0016A190): the ratio is negative in gear -1; the torque curve, rev limiter and boost use C+0x130 (FUN_0016B3C0, FUN_0016B070: the boost input is also scaled by the clutch). The differential lock still looks at R2 only.
- Torque split in N and R (FUN_0016B5D0): the fixed share spec+0xB4, from DB+0x47C or, when record+0x68 is set, 1 - record+0x69 / 20 (FUN_00174ED0). The speed-dependent split is for the forward gears.
- Standstill hold (FUN_0016ACB0): L1 frees the car like R2.
- Brake hold (FUN_001BDCF0): applied after 60 frames below 3 km/h without R2 or L1, not at once.
- Reversing lamps: bit 0x80, ramp 0.2 per frame, slot 6 = mesh 89 of the shared package, drawn after the brake lens (slot 7 = mesh 90).
- L1 held while the car coasts forward in 1st: N at 1.5 x idle, one frame later R although the car still rolls forward (rule 3, N case).
- Check: seven PCSX2_ref runs (standstill to the limiter, L2 and R2 while rolling backwards, L1 while rolling forwards, steering, short presses, L1 + R2). All gear changes seen in the frame-by-frame parts fall on the same frame. Speed, position and revs agree up to small differences that start when single wheels lock and slip during the launch. Driving backwards is unstable: pressing L1 one frame earlier or later moves the native car sideways by metres after 200 m, so the sideways position of a long reverse run is not a useful measure.
- The full-throttle kerb run has a byte-identical physics log. Coasting to a stop did change on purpose: the brake hold now comes after 60 frames, as in the game.

## 13. Exhaust flame (2026-12-23, read from the game code, checked against PCSX2_ref)
- Level C+0x9CC: 5 for cars whose DB+0x2E0 is 2 (the car of the reference save), otherwise the byte record+0x1B (a part level; which part was not looked up). Flames only from level 3 on (C+0x9C0).
- Trigger FUN_001693F0, once per frame after the substeps. A charge C+0x9B4 rises while the throttle at the engine (C+0x9C4: after rev limiter and shift cuts) is above 0.8, the revs are above half of the limit and a forward gear is in: dt * level / gear, times DB+0x3C4 / 3 with a turbo, else 1 / 3. Otherwise it falls by dt. It is kept between 0 and a little above 5.
- With a charge of 5 or more the flame fires when the throttle at the engine drops by more than 0.2 in one frame (in practice the rev limiter, because the pad throttle is averaged over 15 frames) or when a gear change starts (C+0x8F9, old gear not N). Firing empties the charge. Below 0.7 x limit nothing is shown. Scale C+0x9BC = level * (rev fraction - 0.7 * limit) / limit / gear. C+0xCA8 would also fire it; no code that sets it was found.
- Pipes: nodes 7..10 of the shared package (FUN_0017A308; an aftermarket exhaust has other nodes, not ported). The flame starts 5 cm further out, seen from the body origin (FUN_00371E70), and moves with the car.
- Two particles per pipe (FUN_003874B0, table 0x3CF0E0, pictures 0 and 1 of TOC 19740), scale 1 + C+0x9BC / 3; the second one is 1.5 times larger, at least 0.7. The cone is around the up axis, then FUN_00387848 turns it to the rear. The life, size and alpha rules are those of the smoke (section 9).
- Blend: draw mode (descriptor +0xCA) bit 4 = ALPHA 0x48 (added), bit 8 = 0x44. The alpha of these pictures goes above 128 and As reaches 255 / 128, so the pixel shader multiplies by As itself (ModelBlend::kPremul, flags z). With 0x44 and As above 1 the GS would also subtract some of the background; this part is left out.
- Check: first gear at the limiter against PCSX2_ref: charge, frame and scale of the flame agree, and the size and colours in the picture agree. The angle and small offsets are random in the game too. The flame at a gear change follows the same code but was not compared.
- Sound of the flame (FUN_001CDAC4): `CarSound::flame`, see docs/sound.md.

## 14. Every car of the save: drive layouts, tyres, assists, brakes (2026-12-23)
* **Checked** against PCSX2_ref with six cars and the same buttons (full throttle, right, left, brake, throttle, handbrake, steering
  under throttle; 500 frames): Integra (FF, layout 0), Altezza (FR), NSX-R (MR), and 4WD cars of the layouts 2, 3 (RS6) and 4 are equal in
  position, wheel speeds and wheel loads to all printed digits on all 15 stops. Three details were needed for this:
  the order of the brake force, `brake * ((preload * strength) * fade)` (FUN_00165C90); the car is held (C+0x958) from the placement to GO,
  whatever its speed is (FUN_0016ACB0; an FF car slid 0.7 mm while it settled); and the centre of mass is set again from the body origin
  in the step in which the last wheel leaves the ground or the first one lands (C+0xC44, FUN_0016A810), which changes its last bit.
  The clutch still closes after GO (+0.05 per frame), so two runs only agree when the throttle comes at the same frame after GO.
* **Layout** (DB+0x474): 0 front, 1 rear (FR and MR), 4WD: 2 = the share moves to the front with the speed difference of the axles
  (gain from the table 0x396AA0[DB+0x168], +8; front at most 0.5), 3 = fixed share, 4 and 5 = wr / (wf + wr), at most 0.5 (FUN_0016B5D0).
* **Tyres**: nominal load = T+0x90 * T+0x8C per axle. Grip per surface from the compound (record+0x29 / +0x2D) and the level (+0x2A / +0x2E) of
  each axle. Only a rival car (record+0xC4 = 2 or 3) gets the compound for the weather at the start; the TEST RUN keeps what the car has.
* **Weight**: centre of mass = mean of the hubs + DB+0x30 / +0x34; the static load of each axle follows from its lever (FUN_001646D0).
* **Worn engine** (FUN_0032C7B0): up to 30 % less torque from the wear and the distance of the record.
* **Steering**: a step uses the pad value read at the end of the frame before, like the pedals.
* **Traction control** (FUN_0016C410): record+0x56 = 0 is off, otherwise the limit is 1 - 0.09 * setting on the mean slip of the driven axle
  (above 30 rad/s); the throttle closes by 1/30 per frame and opens as slowly. ABS on / off: record+0x57. Both read the slip of the last
  substep, which the game also computes for a wheel in the air.
* **Brakes** (FUN_00169670): the force the disc really applied heats it; above DB+0x12C the BRAKE bar fills, and hot brakes lose up to 80 %.
* **Rounding**: `car_tuning.cpp` and `derive_chassis` use the PS2 arithmetic (`ee::F`) in the order of the game. An error of 1e-7 in the mass grows to
  centimetres within two seconds, because the differentials decide on the last bits. The torque curve always runs through the power band
  interpolation (FUN_00186F50), also with a shift of 0; points below 0.01 become 0.
* **Other courses**: from the normal start, course 9 agrees within 1 mm and course 1 within 1 cm after 370 frames (2.6 s of full throttle).
  A start moved by a patch differs in the last bits and drifts by 6 cm in the same time.

## Cars with one gear: CVT (CODE FUN_00167C90, FUN_0016CF00, FUN_00167230)

A gear count of 1 (spec+0x4F4) means a CVT; such a car always shifts as an automatic. Every frame, before the clutch logic, the ratio C+0x900 (without the final drive) is set:

- N and reverse: entry 1 of the ratio table (low). Forward: want = low + (1 - throttle) x (entry 8 - low); released below 2500 rpm: low.
- With a mean wheel speed w above 1 rad/s: keep = 0.86 x redline / (w x final drive); when it lies between entry 8 and want, it is the target, otherwise want is.
- When 2 x idle / (w x final drive) is above the target, the target is 1 (the game stores the result of the comparison).
- The ratio moves to the target by at most the factor 1.0034717 per frame.

Compared with PCSX2_ref (COLT SPORT-X VERSION, same throttle, 9 moments up to 460 frames after the start): engine and wheel speeds within about 0.5 % where the frames line up.
