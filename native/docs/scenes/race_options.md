# How the race uses the OPTION settings

Static reading of SLPM_660.22 only; nothing was run. `sys` = FUN_00313B20(0) (offsets: option.md 4).
FACT = read in the code (address). GUESS = inferred.

## 1. MISSION (`sys+0x21D40`, 1 = AT)

### 1.1 Path to the car (MISSION is the "shift assist")
- FACT (tune_up.md 9.3): in TEST RUN, MISSION only sets the default of the shift-assist popup (`scr+0x23C = (sys+0x21D40 == 1)`,
  loads at 0x351D08 and two more in FUN_00351C30, the screen 0x2A).
- FACT (FUN_0034D250, 0x34D448): the TEST RUN race record gets `record+0x6A4 = byte scr+0x23C`.
  GUESS: the popup answer is written to that byte (the write was not located). So AT in TEST RUN = popup YES, which native already
  keeps as `race_.shift_assist` / `r.shift_assist`; use that, not `sys+0x21D40`.
- FACT: `sys+0x21D40` is loaded 19 times in 14 functions (per-mode set-up screens; not all traced).
- FACT: FUN_00170B60 sets `phys+0x8D9 = (record+0x6A4 != 0)`. A scan of 0x160000..0x1C0000 finds +0x8D9 read only by
  FUN_0016CF00 (gearbox call) and FUN_001709A0 (buttons).
- FACT (FUN_0016CF00): FUN_00167C90(phys, p2): AT p2 = 0 (automatic), MT p2 = 1. A car with gear count 1 (spec+0x4F4, CVT) gets p2 = 0 always.
- FACT: the save default is AT (FUN_00157230). The reference save holds MT.

### 1.2 Buttons in AT (FUN_001709A0, FUN_00167C60)
- FACT: SHIFT UP / DOWN edges are ignored: **no manual shifts in AT**.
- FACT: while SHIFT UP or SHIFT DOWN is **held**, `phys+0x8FE = 1` for that frame: no automatic shift (the gear is locked), and the
  low-rev braking clutch rule behaves as in MT.

### 1.3 Shift thresholds (FUN_00168970, computed at car set-up: callers FUN_00166D50, FUN_00167230)
`T[g]` (`phys+0xA38 + 4g`) = driven wheel speed (rad/s) above which gear g changes up. `T[0] = 0`, `T[gear_count] = 103 / r`.
r = radius of the driven tyre (front for layout 0, else rear; spec+0x184 / +0x294 = `wheel_radius_f/r`).

    for g in 1 .. gear_count-1:
      k0 = ratio[g] * final;  k1 = ratio[g+1] * final          // spec+0x61C, spec+0x640: the car's set-up values
      for (v = 0; v < 103; v += 0.02777778):                    // m/s, float accumulation; immediates in the code
        w = v / r;  rpm_frac = w * 9.549296 / max_rpm * k0
        if rpm_frac > 0.95 * redline_frac:            T[g] = w; break
        if eff[g]   * k0 * torque(rpm_frac) <
           eff[g+1] * k1 * torque(w * 9.549296 / max_rpm * k1) * 0.9:  T[g] = w; break
      // no break: T[g] is not written

- `torque(f)` = FUN_00167B20 (native `eval_torque_curve`); constant factors cancel.
- `eff[g]` = spec+0x5DC + 4g, loaded by FUN_00172D40 from the car record at `+0x1C8 + 4g` (same base as the ratios `+0x180 + 4g`
  in `car_physics.cpp`). Not yet in the native `CarSpec`. The meaning "efficiency" is a GUESS.

### 1.4 Rule per frame (FUN_00167C90; everything not listed is identical to MT, i.e. to native `CarPhysics::gearbox`)
Order: held-at-start, reverse, N with both pedals, running shift timer (all unchanged; no automatic shift while the timer runs), then:

    auto = !MT;  hold = shift button held
    w     = mean wheel_omega of the driven wheels (layout 1: rear two; 0: front two; else all four)
    slip  = mean wheel_slip_x (phys+0x2B8 + 0x170*i, previous substep) of the same wheels, skipping values exactly -1; none left: 1
    up    = auto && gear > 0 && !hold && w > T[gear] && clutch == 1 && slip < 0.1
    down  = auto && gear > 0 && !hold && w < 0.8 * T[gear-1] && clutch == 1        // clutch read BEFORE this frame's +0.05

    // clutch
    if brake != 0 && gear >= 2 && rpm_frac <= 2*idle_frac && (MT || hold):  clutch = 0
    else: clutch = min(clutch + 0.05, 1)                                            // in AT braking does not open it

    if (up || (manual_up && gear > 0))            { if gear < gear_count: shift(gear+1) }
    else if (down || (manual_down && gear > 1))     shift(gear-1)
    else ... launch from N, reverse, idle -> N, rolling back -> N, handbrake clutch: unchanged

