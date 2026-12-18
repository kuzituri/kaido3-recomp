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
ca = C+0x6C*0.6 - yawrate_normal*0.4    ; 0.6 = DAT_00396690, 0.4 = DAT_00396698 ; yawrate_normal = C+0xC30
lo = max(-pi/2, min(-L, ca))      hi = min(+pi/2, max(L, ca))
angle C+0x140 = (s >= 0) ? lo*s : hi*(-s)        ; C+0x144 = lo, C+0x148 = hi
C+0x14C = (C+0x14C + clamp(C+0x140, -M, M)) * 0.5
C+0xC34 = C+0x140 * C+0x190 / spec+0x4   ; spec+0x4 = wheelbase 2.4 (feedback only)
```
Sign (verified on the trace): s<0 (RIGHT press, in[2]=-1) gives angle = hi*(-s) > 0 and the car turns RIGHT; positive C+0x140 = right turn.
(The earlier note 'positive = left' from the axis naming in 3.3 was wrong; treat C+0x90 as pointing to the left of travel or flip the sign there.)
VERIFIED: over 740 frames with s != 0, ang(V+1) = f(fields(V), s(V)) reproduces the logged C+0x140 with median error 4e-8 (max 2.5e-4): the angle logged at the entry of 16CF00 in frame V+1 is the one computed
from s and (C+0x6C, C+0xC30, C+0x40) of frame V, and that angle is the one used for frame V's substeps (apply it with a one-frame delay or compute it inside the frame; both match).
The speed-dependent limit (digital only): L(v): v=10 -> 0.62832*12/(12+8.7)=0.364; v=30 -> 0.62832*12/40.7 = 0.185; v=50 -> 0.113.
So in the corner (30-40 m/s) a full-scale press s=1 would be 0.185..0.14 rad of road-wheel angle; the corner needs ~0.01-0.02 rad
=> s about 0.05-0.07 (a few frames of press).
Note ca term: lo/hi widen to include the slip-angle estimate C+0x6C (so counter-steering into a slide is not limited).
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
### 5.4 Suspension per substep (FUN_00167710 / FUN_00167880)  FACT, constants measured from the V4600 dump
Per-axle struct S: front 0xB82890 (= spec+0x150), rear 0xB829A0. Hub anchor in body: front (x=1.2, y=0, z=-0.735), rear (-1.2, 0, -0.755); camber static front -0.034907, rear -0.059632.
```
                front          rear
