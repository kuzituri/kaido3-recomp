# Battle HUD, CONCLUDE banner and battle result (spec for the port)

Read statically from the game code; checked against a RAM dump taken while racing (menu/gpe/ee_05150, p_05150).
Marks: **FACT** (code, or code + RAM), **GUESS**, **OPEN**. Values below are for a 1P SP battle unless said.
Related: go_pass.md sections 5, 6.4, 9 (corrections to it are listed in section 7).

## 0. Objects, scenes, order

| Item | Value | Mark |
|---|---|---|
| hud / race / result objects | *(0x4C97F8) / *(0x4C9700) / *(0x4C97E8) | FACT |
| race descriptor desc | *(0x4C9188) + *(0x3B1E84)*0xFB0 | FACT |
| per-car HUD record | hud+0x140+n*0x124: +0x64 progress ratio, +0xD8 SP, +0xDC trail, +0x100 clock flag/min/sec/ms, +0x120 distance left | FACT |
| motion bank | TOC 19077 (HUD and result sequences; not 19297) | FACT |
| messages | id < 709: TOC 19074; id >= 709: TOC **19076**, entry id-709 | FACT |
| fonts of the race messages | glyph codes index **19070** (22 px) / **19071** (16 px), not 19068 / 19069 (the menu fonts give wrong kanji; 19070 and 19071 are the copies found in RAM) | FACT |
| UI scene type -> TOC | 0 19190, 1 19191, 2 19192, 3 19193, 4 19212, 5 19198, 7 19214, 8 19229, 9 19221, 14 19240, 15 19225, map 19194 | FACT (19194 by geometry) |
| RAM example | ui config bytes res+0x15AC..AF = 0 (ac), 2 (ad layout), 2 (ae popup), 3 (af battle kind) | FACT |

Draw order per frame (parts inside a package draw in reverse part order): countdown (19191, only while the hud flag at
hud+0x3A0 is set) -> 19190 (gauges + S..G bar) -> 19198 (top panel; only when byte hud+0x490 == 0) -> 19192 (wrong way)
-> 19193 (corner arrow) -> 19212 (banner) -> map scene 19194 -> map 3D (line, car markers). The port draws the arrow
before wrong-way (they do not overlap). The result scenes are drawn after the whole HUD. **FACT** (FUN_001FF790,
FUN_001DC090). The rear mirror is not drawn by FUN_001FF790 in an SP battle (its call there is in the branch without
flag 8); it is probably FUN_001FE9F0, called before the HUD (**GUESS**).

## 1. SP panel (19198, FUN_001F3610, every frame)

Sprites 11..14 are 8x8, scale y 0.5. 11/12 are anchored at their right end (x 296, grow left); 13/14 at their left
end (x 344, grow right). Bank 0 = bar, bank 1 = lost-SP trail (drawn under the bar).

| Sprite | Scale x | Mark |
|---|---|---|
| 11 (player) | max(0, SP0*34/12000) | FACT |
| 12 (player trail) | max(0, (trail0+SP0)*34/12000) | FACT |
| 13 (rival) | max(0, SP1*34/12000) | FACT |
| 14 (rival trail) | max(0, (trail1+SP1)*34/12000) | FACT |

Full bar = 272 px. No upper clamp, no colour change, no low-SP blink. **FACT**

### 1.1 Trail (FUN_001DAC50, per car, once per frame), in this order
1. If trail_flag and hud flag bits 0x100, 0x200 both clear: trail -= 44 (48 if flag bit 0x1); if trail <= 0: trail = 0,
   trail_flag = 0.
2. If car byte +0x18F1 has bit 0x02 (this frame): trail += prevSP - SP; trail_flag = 1.
3. prevSP = SP.

Bit 0x02 is set for a contact record whose test (FUN_001581D0) returns 0 = the hit that costs SP (go_pass damage).
The bits are cleared every frame. SP drained by the gap alone leaves no trail. **FACT** (only a wall sets the bit, go_pass.md 5)

### 1.2 Names (only when byte hud+0x490 == 0)
| Text | Message | Mark |
|---|---|---|
| 27 (24,48) player | 0x35E ("%s%s") with msg 0x3EC+desc[0xEE2], msg 0x424+desc[0xEE3] (the two nickname words) | FACT |
| 28 (376,48) rival | msg 0x45C + desc s32 +0xEF0 | FACT |

Both from 19076, style argument 1. RAM: 4, 5, 1 matches the picture.

### 1.3 Gap number and line
Source: race+0x114C (float, metres) = progress(player) - progress(rival), rewritten every frame (FUN_001B63F0).
Negative = rival ahead. No smoothing, no reduced update rate. **FACT**

Line and markers (group at (408,24), local centre x 64), g = clamp(gap, -50, +50):

