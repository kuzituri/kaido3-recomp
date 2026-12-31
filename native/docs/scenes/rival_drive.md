# The computer-driven car in a two-car race (static analysis, 2026-12-26)
Read from the game code (Ghidra, disassembly for some formulas). Nothing here was run or traced.
FACT = read from code (or the disc file format checked). GUESS = interpretation. OPEN = not resolved.
"Port exact" means: before coding a formula, read its disassembly for float order (only the ones marked [asm] were read).
Notation: `car` = vehicle object (0xB81A90 + i*0x1910), `drv` = driver object (0xB6ACE0 + i*0x15C0),
`A` = drv+0x10 (AI memory), `R` = race block `*0x4C9188 + [0x3B1E84]*0xFB0`, `info` = R+0xED0.
Car index 0 = player, 1 = rival; the AI's opponent is `(self+1)&1`. `dir` = +1, or -1 when the course is run reversed
(`rev`: course 7: `R+5 == 0`; else the start position is after the goal position, FUN_0013F360; R+5 = direction).

## 1. Frame structure
FACT (car side, from race_driving*.md and FUN_0013E090):
```
world step (walls and car-to-car contact, section 7) on last frame's poses; sets car+0x18F1
FUN_0013E090: slipstream car+0x96C for every car (7.3), then for i in 0..n-1: FUN_001708C0(car i)
              = input struct *(0x4CA170+i*4) -> FUN_001709A0, FUN_0016CF00 (10 substeps), FUN_00171430
driver update FUN_001BB820 (per driver, not inside 13E090) -> FUN_001BB250 writes the input struct
```
The AI sees the state after the last physics step. Driver update before the physics of the same frame: SEEN (pr8: the input of frame s follows
from the state s - 1; with it the rival starts at the same time as in PCSX2_ref and is 0.45 m instead of 1.14 m off after the first corner). The world step comes first, then the slipstream, then the cars (SEEN, bit exact).
FUN_001BB250 (FACT): zero the input {f32 throttle, brake, steer, aux; u16 buttons; u8 type}. Only for driver state
(byte drv+0x1510) 8, 6 or 5; a human (flags&2) reads the pad, an AI (flags&4) calls:
| state | function | meaning |
|---|---|---|
| 5 | FUN_001C4300 | countdown: engine revving script (GUESS: countdown; a pad driver in 5 can open the pause menu) |
| 6 | FUN_001C3700 | racing |
| 8 | FUN_001C30F0 | stopping (brake + handbrake, steers along the road). GUESS: after the result |
Other states: input stays zero. State changes are queue events of the race rules (OPEN, see go_pass).
Then the values are packed to pad bytes and decoded again (FUN_001BD620) before physics sees them:
```
t = trunc(throttle*255); b = trunc(brake*255); x = trunc(aux*255); s = trunc(steer/2*255 + 128)
buttons &= 0x7FC3;  |= 4 if t, 8 if b, 0x8000 if x, 0x10 if s < 128, 0x20 if s > 128
throttle = t/255; brake = b/255; aux = x/255; steer = clamp((s - (s <= 128 ? 128 : 127))*2/255, -1, 1)
```
The AI keeps its own unquantised output in A (section 3.10); only physics gets the quantised one.
**Steering type** (FACT): states 6 and 8 set type = 2, so physics uses the analog path FUN_00166840
(`C+0x124 = 0; C+0x128 = sin(x*spec+0x144)/sin(spec+0x144)`, no ramp; lock L = M in race_driving_stage2.md 3.1).
The port's car_physics has only the digital path: it must be added. aux = handbrake (phys+0x138).
The AI never sets shift buttons (0x1/0x2). The rival's gearbox is automatic: FUN_003605C0 sets record+0x6A4 = 1
and phys+0x8D9 = (record+0x6A4 != 0), 1 = automatic (the player's setup overwrites it with the MT choice). Buttons used: 0x200 reverse throttle (L1), 0x100 passing light, 0x4000 light toggle.

### 1.1 Driver init (FUN_001BBC90 region, FUN_001C2D20, FUN_001C46D0)  FACT
AI when car record byte +0x6A0 has none of bits 0x01, 0x80, 0x10, 0x20 (the rival's is 2). All of A zeroed; then
`A+0x0C = own index; A+0x94 = 1.0; A+0x98 = 0.2; A+0x7C = (index == 1) ? info+0x24 : 0` (ability bits, section 6);
`A+0x80 = info+0x20` (rival number); `A+0xA8 = (A+0x80 == 0x45) ? 2 : 0` (line mode); `A+4 = A+8 = 0` (segment indices).

## 2. Line data

### 2.1 AI line file (FACT, format checked on disc)
TOC index = `u32 [0x3B22E0 + course*8 + dir_flag*4]` (course R+4, dir_flag R+5; 0xFFFFFFFF = none). Entries 19741..19782,
loaded by driver 0 into `*0x4C9758`; pointers: header 0x4C9768, points 0x4C9760, segments 0x4C9770.
```
+0x00 "AI", u16 5;  +0x04 u32 N points;  +0x08 u32 S segments;  +0x0C f32 REF (about 3.75);  +0x10 8 bytes unused (OPEN)
+0x18 u32 point[N]:  speed = bits 0..9 (km/h);  lat = bits 10..19 / 1000 (0..1 across the road);  grip_ref = bits 20..31 / 1000
then  segment[S], 0x20 bytes: u8 type (1, 2 = corner of either hand, 3 = straight); +4 i32 start; +8 i32 end (course indices);
                              +0x10 f32 corner angle (deg, signed);  +0x14 i32 apex course index (corners; < 0 none)
```
Point k belongs to course index 2k: `k = clamp(idx/2 (toward zero), 0, N-1)`.
Reversed course: segment types 1 and 2 swap (`eff(type)`); type 3 unchanged.
Segment tracking (FUN_001C7750): from the last segment, step -1 if idx < start, +1 otherwise, until start <= idx <= end.

### 2.2 Road lines (FUN_001923E0, object 0x3F8680 = TOC 14190)  FACT
`line(type, idx)`: idx = course index (global; converted to (section, offset) with the per-section counts).
type 3 and 0 = centre line, 1 = edge at lateral 0, 2 = edge at lateral 1; 7 = centre + 1.5 m toward edge 1,
8 = centre + 1.5 m toward edge 2. Raw/packed variants are handled inside (port: course_table.h).
`P(i)` below = line(3, i).
Racing-line point of table entry k (used by 3.5):
```
e1 = line(1, 2k); e2 = line(2, 2k); w = |e2 - e1|;  m = clamp(2.0/w, 0, 0.5)
point = e1 + (e2 - e1) * clamp(point[k].lat, m, 1 - m)          (at least 2 m from both edges)
```

### 2.3 Car fields the AI reads (written by FUN_00171430)
| field | content |
|---|---|
| +0x17B0.. +0x17E0 | 4 corners of the collision box at the height of the origin; +0x17B0/+0x17C0 the front pair |
| +0x17F0 | middle of the front side of the box, same height |
| +0x1810/+0x1818 | x/z of the body origin (rb+0xD0; the centre of mass is rb+0x10) |
| +0x1830 | (cos, 0, sin) of the travel angle +0x1878; +0x1840 the same of the heading; +0x1850, +0x1860 road direction vectors (GUESS) |
| +0x1870 | max steer angle in degrees (spec, FUN_00172C10) |
| +0x1878 | travel direction, deg = wrap((heading + slip(+0x6C))*180/pi); slip from the velocity and the pose AFTER the step (FUN_0016C750) |
| +0x1880 / +0x1884 | yaw rate in deg/frame = -omega_y*3/pi / previous frame |
| +0x1890 | road width (m); +0x1894 lateral position 0 (edge 1) .. 1 (edge 2) = abs(projection)/width^2, both edges taken at the course index (no interpolation) |
| +0x18A8 | race distance = 3D length of the centre line from the start line (the race length is measured the same way); +0x18B0 speed km/h; +0x18B4 previous |
| +0x18C0 | course index (steps of 2.5 m) |
| +0x18F0 | light/flag bits (1, 2, 4 = passing light); +0x18F1 contacts: 1 = car, 2 = wall, 4 = other |

## 3. State 6: FUN_001C3700

### 3.1 Top
```
input = 0; type = 2
if car+0x18F1 & 1: A+0 += 1
if recovery(3.2) == 0:  if AI file loaded: follower(3.3-3.8) else simple_follower
if buttons & 0x100: if A+0x8C < 1 { A+0x8C = 60; A+0x88 += 1 } else buttons &= ~0x100        (one flash per second)
# keep away from the edge
if !(A.flags & 0x1000) && !(buttons & 0x200):
    y = clamp(car+0x1894, 0, 1);  m = (y > 0.5) ? 1 - y : y;   d = car+0x1890 * m      (metres to the nearer edge)
    if steer*(y - 0.5)*(rev ? -1 : 1) > 0 and d < 3:  steer = (d >= 2) ? steer*(d - 2) : 0
if car+0x134 > 0.5: buttons |= 8
clamp throttle/brake/aux to 0..1, steer to -1..1
A+0x28 = steer; A+0x20 = throttle; A+0x24 = brake; A+0x2C = aux; A+0x30 = buttons; A+0x50 = car+0x1894
decrement if > 0: A+0x6C, A+0x68, A+0x84, A+0x8C
```
Simple follower FUN_001C2AA0 (no AI file): `steer = 0.4 * angle_to(P(idx + 4*dir)) / car+0x1870`;
throttle 1 below 50 km/h, else `cruise = E/(E+1)`, E = car+0x12C4 (= spec+0x614, engine brake scale).

### 3.2 Stuck recovery (FUN_001C2DB0); runs instead of the follower while active  FACT
```
if !(A.flags & 0xE):
    c = car+0x18F1 & 3
    if c: A.flags |= 0x1000
    if c and speed < 10:  A+0x60 += 10
        if A+0x60 > 50:  wall only (bit 1 value 1 clear): flag = car+0x1894 < 0.5 ? 4 : 8;  car contact: flag = 2
                         A.flags |= flag; A+0x64 = 0; run again (now recovering); return 1
    elif A+0x60 > 0: A+0x60 -= 1
    return 0
s, far = (flag 4: -1, lat >= 0.5);  (flag 8: +1, lat <= 0.5);  (flag 2: 0, false);   if rev: s = -s
ang = flag 2 ? 360 : |angle(car+0x1860, car+0x1840)| (deg)
if ang < 20 or (u32)A+0x64 > 60 or far:
    brake = 1; aux = 1; if speed < 5: A.flags &= ~0xE, A+0x60 = A+0x64 = 0;  A+0x64 = 180
else: buttons |= 0x200; steer = s; A+0x64 += 1
return 1
```

### 3.3 Follower FUN_001C1200: setup
```
seg = track(A+4, idx); if changed: A.flags &= ~0x3000 (0x1000 and 0x2000);  cars = R+0xD80;  drift = (A+0xB1 != 0)  (stays 0)
if cars == 2: oseg = track(A+8, opp idx);  G = gap(3.4)  else G = {state 4, gap 0}
p = prepare(3.6)          # p.speed_factor, p.frac, p.dir, p.rev, p.before_brake, p.drift, p.boost
if A+0xA8 == 2:  if -30 < G.gap < 0: p.speed_factor *= 0.85
else: p.drift = 0
if course == 11 and seg == 94 and R+5 == 0: p.speed_factor *= 0.9
```
Line mode A+0xA8 (0 start, 1 moving over, 2 racing line):
```
if != 2:  if seg changed and old seg != 0: = 1
          if car+0x18F1 & 3: = 2
          else: a = idx - (dir>0 ? 0 : 2);  Q = lerp(racing_point(k(a)), racing_point(k(a+2)), p.frac)
                if dist_xz(car, Q) < 0.5: = 2
```

### 3.4 Opponent relation (FUN_001C64D0 / 6600)  FACT
```
G.gap = self.dist - opp.dist (positive = AI ahead);  G.opp = opp car
G.state = 4, gap 0 by default.  If self.dist == 0: state 0, gap -5.  Else only while both distances are non-zero and < race length:
    state = gap < 0 ? 0 : (R+7 == 1 and !(opp+0x18F0 & 1)) ? 4 : 1
    G.flashed = (opp+0x18F0 & 4) and cone(self, opp);   G.behind_opp = cone(opp, self)
then refine:  state 0:  state = 4; if -gap < 20: (-gap < 7.5 ? state = 2 : if self.speed > opp.speed: state = 0)
              state 1:  state = 4; if  gap < 20: ( gap < 7.5 ? state = 3 : if opp.speed > self.speed: state = 1)
cone(X, Y): v = X.body_pos(rb+0xD0) - Y+0x17F0 (y 0); d = dot(normalize(Y+0x1840, y 0), v);
            true if 0 < d < 50 and angle(fwd, v) < atan2((2d/50 + 1)*2.5, d) in degrees        (X is ahead of Y)
```
So 0 = closing from behind, 2 = just behind, 1 = opponent closing from behind, 3 = opponent just behind.

### 3.5 Target point and steering (FUN_001C6C70, FUN_001C6900, FUN_001C6390)
```
if mode == 2 (FUN_001C6900) [asm]:
    v = max(30, speed);  L = 0.6*(v/3.6) + 5*p.frac;  s = trunc(L/5);  f = (L - 5 s)/5
    if idx + 2*dir outside [0, total): target = 0, angle = 0
    A = racing_point(k(idx + 2*dir*s));  B = racing_point(k(idx + 2*dir*(s+1)))
    p.line_heading = atan2(B.z-A.z, B.x-A.x)*57.29578;   T = A*(1-f) + B*f
elif raw segment type == 3:          # parallel to the centre line, keep the offset
    i = idx + dir
    A = lerp(P(i), P(i+dir), p.frac);  B = lerp(P(i+2dir), P(i+3dir), p.frac);  T = car_pos + (B - A)
else: T = P(idx + 3*dir)
```
Rate limit (only if !(flags & 0x1000) and A+0x4C == 1.0): `step = speed/3.6/60*1.2`;
if |T - A+0x40| > step: `T = A+0x40 + step*normalize(T - A+0x40)`. Then A+0x40 = T, A+0x4C = 1.0 (flags & 0x1000: A+0x4C = 0 first).
angle_to(T) [asm FUN_001C6390]:
```
d = sqrt(dx*dx + dz*dz);  t = d / (max(speed,10)/3.6) * 0.2
pred = wrap180(car+0x1878 + t*(w*60 + (0.5*t*(w - w_prev))*60))          w = +0x1880, w_prev = +0x1884
angle = wrap180(atan2(dz, dx)*57.29578 - pred)
```
Gain A+0x94 (FACT [asm]): `sf = p.front_slip`; if sf != 0 and mode == 2: `A+0x94 += |sf| > 0.3 ? -0.1 : +0.1`;
else A+0x94 = 0.4.  Clamp 0.1..2.0.   `steer = A+0x94 * angle / car+0x1870`.

### 3.6 Prepare (FUN_001C4770)  FACT
```
p.rev, p.dir
lat = FUN_00192080(idx, car+0x1810)          # fraction along the current 2.5 m step (projection on the edges)
p.frac = lat*0.5 (+0.5 if idx odd);  if rev: p.frac = 1 - p.frac, and p.lat = 1 - lat (else p.lat = lat)
p.before_brake: eff type 3:  e = (rev ? seg.start : seg.end) - 2*dir;  = rev ? e < idx : idx < e
                corner:      apex = seg+0x14;  = apex < 0 ? true : (rev ? idx < apex+4 : apex-4 < idx)
p.layout = car DB byte +0x76 (0 FWD .. 4 = 4WD; race_driving_stage2.md 14)
if speed > 10:  p.front_slip = (car+0x2B4 + car+0x424)/2   (rear: +0x594/+0x704), else 0
                p.rear_slip2 = |car+0x598 + car+0x708|/2  (and front analogue); weighted by layout (only the front slip is used below)
if A+0x7C & 8: p.drift = 0 elif p.drift == 0: p.drift = drift_allowed(FUN_001C85A0)
ref = point[k(idx)].grip_ref
# speed scale of this car against the car that recorded the line (FUN_001C5330) [asm]
mu = 0.25*sum_i( tyre_i(+0x60) * car[+0x264 + 0x170 i] ) * car+0x970
base = sqrt(mu)/ref                                       # note: sqrt first, then divide
r = sum_i( hypot_xz(wheel_i(+0x250+0x170 i) - rb+0x10) ) / rb+0x164
p.speed_factor = base * (0.4 * (car+0x44 * r / REF) + 0.6)
f = info+0x2C;  if G.gap < -15 and f <= 1: f = 1
p.boost = 1
if f > 0.01: p.speed_factor *= f;  if f >= 1: p.boost = f
p.boost *= 1.1764705
p.speed_factor *= (G.gap > 1.0) ? 0.8 : 0.85
```
drift_allowed (with cars == 2): no if G.state is 2 or 3, or gap < -10, or (gap < 5 and !(A+0x7C & 0x20)). Then: eff type 3:
no if seg[k+dir] is also straight or |its angle| > 50; corner: no if |angle| > 50. Else yes.

### 3.7 Overtaking, edge probe, speed
**Passing (only cars == 2)** (1C1200 + FUN_001C54C0):
```
if G.gap > 5 or G.gap < -10:  if A+0x6C < 1: A.flags &= ~0xC0; A+0xAC = 0
if G.state in {0,2} and -10 < G.gap < -1:   A+0xB0 = pass()
else:  A.flags &= 0xC0            # EVERY other flag is wiped, every frame (0x1000, 0x800, 0x10, drift, weave bits)
       if A.flags: A+0xB0 = pass()   else A+0x70 = A+0x74 = A+0x78 = A+0xB0 = 0; skip the rest
after pass(): A.flags |= 0x40; if A+0x6C == 0: A+0x6C = 30;  angle = angle_to(T)
(pass() returns 0, 2 or 3; the branch "== 1" that counts A+0xAC up to flag 0x80 is therefore never taken)

pass():                                       # o = opponent, T = target of 3.5 (may be replaced)
  e1 = line(1, o.idx), e2 = line(2, o.idx), n = normalize_xz(e2 - e1)
  d1 = min(10000, |dot(c - e1, n)| over o's 4 corners c);  d2 = the same from e2
  if gap <= -3 and hit(T): A+0x78 -= 1  else A+0x78 = 30        # hit: FUN_001C5D20(point, own car, o corners)
  if A+0x78 >= 0: A+0x70 = A+0x74 = 0; return 0
  t = A+0xB0                                                    # side of the last frame
  if t < 2:  t = 3; st = raw type of segment oseg;  if st == 3: if d2 < d1: t = 2;  elif st == 1: t = 2
  side = (t == 2) ? 1 : 2
  if |gap| < 6.5:  side = o.lat(+0x1894) < self.lat ? 2 : 1
  S1 = e1 + n*d1*0.5;  S2 = e2 - n*d2*0.5        (x, z; y = opp corner 0 y)
  if A.flags & 0xC0 and ((side==1 and d1 > 0.5) or (side==2 and d2 > 0.5)):  T = S_side; return side+1
  if side == 1 and ((d1 > 1 and !hit(S2)) or (A+0x70 < 30 and d1 > 0.5)):  T = S1; A+0x70 += 1; A+0x74 = 0; return 2
  if side == 2 and ((d2 > 1 and !hit(S2)) or (A+0x74 < 30 and d2 > 0.5)):  T = S2; A+0x74 += 1; A+0x70 = 0; return 3
  if side == 2 and d1 > 1 and !hit(S2): T = S1; A+0x70 += 1; A+0x74 = 0; return 2
  if side == 1 and d2 > 1 and !hit(S2): T = S2; A+0x74 += 1; A+0x70 = 0; return 3
  A+0x70 = A+0x74 = 0;  T = d2 < d1 ? S1 : S2;  return side+1
```
(Every hit() other than the timer's gets S2, also where S1 is taken: as decompiled.)
hit(P) [SEEN, bit exact]: way = (P - own +0x1810) * 100, not normalised; true if one of the segments front corner +0x17C0 -> + way, front corner +0x17B0 -> + way,
own +0x1810 -> P meets (x, z) one of the 4 sides of the outline of the opponent.

**Edge probe** (FUN_001C77F0), if (info+0 != 4 or p.drift) and (gap > 5 or cars == 1 or p.drift):
```
two segments from corners +0x17B0 and +0x17C0, length speed/3.6 m along +0x1830; intersect with edge lines 1 and 2
(FUN_001C7C30, from idx - 2dir - dir to idx - 2dir + dir*(trunc(v/2.5)+4));  b = -0.01 (first corner nearer hit),
+0.01 (second), 0 (none)
A+0x90 = b == 0 ? 0 : (A+0x90*b < 0 ? b : A+0x90 + b);   bias = A+0x90;   if bias != 0: p.speed_factor *= 0.9
```
(bias is added to steer in mode 2; bias > 0.2 sets aux = 1, throttle = 0.)
**Speed and pedals** (FUN_001C00C0). `avg(i) = mean of speed of points k(i-4), k(i-2), k(i), k(i+2), k(i+4)`.
Returns p.target (used by drift_control): Vc on the returns inside the braking block and on its cruise return, else V.
```
v0 = avg(idx)*(1 - p.frac) + avg(idx + 2*dir)*p.frac;  if v0 <= 10: v0 = max(10, avg(idx + 4*dir))
V = v0 * p.speed_factor          (target, km/h)
limit = V;  throttle = brake = 0
if p.before_brake and |input.steer| < 0.1:                       # braking for the next part (steer of 3.5, before bias)
    e = (p.rev ? seg.start : seg.end) - 2*dir
    Vc = p.speed_factor*avg(e)*0.9;    D = |(1 - p.lat) + (idx - e)| * 2.5 + 2.5        (m)
    if p.drift: Vc += 10
    elif eff(seg[k+dir].type) != 3: Vc *= clamp((|seg[k+dir].angle| - 30)/30*0.3 + 0.7, 0, 1);  limit = Vc
    a = |(spec+0x1D0*spec+0x108 + spec+0x2E0*spec+0x10C)*1.5|                 (N; spec+0x108/10C: OPEN)
    tr = D / (speed/3.6/60)                       (frames to the point)
    tb = ((speed - Vc)/3.6) / (a/car+0x44) * 60 / 0.5        (frames needed to brake)
    must = tr < tb and speed > Vc + 2 and speed > limit
    if D > 20:  if must: throttle = 0; if A+0x24 == 0: brake = 0.5, return
                         if speed - Vc <= (prev_speed - speed)*tr: return (brake 0);  brake = A+0x24 + 1/6; return
                limit = 1000
    else:       if must: throttle = 0; if (seg.end-seg.start)*2.5 > 5 and A+0x24 == 0: brake = 0.2;  return
                if speed > Vc: throttle = cruise; return
                limit = 1000
if A+0xB0 == 1: A+0xB0 = 0; throttle = 0; return
if speed > limit + 1:      throttle = A+0x20 - 0.1;  brake = A+0x24 + 0.1     (double arithmetic for +0.1; GUESS: add)
elif speed > limit*0.95:   throttle = cruise;        brake = A+0x24 - 0.1
else:                      throttle = A+0x20 + 0.1;  brake = A+0x24 - 0.1
clamp both to 0..1
```
(A+0x20/24 are last frame's final values.)

### 3.8 After the pedals (same function, in this order)  FACT
```
clamp throttle 0..1
if mode == 0 and !p.before_brake: throttle = 1; brake = 0; aux = 0
if mode == 2: steer += bias
if p.drift: drift_control (FUN_001BF7C0)  else handbrake_help (FUN_001BFB70)
if mode == 2: tactics(3.9, use = (eff type == 3 and brake == 0))
if bias > 0.2: aux = 1; throttle = 0
if !(A.flags & 0x1000):  h = normalize(P(idx+dir) - P(idx)) . normalize(car+0x1830)        (x, z)
    if h > cos(pi/4):   eff 2: steer = clamp(steer, -0.05, 1);  if !drift: brake = 0
                        eff 1: steer = clamp(steer, -1, 0.05);  if !drift: brake = 0
FUN_001C4E10: forward only, input.brake = 0 once idx is past: course 14 (section 2, off 170), course 17 (section 0, off 520)
if course == 11: for the two points (section 3, off 128), (section 2, off 190) as index g:
    if min(g-15dir, g+5dir) < idx < max(...) and speed > 150: throttle = cruise
if both rear wheels are off the ground (car+0x4A1 == 0 and car+0x611 == 0): steer = 0
```
Note: in corners, while the car points within 45 degrees of the road, the brake is forced to 0: braking happens on
straights before them. (FACT from the decompiler; verify in a trace.)
handbrake_help: if (layout == 0, or layout == 4 and tyre_front(+0x64) > 0.6) and throttle <= cruise:
aux = 1 if (steer > 0 and w > 0.2) or (steer < 0 and w < -0.2)   (w = car+0x1880).
drift_control:
```
if A.flags & 0x2000: A.flags &= ~0x600; return
sa = |car+0x6C|*57.29578;  if sa < 1 and flags & 0x600: flags |= 0x2000
if speed > p.target*1.1 or (speed > p.target*0.9 and flags & 0x600):
    R = load1 + load3;  L = load0 + load2                  (car+0x2C4 + 0x170 i)
    if !(flags & 0x400) and A+0x28 < 0 and eff 1:  steer *= 3; throttle = 0; brake = 1
        if R*2 < L or (R*1.5 < L and flags & 0x200) or sa > 10:  steer = -1; aux = 1; flags |= 0x200
    if !(flags & 0x200) and A+0x28 > 0 and eff 2: mirrored (steer = +1, flag 0x400, L and R swapped)
elif flags & 0x600: flags |= 0x2000
aux = clamp(aux, A+0x2C - 0.1, A+0x2C + 1.0)
```

### 3.9 Tactics and catch-up (FUN_001C09F0; `ab` = A+0x7C, `g` = G.gap)  FACT
```
P = p.boost;  cap = 1.3*P;  mult = 1.0
if G.flashed: A+0x84 = 60
if g > 2: A+0x68 = 0; A+0x88 = 0; flags &= ~0x10
if g < -2: if !(flags & 0x10): A+0x68 = ((( (int)(speed*10) % 10) >> 1) + 1)*60
           flags |= 0x10
if g < -70: flags |= 0x800;   if g > -50: flags &= ~0x800
if flags & 0x800 and R+0xF38 == 0: mult = 1.3; P *= 1.3
if flags & 0xC0: mult *= 1.1
if flags & 0x10 and ab & 0x2000: k = R+0xF38 == 0 ? 1.2 : 1.05;  mult *= k; P *= k
if A+0x68 > 0 and ab & 0x1000: throttle *= 0.8
if ab & 0x20000 and R+7 == 1: if g >= -10: if g > 2 and !(car+0x18F0 & 1): buttons |= 0x4000
                              elif car+0x18F0 & 1: buttons |= 0x4000
if ab & 0x8000 and g > 10 and use: weave
if ab & 0x10000 and G.state in {2,3} and use: steer += clamp((lat_self - lat_opp)*2*min(1, g+0.5), -0.5, 0.5)
if G.behind_opp and g < -10: if ab & 0x400 and A+0x88 < 3: buttons |= 0x100;   if ab & 0x800: buttons |= 0x100
if A+0x84 > 0:  ab & 0x40: throttle *= 1.5;  0x80: throttle = 1, mult *= 1.2;  0x100: throttle *= 0.9;
                0x200: throttle *= 0.5;      0x4000 and use: weave
car+0x974 = clamp(mult, 1.0, 1.3)                        # engine power multiplier
car+0x970 = P < 0.8 ? 0.8 : min(P, cap)                  # grip multiplier
weave: if !(flags & 0x100): if lat < 0.6: steer -= 0.1  else steer += 0.1, flags |= 0x100
       else: if lat > 0.4: steer += 0.1  else steer -= 0.1, flags &= ~0x100
```
No random numbers are used anywhere in this chain (FUN_00122B28 is fabs); the "variation" comes from speed digits.

### 3.10 A (drv+0x10)
+0 car contacts, +4/+8 segment own/opp, +0xC index, +0x10 flags, +0x20..0x30 last throttle, brake, steer, aux, buttons,
+0x40 target, +0x4C valid, +0x60/64 stuck, +0x68 timer, +0x6C pass hold, +0x70/74/78 pass, +0x7C ability, +0x80 rival,
+0x84 flashed timer, +0x88/8C flash count/cooldown, +0x90 edge bias, +0x94 gain, +0xA4 countdown, +0xA8 line mode,
+0xAC, +0xB0 pass side, +0xB1 (always 0). Flags: 1 launch; 2/4/8 recovery; 0x10 opp ahead; 0x40/0x80 passing; 0x100
weave; 0x200/0x400 drift; 0x800 far behind; 0x1000 touched; 0x2000 drift done (see the wipe in 3.7).

## 4. State 5 (countdown, FUN_001C4300) and state 8 (FUN_001C30F0)  FACT
State 5, `r = car+0x8C0 / car+0x11B0` (engine speed / redline):
```
if ab & 2:    if !(flags & 1): thr = 1; if r > 0.9: flags |= 1
              else: thr = 0; if r < T[(u32)car+0x8C0 % 6]: flags &= ~1        T = {0.7,0.7,0.7,0.6,0.6,0.5}
elif ab & 4:  r > 0.901: thr = A+0x20 - 0.05;  elif r > 0.9005: - 0.005;  elif r >= 0.89: A+0x20;  elif r >= 0.88: + 0.005;
              else 0.7                                        (double compares; strictness GUESS)
else:         A+0xA4 += 1; thr = (old value > 150) ? 1 : 0
brake = steer = aux = 0; clamp; A+0x20 = thr
```
State 8: throttle 0, brake 1, aux 1, type 2; point P(idx + 5*dir) (course 8: P(0));
`steer = clamp((speed-10)/50, 0, 1)*0.4*angle_to(point)/car+0x1870`.

## 5. Same physics as the player  FACT
The rival is a normal car object updated by the same FUN_001708C0 / FUN_0016CF00 with 10 substeps; no distance-based
simplification was seen. Differences: spec built from the rival record (rival+0x4C setup, FUN_003273F0, record kind
+0x6A0 = 2; tyre compound by weather, race_driving_stage2.md 14; exhaust level), automatic gearbox, analog steering,
input from the AI, and the multipliers:
| field | written by | effect |
|---|---|---|
| car+0x96C | 7.3, every car | scales aero drag (FUN_0016AA50; port uses constant 1) |
| car+0x970 | AI, mode 2 only | tyre grip (FUN_0016B8B0, `grip = C+0x970 * ...`); init 1.0, keeps last value |
| car+0x974 | AI, mode 2 only | on-throttle engine torque (FUN_0016B3C0: `C+0x974*Tmax*thr - engine braking`); init 1.0 |
With the default P = 1.176 the rival has 17.6 % more grip than its parts give, as soon as it is on the racing line.
Set-up of a rival's car (race entry +0x6A0 bit 2; FUN_00172D40, FUN_00170D80), all checked against a memory dump:
- the height offset of the centre of mass, DB+0x34, is scaled by 0.8;
- the disc fade limit is DB+0x128 (the maximum) instead of DB+0x12C;
- the grip of every road kind is grade(road) * factor[kind 0] * wet, with another 0.95 for the loose kinds 1 and 8;
- the collision box comes from the second detail level of the body model.
ABS/TCS bytes (+0x959/+0x95A) come from the record as for the player (values for rivals OPEN).

## 6. Difficulty parameters (rival record, TOC 3101 + 0x184*n)
FUN_00327940(info, rival n, _, time, hard, _) fills `info` (callers 2704C0, 270B70, 2711F0, 2715D0, 2D9CC0, 2FC760;
which one a conquest battle uses: OPEN). Setup of the rival car = rival+0x4C (seen in 2711F0 / 2FC760 / 2D9CC0).
| info | from | use |
|---|---|---|
| +0x00 (R+0xED0) | rival+0x30 (0..4, kind of battle) | 4: edge probe off unless drifting |
| +0x20 (R+0xEF0) | n | 69 starts in line mode 2 |
| +0x24 (R+0xEF4) | rival+0x180 (18 bits used) | ability bits `ab` |
| +0x2C (R+0xEFC) | f32 rival+0x10 if time is 0 or 3, else +0x14; 0..1.12 | speed factor f (3.6); 0 = none (about 1/3 of records) |
| +0x68 (R+0xF38) | argument `hard` (0 in the calls read) | if != 0: f = (f or 1)*0.8, and the boosts of 3.9 are smaller / absent |
R+6 = time = FUN_0022A200(course, save+0xCD8) (GUESS weather/time), R+7 = save+0xD14 (GUESS night).
Catch-up is all in 3.6 and 3.9 (speed x0.85 / x0.8, f >= 1 when far behind, grip and power boosts). Note the wipe of
3.7: flag 0x800 is re-set only while gap < -70 (no hold until -50), and the 0x10 timer reloads every frame. Ability bits
are read where 3.6, 3.9 and 4 show them; bits 1 and 0x10 have no reader seen. The player gets only slipstream.
The rival's collision body also gets +0x10C = 1 (FUN_00170B60; effect OPEN).

## 7. Contact and slipstream

### 7.1 When (FUN_00329830 region)  FACT [asm]
World step FUN_00159000 -> FUN_00158960(dt, world 0x3F2730) once per frame with dt = 1/60; dt = 0 (no car-to-car, walls
still done) with one car or when a car record has +0x6A0 & 8 (ghost).  Order inside: update car boxes; car pairs
(FUN_001586A0, only if dt != 0); wall step FUN_00157340 per car; apply car-pair impulses; clear.  Then per car:
car+0x18F1 = contact bits from the contact list body+0xE4 (other body with category < 0x1000000: bit 1; high category:
bit 4; no other body (wall): bit 2).

### 7.2 Pair solver  FACT unless said
```
up to world+0xC iterations:
  for each pair due (next time = now + (|ci - cj| - ri - rj)/(spd_i + spd_j), FUN_0015C3C0):
     narrow phase FUN_0015C830: swept-sphere test, then convex box contact with time of impact (FUN_0015E280, TOI < 1.01),
     else penetration along the centre difference (FUN_0015E340, up to 3 passes)   (box against box: 7.2.1)
     result: point q (+0x00), impulse normal n (+0x10), push direction m (+0x20), depth (+0x30)
     response FUN_0015C500(depth + 0.01); then both cars do the wall step and get their pre-test positions back
  if any pair hit: every body: pos += body+0x120 (summed push) * body+0xC0..0xC8 (cars 1, 0.25, 1); else stop
response: push: A moves +m*depth*MB/(MA+MB), B -m*depth*MA/(MA+MB)     (M = rb+4; a fixed body takes none)
          va = rbA.v(+0x20) + rbA.omega(+0x60) x (q - rbA.pos(+0x10)); vb likewise;  c = -dot(va - vb, n)
          if c > 0: j = c / (rbA+8 + rbB+8 + dot(n, (Ia^-1 (ra x n)) x ra + same for B)) * 1.1      (restitution 0.1; no friction)
          (rb+8 = inverse mass, rb+0x1A0 = inverse inertia tensor)
          body A: J = +j n at q, body B: -j n;  body+0x90 = per component the value of largest magnitude over contacts (not a sum);
          body+0xA0 += r x J; body+0xB0 += 1
apply (once, end of step): momentum(rb+0x40) += body+0x90;  angular momentum(rb+0x80) += body+0xA0/count * body+0xD0 (cars 0.2, SEEN);
          FUN_0016EC70 (velocities from momenta, spin limit as for walls)
```
The car box is the same as for walls (race_driving_stage2.md 6.2). The player is affected exactly like the rival.

#### 7.2.1 Box against box  FACT (native: `game/box_contact.cpp`)
- No contact while one face has the whole other box outside in both the last frame and this one (FUN_0015DD10, outcodes of FUN_0015D890). The rounds end as soon as
  a face separates the two pushed boxes (FUN_0015DB10).
- Swept corners (FUN_0015F820 -> FUN_0015F8C0, both ways round): the 8 corners of one box in the space of the other (faces at +-1), from the last frame to this one;
  the earliest pass through a face inside the other two axes wins. Point = that corner now, normal = push direction = that face, depth = its way behind the face.
- Penetration (FUN_0015F2B0 -> FUN_0015F390, both ways round) along the unit vector between the centres: the corner inside the other box with the longest way out;
  normal = the face it leaves through, push along the vector. Without such a corner: the pair of crossing edges with the least depth (FUN_0015E900), point = middle of B's edge.
- SEEN: the rival held still beside the road and our car steered into its side (6 contacts in 8 frames): point, normal and depth of the native code are the recorded
  ones (depth within 0.2 mm), the speeds after the first contact within 0.1 m/s.

SEEN (2026-12-30, HAKONE night, two cars, bits of position, speed, steering, throttle and rpm): both cars are equal to the original up to the first contact and
through its first 10 frames; in the next 80 frames with some 25 more contacts between the cars and with the walls they stay within 1 cm. What it took:
- a round with a contact takes the walls too; the cars go back to where they stood and get the weighted sum of the pushes, while the boxes stay pushed;
- the impulse of the pair comes after the walls, on both cars at once, also when a wall was hit in the same frame;
- corners are the transformed corners of the box and the depth is measured to its stored planes (not from centre and half sizes);
- the car of a rival (record +0x6A0 bit 1, copied to body+0x10C) rubs along a wall with 0.75 instead of 1.25;
- before GO only the car of the pad stands on the brake, that of the rival has brake 0;
- steering gain A+0x94 follows the sideways slip (+0x2B4, +0x424), not the slip along the wheel.
SEEN (2026-12-31, VS BATTLE, HAKONE, both throttles held): both cars (position, velocity, momenta, spin) equal the original to the bit for all 870 steps compared, with some
10 seconds of contacts between the cars and with the walls. What it took beyond the list above:
- each box is held in the frame of the other one (object 0x3F28B0): centre = (dot(c, axis) - plane) / half + 1, the corners follow from corner 0 by adding and taking off
  twice an axis (vector unit), and after a push all corners move by the change of the centre (FUN_0015DB80);
- the half sizes are those of the box itself, not the ones derived from its planes (error up to 1e-4 m at coordinates around 1400);
- the depth of a penetration is the length of the way in the world, and directions are normalised by the vector unit (FUN_00142A10), for crossing edges too.

### 7.3 Slipstream (FUN_0013E090, before the physics of the frame)  [asm]
For car s and the other car o, if |v_s| != 0 (rb+0xA0, GUESS = speed magnitude):
```
D = pos_o - pos_s;  d = |D|;  a = dot(D, v_o);
car_s+0x96C = a > 0 ? clamp(1 - (0.2*a*a*dot(v_s, v_o)) / (d*d*d * |v_o|*|v_s|*|v_o|), 0, 1) : 1
```

## 8. Start and countdown
FUN_0013EC20 (FACT): E = course index of the start slot (table 0x3B0A98, entry R+8). `dir` as above.
Two cars, normal battle (no ghost): car i sits at `E - 3*dir - 2*dir*(1 - i)`: car 1 (rival) is 2 indices (5 m) AHEAD
of car 0 (player). Lanes: forward course car 0 = line type 8, car 1 = type 7; reversed 7 / 8 (1.5 m off the centre).
One car or ghost: centre line (type 0), no 2-index stagger. info+0 == 4 (LF): centre line, car 0 at `E - 3*dir - 4*dir`, car 1 at `E - 3*dir`;
info+0 == 3 (FL): the other way round (**FACT**, ported). info+1 == 4 uses no stagger.
Each car then gets 60 physics steps without input (car 0 first, then car 1). Before GO both are held (car+0x958); the
rival runs the rev script of section 4 (state 5) and leaves N as the player does.

## 9. Open items
- Narrow phase (GJK-like solver at 0x3F28B0, FUN_0015DD90 / 15E050 and the virtual solver FUN_00101050); world+0xC count.
- Resolved from a memory dump and the frame trace of rival 1: spec+0x108 / +0x10C hold the brake strengths (1.8 / 1.8); car+0x264 + 0x170 i is
  the grip of the surface under the wheel for the tyre compound (1.04 for the rival, 1.28 for the player on dry asphalt); the rival keeps its own
  tyre compound and level (record+0xC4 = 3). rb+0x164 is the yaw inertia of the body, and the wheel distances of 3.6 are from rb+0x10 (centre of mass).
  +0x1810 is the body origin, not the centre of mass; corner 0 is front, on the side of cross(x, z) > 0. RAM addresses are +0x10 from the ones above.
- R+6, R+7; when the driver states change (table built by FUN_001BC2B0); driver update against the world step.
- Car-to-car contact cannot be reproduced number by number until the narrow phase is read.
- Exact float order in FUN_001C00C0, 1C4770, 1C54C0, 1C09F0 (only partly read in disassembly).

## 10. Native state
`game/rival_ai`, `game/battle`; `--dev-battle RIVAL_ID` starts a race without the menus, `--log-phys` adds one "R" line per frame for the rival.
Rival 1 against the trace (HAKONE downhill, dry, night, the player holding R2 only). V = frame of the trace, GO at 4844:
| V | place | position difference | speed (reference / native, km/h) |
|---|---|---|---|
| 5010 | straight | under 1 cm | 49.13 / 49.13 |
| 5154 | straight | 1 cm | 70.32 / 70.32 |
| 5586 | before the first corner | 12 cm | 112.80 / 112.75 |
| 5730 | in the first corner | 15 cm | 97.55 / 96.27 |
| 5874 | after it | 1.3 m | 116.63 / 114.97 |
| 6162 | second corner | 1.3 m | 86.49 / 87.88 |
The throttle lift, the change to line mode 2 and the extra grip come at the same places. A steering difference of about 0.0001 from the first frames
grows slowly; its cause is not found. Rivals 1, 2, 14, 60 and 353 drive without the reference as a check. Not yet compared: passing, car contact
(own solver, GUESS), tactics.
The physics of a car that runs alone is unchanged (6200 frames, log identical).
