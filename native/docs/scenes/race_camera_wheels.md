# cam.md: race start chase camera and wheel meshes (KAIDO3 SLPM-66022)

Marking: FACT = read from decompiled code or RDRAM dump (rdrams v4589/v4590, car 247, test course). GUESS = inferred.
Function addresses are Ghidra FUN_ addresses in kaido3.elf. Nothing was committed, no tracked file edited, no oracle run was needed.

## 1. Chase camera (race mode 1, default view)

### 1.1 Formula (FACT, verified against dump to 2e-5 m)

Controller: mode 1 = object at race camera manager +0x8A0 (dump 0xB6E100), init FUN_00138F00, per frame FUN_00138E70.
Let car = the race car object (dump 0xB81A90), slot = *(car+0x15D0) (race slot struct, car DB record + 0x280 inside slot at +0xD0).

    L = u32 slot[0xD0+0x4C]  = car DB +0x2CC  (length in mm, car 247 = 4135)
    H = u32 slot[0xD0+0x50]  = car DB +0x2D0  (height in mm, car 247 = 1285)
    d = L*0.5/1000 + 4.5            (car 247: 6.5675)
    h = H*0.5/1000                  (car 247: 0.6425)
    a = tbl[idx] deg * 0.017453292  tbl = {6, 9, 12, 17, 22} at 0x3D1AA0, idx = M[0x59] (= mgr+0xA04)
        idx = byte at (FUN_00313B20(0)+0x21D69) (system option, camera distance), set in FUN_00133290 at 0x1333D4/0x1333DC.
        Default in the oracle save: 2 -> 12 deg.
    eye_local    = (-d*cos a, d*sin a + h, 0)     (x forward, y up, z right)   car 247: (-6.423984527587891, 2.007960081100464, 0)
    target_local = (0, 1.3, 0)                    (0 then FUN_00138D40 adds +1.3 in y)
    pivot (0.75, 1.8, 0), up (0,1,0) from 0x3D1B10 / 0x3D1B00 (cancel out at rest, see below)

Per frame FUN_001378A0(0.055, 0.07, M): filtered quaternion qf = normalize(0.07*q_car + 0.93*q_prev) (sign aligned by dot).
At the start qf == q_car (FUN_00138D40/FUN_00137740 seed M[0x34]=M[0x38]=car quat), so the pivot cancels:

    W   = mean of the 4 wheel hub positions (car+0x1F0 + i*0x170, the +0x30 field of each wheel struct)
    eye    = W + R * eye_local        R columns: x -> F (forward), y -> U (up), z -> Right
    target = W + R * target_local
    (F,U,Right) = rows of the car rotation matrix from the car quaternion (*(car+0x50)).

The 4 results are copied each frame by FUN_00155F20 (thunk 0x155F10 from FUN_00132EA0) from cam+0x420 (eye), +0x430 (target), +0x440 (up) into the camera record, then FUN_001561D0 -> scene camera 0x3F3080 (stride 0x5C0).
FUN_00137B00 (wall avoidance vs course polyline edges, weight 1-clamp((speed-8)/240)) does nothing at standstill.

### 1.2 Relation to the native constants (FACT)

P = car body position (dump) = W + U * 0.3118759 (body origin is 0.3118759 above the mean hub, = mean hub local y -0.31187).
eye    = P - 6.423984 F + (2.007960 - 0.311876 = 1.696084) U
target = P + (1.3 - 0.311876 = 0.988124) U
So the existing native constants kFollowBack 6.42398 (traced 6.424013730 is the trace noise, the dump says 6.42398453), kFollowUp 1.696084742, kTargetUp 0.988123561 are exactly these formulas for car 247 at option idx 2 (12 deg).
Native can compute for any car: d, h from DB +0x2CC/+0x2D0 (mm, u32 in DB record; native car_db.h TOC 2870, 0x1C00 per record), and 0.3118759 from the hub offset (see 1.4).
Dump check: predicted eye (-210.01977536, 2.04603699, 131.42914642) vs dump (-210.019775390625, 2.046037197, 131.42916870); target pred (-210.64920916, 1.35360516, 125.03437223) vs dump (-210.64920043945312, 1.353605031967163, 125.03437042236328).

### 1.3 Car frame and position at the start (placement code)