| Sprite | Property | Value |
|---|---|---|
| 9 (bank 0, anchor x -8), 10 (bank 1, anchor x 0); alpha 0.6 | scale x | g*7/50 (8 px sprite: 56 px at 50 m; a negative value mirrors to the other side) |
| 7 (player marker) | x / anchor x | 64 - g*64/50 / -4 + g*4/50 |
| 8 (rival marker) | x / anchor x | 64 + g*64/50 / -4 - g*4/50 |

**FACT** (from the disassembly).

Number (group at (544,24)): mm = gap*1000. Sprite 0: frame 14 '-' if mm < 0 else 15 '+'; alpha 0 if mm == 0.0.
Sprites 1..5 take |int(mm)| (FUN_001EE070), filled right to left; digit d = frame 4+d, '.' = frame 16; sprite 6 'm'
is static. The point floats: under 10 m "D.DDD", under 100 m "DD.DD", else "DDD.D"; truncation, no rounding. **FACT**

### 1.4 Clock
FUN_001EE300, sprites 20..26, frame 17+digit: min tens, min ones, sec tens, sec ones, ms/100, (ms%100)/10, ms%10.
Player's record (min, sec, ms), clamped at 99'59"999. The race word at race+0x1008 packs bit0 flag, bits1..15 min,
16..21 sec, 22..31 ms. **FACT**

## 2. Course map (top left)

### 2.1 "GOAL n.nn km" (scene 19194, FUN_001F5590)
Runs when hud flags (+0x38C & 8) and (+0x390 & 2), byte hud+0x490 != 2. d = int(player distance left, m).
If d < 10000: v = d/10, point at slot 2; else v = d/100, point at slot 1. Slots 0..3 write sprite 3..0 (right to
left): the point slot gets frame 13, others frame 3 + v%10 and v /= 10. So 1765 m -> "1.76"; >= 10 km -> "12.3".
Digits at (96,88), "km" (48x32) at (104,72), frame (128x128) at (24,72). **FACT**

### 2.2 Map drawing (FUN_00328D20, object hud+0x3C0)