- `shift()` and the shift times are the same as for a manual change; there is no other timer or hysteresis.
- No throttle or brake condition on the automatic shifts. The downshift has no slip condition.
- In gear 1 `down` needs `w < 0` (wheels turning backwards) and gives N.
- Start: unchanged (N at GO, throttle gives 1st with the launch ramp). Reverse: unchanged (BACK held, below 1 m/s).

### 1.5 Native connection
- `CarPhysics` set-up: add `auto_shift`, `eff[9]`, `T[9]`; compute T where the spec is built.
- `CarInput`: add `shift_hold` (held state, not an edge). `garage_scene.cpp` near the `shift_edges_prev_` lines: in AT do not pass
  `cross_up` / `square_down`. The one-frame delay of the pedals applies (GUESS for the held flag).
- `CarPhysics::gearbox`: the `up` / `down` terms and the clutch condition above.
- HUD: tag 19190 group 2 part 13, frame 19 = AT, 20 = MT (race_start.md 24.4; native `race_hud_state_.mt`). FUN_001F7ED0 shows the
  gear as R / N / digit, or the letter D (frame 16) when the HUD player field +0x1AC != 0 (GUESS: CVT only, not AT).
- Not covered: the CVT ratio code at the top of FUN_00167C90.

## 2. Key map, D/A SET UP, RIGHT ANALOG STICK

### 2.1 Slots
FACT: 26 pairs at 0x395BB0, read by FUN_0014BD40. The value of a function = max of the slots mapped to it (FUN_0022BDD0).
The reference save's map gives exactly the controls of the native `drive_input` (R2 accel, L2 brake, CROSS / SQUARE shift, CIRCLE
side brake, L1 back), which confirms the numbering.

| Slot | Input | Slot | Input |
| --- | --- | --- | --- |
| 0 | SELECT | 10 / 11 | L1 / R1 |
| 1 | START | 12 / 13 | L2 / R2 |
| 2 / 3 | UP / DOWN | 14 / 15 | L3 / R3 |
| 4 / 5 | LEFT / RIGHT | 16 / 17 | right stick left / right (GUESS: axis order) |
| 6 | TRIANGLE | 18 / 19 | right stick up / down (GUESS: axis order) |
| 7 | CIRCLE | 20 / 21 | left stick left / right |
| 8 | CROSS | 22 / 23 | left stick up / down (GUESS) |
| 9 | SQUARE | 24, 25 | nothing |

- FACT: default map is the identity (FUN_0022C190): CROSS accel(8), SQUARE brake(9), TRIANGLE view(6), CIRCLE back(7),
  L1 down(10), R1 up(11), L2 passing(12), R2 side brake(13), L3 light(14), R3 back view(15), START pause(1).
- FACT: the race pad object (FUN_001BE4A0) copies the 26 bytes of `sys+0x21D74 + 0x58*player` when it is built.

### 2.2 To the driving input (FUN_001BDCF0, controller branch)
Function ids are also the bit numbers of the edge and held words (pad object vtable +0x20 / +0x18).

| Value | Source functions | Kind |
| --- | --- | --- |
| steer | right = max(5, 0x15), left = max(4, 0x14); result right - left | analog |
| accel / brake / side brake | 8 / 9 / 13 | analog (pressure) |
| reverse | 7 | held |
| shift up / down | 11 / 10 | edge (MT), held (AT) |
| passing / back view | 12 / 15 | held |
| light | 14 | edge |
| view change / pause | 6 / 1 | from a latched word (pad object +0xC9C) |

Function ids, not slots, choose the curve (FUN_001BF180): 4/5 at 0x3D5474, 8 at 0x3D5450, 9 at 0x3D545C, 13 at 0x3D5468,
0x12 at 0x3D5480, 0x13 at 0x3D548C, 0x14/0x15 at 0x3D54A4. So a remapped button keeps the function's curve.

### 2.3 Options
- FACT RIGHT ANALOG STICK ON (`+0x21DC8 != 0`): accel = max(accel, fn 0x12), brake = max(brake, fn 0x13), i.e. right stick up /
  down with the default map. It adds to the buttons, before the FIR filters. Steering does not change. Default OFF.
- FACT D/A SET UP OFF (`+0x21DC4 == 0`): after curve and FIR, accel, brake and side brake are replaced by 1 if the unfiltered
  curve value was > 0, else 0 (no ramp, no FIR delay). Steering does not change. The standstill brake hold still follows. Default ON.
- GT FORCE (pad type 3) uses the other map object (+0x21D8E) and ignores both options.

## 3. HUD switches

FACT: FUN_001FD520 builds `hud+0x390` once at race start (bit 1 PICT, 2 GUIDE, 4 BAR, 8 METER, 0x10 CAUTION, 0x20 MIRROR).
`course` = race+4; `hud+0x138` = HUD race type (FUN_001FFFB0).
GUESS: TEST RUN is type 10 (race+0xEE4 == 0). Evidence: type >= 10 selects label set 0x13D = 0xD = row 13 (from 0) of table
0x3D6140 = package 19272, which the TEST RUN picture shows; the course gauge is absent there.
Type 9 sets the two-player flag (`hud+0x388` bit 0), so the "type 9 = test run" of race_start.md looks wrong.