+0x60 mass       254.63         248.72      ; axle (unsprung) mass, kg
+0x64            0.0039272      0.0040206   ; 1/mass
+0x6C spring     84651          80226       ; N/m
+0x70 damper (compression)  928.54  /  2233.5
+0x74 damper (rebound)      3249.9  /  3126.9
+0x78 bump-stop travel      0.1     /  0.08
+0x7C min travel            -0.029405 / -0.031028
+0x80 preload (static load) 2489.2 N (both)
+0x84 anti-roll             58707   /  1.0574e5
+0x88 -0.24454 (both)       +0x8C 1.2 (both)
```
Per substep, FUN_00167880 runs a 10-step mini-integration of the wheel spring/damper and returns the force on the body; the contact flag is wheel+0x1C1, the load is wheel+0x1B8. Dump at V4600: loads 2600/2632/2006/1848 N, hub y ~0.054.
Native minimal subset: a stiff linear spring+damper per wheel (k = 84651/80226, c = 928.5..3250), 4 contact points, plus anti-roll (differential of compression x anti-roll coefficient).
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

## 6. Walls  (data source FOUND, response spec FACT, one detail GUESS)
### 6.1 Data
* FACT: the walls are NOT in the road mesh (TOC 14189 has no steep triangles). Wall vertices were located in the RDRAM dump (drv2_rdram/rdram_v5560.bin, region 0xF38000..0xF3D000+)
  and in **TOC 14227** (39824 bytes decoded; file `e14227.bin` in the scratchpad; the RAM copy sits at 0xF326C0, so file offset 0x6E70 = RAM 0xF39530). The same entry
  appears as 14227 in the 142xx course block (14234.. are repeats of 14189.. for the second course layout, so 14227 is one of the per-course objects in the 14187..14233 block; see race_start.md 9).
* Layout (FACT for what is observable): header = u32 count 0x12 followed by 18 sixteen-byte records {u32 count, u32 kind (1 or 0xB), u32 pointer (build-time absolute address, e.g. 0xAF8398), u32 0};
  the record list repeats at 0x100 (second group). Geometry is stored as vertex runs of f32 x,y,z (12 bytes), e.g. runs at file 0x1680, 0x1E00, 0x2F70, 0x3EA0, 0x4AD0, 0x5700, 0x5970, 0x6DB0, 0x7F50 (22..50 vertices each).
  Records inside a run are 4-vertex quads (48 bytes): two points 0.30 m apart (slab thickness) at station i and two at station i+1 (about 5.2 m further along the wall).
  Top-face quads are at y 2.7..3.0 near the first corner (rising with the bank); the vertical wall faces use pairs (x, 0.2084, z) and (x, 2.7084, z) (and 4.1084 for the upper tier), i.e. a ~2.5 m high wall
  with a second tier above 2.7 m. Left wall of the straight/first corner: x = -273.2 (z=-447), -274.27 (z=-481..-495), -273.0 (z=-524), -270.0 (z=-547), -267.85 (z=-557), bending toward +x as the corner turns right.
  So the first-corner outer (left) wall is 11 m left of the asphalt centre line (asphalt centre x=-263 at z=-500; asphalt half width ~10..13 m).
* GUESS: the collision query FUN_00195120 (called by FUN_00195630 from the world sweep function pointer 0x3F2718 = FUN_0032ACA0 on object 0x3F8670) walks the same cell structure as the road
  mesh for the geometry of 14189 but ALSO this wall set, selected by the tri 'type' bits; the first sub-table pairs (count 0x24/0x23/0x22..) likely are per-cell wall quad lists.
  An implementer does not need that: build all quads of the runs above as vertical planes and test the car's collision points against them.
### 6.2 Contact generation (FUN_00158960 -> FUN_00157340 -> FUN_001574B0)  FACT
Collision world singleton 0x3F2730; body list at world+0x18 linked by body+0xD4. Per body, FUN_00157340 asks the two world query callbacks:
0x3F2718 (FUN_0032ACA0, FUN_00195630 against 0x3F8670, 'sweep') and 0x3F2720 (FUN_0032A820: for each sample point of the body shape (box/sphere/convex),
FUN_0032AD60 ground query; penetration = -(height) + 0.01 for the road; for the 0x34 flag bits see below). Contacts of equal id (+0x38) are merged (average of positions, 0.5*normals).
Contact record read by the response (0x40 bytes): +0x00 point, +0x10 aux (normal-ish), +0x20 normal n, +0x30 depth/penetration (float), +0x34 flags (bits 0x1000000/0x2000000/0x4000000), +0x38 id.
Stored contact node (collision body +0xE4 list, 0x48-byte nodes, next at +0x44): +0 flags&0x80FFFFFF, +4 flags, +0x10 point, +0x20 aux, +0x30 normal, **+0x40 = (u32)impulse magnitude j = -vn*k**.
### 6.3 Response (FUN_001574B0)  FACT
For each contact whose flag class matches the body masks (body+0xF4 mask; flags & 0x7000000):
1. if flag 0x1000000 the contact's id word is replaced by the other body's id (moving object).
2. j = FUN_0016E540: r = point - body.pos; vrel = body.v + omega x r; vn = dot(vrel, n); only if vn < 0 (approaching):
   k = 1/(m + dot((Iinv (r x n)) x r, n)); j = -vn * k ; (body+0x200 = k).
3. restitution e = clamp((FUN_0015D2C0(flags)+0.1)*0.5, 0, 1); table values (0x3F2E88/A8/C8/E8) are all 0 => **e = 0.05**; J_n = j*(1+e)*n.
4. friction: tangential impulse via FUN_0016E0F0(J_n magnitude, FUN_0015BE40(body+8)+FUN_0015D1E0(flags), ...), with coefficient FUN_0015D250(flags) (1.0 for flags 0x1000000 or 0x4000000, 0.0 for 0x2000000/none)
   times FUN_00122E68(0.85, vx) (a speed-dependent factor); FUN_0015D1E0 adds 0.5 (flag 0x1000000) / 0.25 (0x4000000 or none) to the body friction FUN_0015BE40. Tangential direction = unit(vrel_tangential) opposed; magnitude limited by mu*|J_n| and by what stops the tangential speed (FUN_0016E0F0).
5. The impulse is added with FUN_0016E9A0 (force accumulator body+0x40 += J) and FUN_0016E8A0 (torque accumulator body+0x80 = (point-pos) x J) and applied at once by FUN_0016EC70(1.0, body):
   L += torque, omega = Iinv*L (clamped), P += force, v = P/m (dt = 1 turns accumulated impulse into velocity change).
6. position correction: contact depth is pushed out through FUN_0016F390 (body pos += normal * penetration) at the start (the 'iStack_4' deepest contact) with the 0.01 skin.
7. each contact is stored in the node list at body+0xE4 (for the callbacks at body+0xDC and the listener body+0x130 vt+8/+0x10: sound/damage). FUN_0016ACB0 reads (mask 0x3000000).
Observed (drv2 run 1, car scraping the left wall at 12..22 m/s with the car centre 1.4..1.9 m from the wall plane): node present in 63 sampled frames, normal (0.999..1.0, 0, -0.04..+0.25) pointing back into the track,
impulse +0x40 from 1316 (first hit at 22 m/s) to 4..200 while scraping; speed drops 22 -> 12 m/s over 4 s mostly from the wall friction.
### 6.4 Native minimal
Treat each wall quad as a plane; test the 4 body-corner sample points (the collision shape is a box about 4.0 x 1.7 x ~1.1 m GUESS: check body+0x10C/vtable 0x3E06C0 shape) against it, impulse as in 6.3 (e = 0.05, mu = 1.0 plus the 0.5/0.25 body term).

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