| Item | Value | Mark |
|---|---|---|
| line data | course model TOC from table 0x3C7350[course id] = 18970, 18966, 18976, 18990, 18962, 18964, 19000, 18988, none, 18972, 18994, 18974, 18980, 18996. First sub-model = course line, others = car arrow (HAKONE 18966: line in packets of 50 vertices V3-32 from 0x21C, arrow 11 vertices) | FACT (table), GUESS (packet split) |
| screen origin, box | (24,72), size fields 0x7F x 0x7F; scissored to the box | FACT |
| centre | player position (the player's marker stays in the box centre, about (88,136)) | FACT |
| rotation | view angle = player heading atan2(car[0x100], car[0x108]) - pi/2, wrapped to +-pi; heading up. Flag obj[0x28]=1 (0 would use -pi/2) | FACT |
| world transform | car positions and centre * 0.01 with y = 0. The line model is already in 0.01 units and is drawn with a matrix that has y scale 0 (flat); no other scale | FACT |
| camera | eye (0,16,0), target (0,0,0), up (0,0,-1) | FACT (constants at 0x3C73B0) |
| scale on screen | camera block 0x3F7B40: focal +0x8C = 614.71, +0x90 = 1, +0x94 = 0.9125, eye height 16: x = 614.71*0.01/16 = 0.384 px/m, y = 0.351 px/m (matches the picture: 36 m = 13 px) | FACT (values), GUESS (use of 0x90/0x94) |
| background | untextured quad over the box, ALPHA 0x62 FIX 0x40 = Cd - 64 (with vertex alpha 0x80 input); looks black | FACT (register), GUESS (look) |
| line | colour (0xFF,0xFF,0xFF); thickness comes from the model triangles (about 3 px) | FACT / GUESS |
| frame | thin grey (48,48,48), belongs to the scene sprites | GUESS |
| car markers | arrow model, scale x 0.6, z 0.9, own heading; at most 2; player drawn last (on top) | FACT |
| colours (RGB) | player (0x9F,0x04,0x2A); rival (0x07,0x5A,0x93) | FACT |

## 3. Vertical S..G bar (19190 parts 40..44, FUN_001F79B0; flag +0x390 & 4)
Hidden when byte hud+0x490 != 0. p0, p1 = progress ratio (car+0x18A8 magnitude / race length), clamped 0..1.
Part 44 = track (24,200) 16x224; 40/41 = markers; 42/43 = 16x16 fills scaled vertically (bank 1 / 0).

| Part | Value (1P) | Mark |
|---|---|---|
| 41 player marker | y = 405 - p0*195; x = 24 with a rival, 28 alone | FACT |
| 43 fill | scale y = 12 * p (p = p0, or min(p0,p1) with a rival) | FACT |
| 40 rival marker | y = 405 - p1*195, x from the package (32) | FACT |
| 42 lead segment | scale y = 12*abs(p1-p0); y = 408 - 195*min(p0,p1) | FACT |

## 4. Countdown (hud flag +0x388 & 0x20, FUN_001F8C30)
- Fade from black: n = 20 down to 0, A = min(128, n*128/20). Already ported (race_hud, kFadeLen).
- Count digits 19191 with sequence 27 (len 230); cue 1 every 60 frames, cue 2 at count 210; the bit is cleared when
  the sequence ends. **FACT**
- 19198 (names, "0.000m", clock 00'00"000, bars), the map with "1.77 km" and the S..G bar are shown during the countdown.
  **SEEN** (gp2 p_04700).
- Words on parts 9 / 10 / 11 of 19191: pictures 17 PREPARE, 18 FOR (**SEEN**), 19 STRUGGLE (GUESS); TEST RUN has 30 RUN, 18 FOR, 31 TRIAL.
- The brake lamps of the rival are dark until GO (**SEEN**). Our headlights light the rival through the second car light, which is dark in
  TEST RUN: level 0.25, direction from the rival to our car (FIT), fading with angle and distance (GUESS). The same on our car from a rival
  behind (FL start, rk10 4700: whole screen 27.9 -> 31.3 dB). The beam of
  the other car also lies on the road: same picture and size as ours, strength 0.3 (FIT), added to ours (GUESS): rk10 4700 31.3 -> 37.0 dB,
  gp2 4700 38.1 -> 38.9 dB. OPEN: the light on the car is warm (red and green rise by 19, blue by 0); in gp2 the road ahead of the rival
  rises by 0.28, in the port by 0.13, so the strength may depend on the car.
- Spectators (records without flag 0x200 of the course): square of side `size` standing on the place, picture mirrored, colour 128 = 1 (**SEEN**).
- Native against PCSX2_ref (whole screen, gp2): 4700 37.5 dB, 4800 37.6 dB, 4900 37.0 dB.

## 5. End of the race and CONCLUDE

### 5.1 End event
Race rules (FUN_001B1900) send message 0xB with reason (1/2 = win/lose; 6 special). Handler FUN_001DBE40: if flag
0x200 set, replace with 0x400; init the result object (FUN_001EAC50); reason in {0,1,2,3,6}: clear 0x420, set 0x80
(banner); reason in {3,4,5,7,8} (pause-menu exits): set 0x100; then set 0x40. **FACT**

### 5.2 Banner (19212, FUN_001F5D30, while flag 0x40)
| Item | Value | Mark |
|---|---|---|
| with 0x80 | first frame starts sequence 0x1E on 19212; sprites 0,1 = frames k, k+1; k=2 CONCLUDE (4 if desc+0xEC8==2 and hud+0x139==6; 6 if desc+0xEC8==3) | FACT |
| sequence 0x1E | 60 frames, smoothstep: obj0 scale 2->1 (0..10), hold to 50, ->1.2 (60); alpha 0->1 (0..10), hold, ->0 (50..60). obj1: alpha 1 at 5, hold to 20, ->0 at 50; CLUT bank 0->9 over 0..33 | FACT |
| after it | wait 6 frames, then fade to black: A = min(128, n*128/20), n = 0..21 (counter stops at 21), linear | FACT |
| without 0x80 | wait 70 frames, same fade | FACT |
| suppressed | when *(0x3B1E90) != 0 or hud+0x138 > 9 | FACT |
| automatic brake | not located (go_pass saw the car brake itself) | OPEN |
| leaving | the race screen is NOT left here: the result page runs inside it (section 6) | FACT |

## 6. Result page and popup

### 6.1 State (object res, inside the race screen)
| Item | Value | Mark |
|---|---|---|
| init / update / draw | FUN_001EAC50 at the end event / FUN_001E8300 / FUN_001EB450 (draws only with hud flag 0x800) | FACT |
| when it appears | flag 0x800 is set only by the handler of race message 0xD (FUN_001DBE10, which clears 0x1C2, so the banner flag too). After the banner the sender is FUN_001D81C0 (race screen input; object at screen+0x72c in state 1); FUN_001F5D30 sends nothing | FACT (handler), GUESS (sender), condition OPEN |
| res+0x1574 page | 0 result page, 1 popup (3,4 ranking; 5..8 replay save) | FACT |
| res+0x1578 phase | 0 start sequences, 1 intro, 2 input, 3 outro | FACT |
| confirm | page 0 -> popup; popup: CONTINUE/RETRY/REPLAY leave, item types 3/5 open save pages; cue 5 | FACT |
| cancel | page 0: if res+0x15AC != 3, error cue 8 and nothing else (RAM 15AC = 0, so this case); if == 3 go to page 4. Popup: back to page 0, cue 6 | FACT |
| other cues | 7 cursor move; 8 error (FUN_001D7510(id,0x60,0x3C)) | FACT |

### 6.2 Page scenes: 19214 backdrop, 19240 header, 19225 result, 19229 battle time
| Scene / part | Content | Mark |
|---|---|---|
| 19225 text 10 (196,197) w256 | msg 0x35F ("%s %s") of 0x39E "SP" + 0x363 "BATTLE" (first word by desc+0xED0: 0 0x39E; 1,8 0x369; 3 0x37E; 4 0x38A; 5 0x3A4; 6 0x36B) | FACT |
| 19225 text 11 (52,221) w160 | 0x333 DOWNHILL / 0x334 HILLCLIMB by desc+5 (course desc+4 == 8 uses 0x371) | FACT |
| 19225 text 12 (252,221) | desc+6: 0 0x339 FINE, 1 0x33A RAIN, 2 0x33D SNOW, 3 0x33B CLOUDY, 4 0x33C STORM, 5 0x33E SNOWSTORM | FACT |
| 19225 text 13 (436,221) | desc+7: 0 0x33F DAYTIME, 1 0x340 NIGHTTIME | FACT |
| 19225 sprite 14 (176,268) 400x40 | frame 4 WIN (desc+0xEC9 == 1) else 3 LOSE (kind 3; kind 2: 2 retire, 4 win, 3 lose) | FACT |
| win blink | if 15AD < 5, 15AF in 2..5 and win: sequence 0x2C on 19225, looping, len 44: obj 14 CLUT bank 0->11 (0..22) ->0 (44), linear | FACT |
| 19229 text 4 (48,301) | msg 0x35F of 0x363 "BATTLE" + 0x3A5 "TIME" | FACT |
| 19229 text 5 (328,301) | desc+0xD90 (bit0 flag, 1..15 min, 16..21 sec, 22..31 ms) with format msg 0x3B5; 0x69B "RETIRE" if desc+0xEC8 == 3 | FACT |
| 19240 | day = min(999, desc+0xEE8), month = ((d-1)/28)%12+1, week = ((d-1)/7 & 3)+1 (digit frame 8+d, sprites 9 downwards); weekday sprite 13 frame by (d-1)%7: 0x15,0x19,0x1A,0x18,0x14,0x16,0x17; sprite 12 frame 0x12+(desc+7==1); weather icon sprite 17 by desc+6 | FACT |
| course name | msg 0x2DE + desc+4 (HARUNA 0x2DE, HAKONE 0x2DF) + course-name pack as in go_pass | FACT |
| other | number desc+0xEEC (sprite 10, 4 digits), a texture at the place of sprite 0x15: scene not pinned down | OPEN |
| page 0 sequences (type 2 layout) | no intro or outro sequence is started for page 0 in this layout (FUN_001E71D0 / 001E6A50 case 0): the page appears at once; only the win blink runs | FACT |

### 6.3 Popup (scene **19221**, popup type 15AE = 2)
| Item | Value | Mark |
|---|---|---|
| sequences | intro 0x38 (37 frames), outro 0x39 (17 frames) (table 0x3D5C30, row 15AE) | FACT |
| items | table 0x3D5BC0 row 2: item types 0, 2, 3 | FACT |
| label | type 0: msg 0x36C CONTINUE; 2: 0x39A REPLAY; 3: 0x35F of 0x39A + 0x39C "REPLAY SAVE" (type 1: 0x39B RETRY) | FACT |
| help line | msg 0x6A9 + item type (0x6A9 next phase, 0x6AB play replay, 0x6AC save replay data) | FACT |
| availability | item masked via res+0x1610 (desc+0xEC8 == 3, desc+0xEE4 == 5, no replay buffer) | FACT (bits per item OPEN) |
| layout | help strip y 240; 64x64 icons at x 248/320/392, y 312; text 11 at (192,249) w256 | FACT |

### 6.4 Leaving, music, saving
- CONTINUE: outro 0x39 ends -> flag 0x800 cleared, res+0x1580 = 1 -> race screen sends message 0xE with value
  (2,1) (item type 0) and leaves. Other types: 1 -> 0xE (0,1), 2 -> 0xE (1,1), 3 -> 0xD (0,1), 5 -> 0xD (1,1). **FACT**
- Fade length and music change after CONTINUE: **OPEN**.
- sys (CP, records) is written after leaving the race (FUN_00210BB0); the result page still shows the old values.
  **GUESS** (from go_pass).

## 7. Corrections to go_pass.md
- Gap number: floating decimal point (1.3), not a fixed "3.1" layout.
- Popup package is 19221 (19224 is not used here); BATTLE TIME bar is 19229 (not 19226).
- The result page is part of the race screen, not a separate screen.
- SP bar is linear (34 * SP / 12000 scale): confirmed.