| Option | Condition besides ON | Switches (one-player, sheet = HUD instance) | TEST RUN |
| --- | --- | --- | --- |
| METER | none | 19190 root parts 31..36 = groups 1..6 (FUN_001F7ED0): seat view shows 31/33/35, outside 32/34/36; dial faces and needles in FUN_001F4680 | yes |
| CAUTION BAR | hidden in replay (`hud+0x490 == 2`) | 19190 root parts 37, 38, 39 (brake bar, tyre bar, labels) (FUN_001F7ED0) | yes |
| COURSE BAR | course != 8, type != 10 | 19190 root parts 40..44, the vertical course gauge at x 24; car marker moves along 195 px (FUN_001F79B0, FUN_001FA1C0) | **no** |
| COURSE GUIDE | course 8: always allowed; else type < 9; live view | FUN_001F4DD0 (course 8 only), FUN_001F5590 (distance board, 4 digits from hud+0x260), instance id in hud+0x12A (FUN_001FF790) | **no**, except course 8 |
| COURSE PICT | course != 8, not replay | corner arrows, sheet 19193 (FUN_001F6B70 one player, FUN_001F6580 two players) | yes |

- METER OFF hides speed, gear, AT/MT tag, needles and hubs together. CAUTION OFF hides only the two bars and their labels.
- `hud+0x39C` (seat view) is rewritten every frame by FUN_001DAFB0. The mirror (root part 30 = group 0) needs it and BACK MIRROR.
- Two-player HUD (FUN_001F7320) uses other part ranges (METER 6..24, CAUTION 25..30).

## 4. VIEW, CA SIGN, GHOST

### 4.1 VIEW (`sys+0x21D68`)
FACT (FUN_00133290 camera set-up, FUN_00131E30 camera reset): camera mode 0 = seat (value 0, the save default), 1 = behind (value 1),
any other value = 0. The race starts in that view; TRIANGLE (view change) switches afterwards without writing the option.
The reference save holds 1 (behind).

### 4.2 CA SIGN (`sys+0x21D48`: 0 MAN, 1 WOMAN, 2 SE)
FACT: only two readers, both `FUN_001D7510(0xE, 0x60, 0x3C + value)`: notes 60 / 61 / 62 of cue 14, volume 0x60.
GUESS (sound.md: bank 0, port 0, program = cue): bank 0, program 14.
- FUN_001EEFA0 (one-player layouts; callers FUN_001F0F80, 1F1BA0, 1F2880, 1F30D0): when event bit 8 of the player block
  (`+0x144`) becomes set, together with a HUD animation; only when `hud+0x490 == 0` (live).
- FUN_001EE7A0 (two-player layout, caller FUN_001EF7E0): same event, per player.
- Open: what sets bit 8 (GUESS: a section / checkpoint sign of the CA timing modes), and whether TEST RUN ever does. The bank and
  program sample numbers behind these three notes were not resolved.

### 4.3 GHOST (`sys+0x21D5C`)
FACT: FUN_00139CC0 sets the ghost flag, and FUN_0032DEE0 adds the second (ghost) car, only for a race record with flag 8
(`+0x6A0` / `race+0xD70`) and (GHOST ON or DAT_003B1E94 == 4, which ignores the option). These are record / time-trial races.
GUESS: TEST RUN has no such record, so the option does nothing there. Which menu modes set flag 8 was not traced.

## 5. Open
- Where the popup answer is written to `scr+0x23C`; a PCSX2_ref AT run should check 1.3 and 1.4 (thresholds were never compared).
- TEST RUN = HUD type 10 (static evidence only). Corner arrows, caution bar and meter OFF were not seen on screen.
- Course guide drawing (what 4DD0 / 5590 look like), CA SIGN trigger and samples, ghost modes.

## 6. Measured in PCSX2_ref (own car, test course)
- The shift assist question opens on YES when MISSION = AT; only UP / DOWN move its cursor. The answer reaches `phys+0x8D9`.
- AT: thresholds (`phys+0xA38`), upshifts (gears 1..6) and downshifts under braking agree with the native car in position, speed and revs. Straight full braking is unstable: one frame of difference in the pedal decides if the car turns, in both versions.
- The HUD shows the gear number also in AT, with the tag AT.
- After ALL DEFAULT: CROSS accelerates, SQUARE brakes, TRIANGLE changes the view, the race starts from the seat. With METER, CAUTION BAR and COURSE PICT OFF only the car label and the mirror stay.
- Not in the native version: COURSE GUIDE, CA SIGN, GHOST (nothing of the TEST RUN uses them), the ratio of a car without gears.