FACT code: FUN_0016FE30(speed, dist, car, {section short, idx short}, gridcase, flag):
- reads course polylines with FUN_001923E0 / FUN_00192D60; with dist == 0 it uses polyline point idx and neighbours idx-1, idx+1 (types 3 = ahead/behind pair, 1/2 = left/right edge).
- basis: FUN_00142E80 cross products + FUN_00143130 normalise; matrix -> quaternion FUN_00142660; set orientation FUN_0016F1B0; set position FUN_0016F2C0.
- body start position = polyline point (x, y + 0.3, z) (fStack_1dc = *(iVar11+0x1404) + 0.3).
- grid switch(param_5) cases 1..10 add multiples of 1.5 m along basis vectors (case 0 = no offset).
- then the rigid body (FUN_00167230, gravity -9.8 in FUN_0016F450) falls and settles on the 4 suspensions.
FACT data (car 247, test course, start slot polyline 0x1868 = (-210.64923095703125, ~0, 125.03196716308594)):
- dump P = (-210.64923095703125, 0.3654839098453522, 125.03197479248047)
- F = (-0.09797966480255127, 0.002416908508166671, -0.9951854944229126)
- U = (1.97007e-05, 0.999997079372406, 0.0024266543332487345)
- Right = (0.9951884746551514, 0.00021815672516822815, -0.09797942638397217)  (identical to the traced kTracedF/U/R)
- hubs in car-local (F,U,R): FL (1.2000, -0.31345, +0.72391), FR (1.2000, -0.31345, -0.72390), RL (-1.2000, -0.31030, +0.73605), RR (-1.2000, -0.31030, -0.73606).
- P.y 0.36548 = settled (polyline y 0 + 0.3 spawn, dropped by about -0.04 then settled to equilibrium); road is flat.
GUESS (not solved): pitch 0.0024 rad and roll 0.0002 rad and P.y are suspension equilibrium results, not formulas. Wheel loads at rest 5997 N front / 5969 N rear, spring 6272.78, front hub y -0.31345 vs rear -0.31030 gives the pitch. The flat-road yaw part is exact: F = normalised polyline tangent (heading), U = (0,1,0) tilted by the pitch. Minimal native model: yaw from the polyline (FACT), pitch/roll/P.y from the measured numbers above (fixed per car; a static spring equilibrium solve per car is a possible closed form, not verified). For other cars use the same yaw and keep U = traced unless that car's hubs/DB are used.

### 1.4 Hub offset for W (FACT)
Mean hub y local = (2*-0.31345 + 2*-0.31030)/4 = -0.311875 -> matches P-W = 0.3118759 U. Wheel struct at car+0x1C0 + i*0x170: +0x08 half track (0.7239 f, 0.7361 r), +0x30 hub pos, +0x90 contact pt.

## 2. Race wheel meshes (partial; LOD rule NOT fully found)

FACT (TOC rules): tyre TOC = tyre_id + 0xA12 (2578..2581; FUN_00177110 at 0x17718C); rim TOC = rim_id + 0xA16 (2582..2855; FUN_00176A60 at 0x176ADC). 2780 = rim id 198. Rim id from FUN_00361BC0.
FACT (package layout, from native/tools/kaido_model.py on the game files):
- 2578 (tyre 0): meshes 0..7 = 825 verts each (8 variants, flags 0x30), mesh 8 = 210 verts (LOD1 tyre), mesh 9 = 64, mesh 10 = 41 (far LODs).
- 2780 (rim): mesh 0 = 1779 verts (rim, near), mesh 1 = 1779 verts (second variant), meshes 2,3,4 = 72 verts (flags 0x50, one sub-part, z -0.047..-0.023, a flat disc/face), meshes 5,6,7 = 24 verts, meshes 8,9,10 = 4 verts (a quad).
  So 2780 mesh 2 is the first of the three 72-vertex low-LOD rim face meshes (disc, front side z -0.047..-0.023), mesh 8 is the quad billboard.
FACT (loader FUN_00176BB0): for group g = 0..3 and i = 0..2, mesh index = (g == 0) ? 0 : i + 3*g - 1 (g=1 -> 2,3,4; g=2 -> 5,6,7; g=3 -> 8,9,10), included only if bit g of (*(0x3F8530 obj)+0x24) is set; pointer stored at wheelobj + g*0xC + i*4 + 0x38. g=0 uses mesh 0 (and mesh 1 as the second argument of FUN_0017DCB0 for the rewrite). Group g appears to be the LOD group; i selects a variant (position/side or spin blur, GUESS).
GUESS: the race draws the LOD group by the view-mode/distance: the trace shows tyre mesh 8 (group 3 i=0) with rim mesh 2 (group 1 i=0), i.e. two different groups, which implies the rim and tyre packages are LOD-chosen independently (rim group 1, tyre group 3 or the tyre mesh index is shifted by the 2578 8-variant layout). The distance thresholds/selection call site (draw function FUN_0013AE20, FUN_0013BCE0 places wheel matrices: FUN_0013BCE0 builds a per-wheel matrix at car+0x190+... from car+0x1E0/+0x1CC and writes a spin-blur flag at (+0x80) = |angular rate| > 15.7 rad/s (FUN_00122B28(wheel+0x2A4) > 15.707963 -> 1, > 31.4159 -> 1)) was not decoded. Spin blur flag is 0 at the start (not spinning).
GUESS: wheel spin angle at the start: wheel struct +0x2A4 is the spin rate; the matrix rotation FUN_00141cf0(matrix, car+wheel*0x170+0x1E0) comes from the wheel struct +0x1E0 rotation. The trace's ~6 deg is a wheel angle state read from there; no formula found, keep the traced 6 deg.
Open items: draw-time LOD selection (read FUN_0013AE20 body past the 0x1A0 mask section and its consumer), who writes wheel +0x1E0 (spin angle integrator).

## Scratch
Logs: C:\Users\kuzit\AppData\Local\Temp\claude\s\277779142609\scratchpad\sonnet_cam\d*.log; scripts a1-a5.py, rec*.py, ram.py.
