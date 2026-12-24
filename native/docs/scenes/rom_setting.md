# ROM SETTING (screen 0x25), from TUNE UP (0x2C)

Static study only (Ghidra + package data); never seen running. Supersedes setting.md section 7 where they differ. Marks: FACT (FUN_) = read in code/data, GUESS = inferred, OPEN = unknown. Shared rules (cues, packages helpers, property numbers, mask alpha 1.0 / 0.3, text kinds, help bar, fade) are those of setting.md 1 and 6. All numbers in draw sections are decimal unless `0x`.

It is not a fuel map: it is (a) the ECU "ROM" power-band shift and (b) CUSTOM PARTS: try spare parts on the car, compare torque/power curves in up to 3 memory slots, then fit one. **No money is involved. No DEFAULT button and no R1 help on this screen** (no help package in list 0x3C5BA0).

## 0. Code, entry, objects
ctor FUN_002E2750 (vtable 0x3E29D0), update FUN_002DDA20, OK FUN_002DC070, CANCEL FUN_002DBD60, enter-state FUN_002E1DD0, redraw FUN_002E2520 (table 0x3DBD10), graph FUN_002DF230. Entry condition: setting.md section 0 (`+0xC4 < 2`, DB+0x2E0 != 2), 40-frame fade. (FACT)

Record copies (0xD8 bytes each) held in the screen object; all start from the current car (FACT):
| Name | Where | Meaning | Graph curve |
| --- | --- | --- | --- |
| NOW | scr+0x12C | the car as fitted | 0, red |
| AFTER | scr+0x204 | trial record (hovered part / edited ROM) | 1, green |
| EMU1..3 | scr+0x2DC + 0xD8 k | memory slots | 2..4: blue, orange, yellow |
| committed | scr+0x7D0 | parts chosen so far in CUSTOM PARTS | - |
| fitted | scr+0x564 | copy of the real car (for the part list) | - |

Flags, both indexed by **curve** c = 0..4 (EMU k = curve k+2): `shown[c]` (scr+0x104), `saved[c]` (scr+0x118; so saved[2..4] is scr+0x120..). ctor: shown[0]=1, saved[0]=1, the rest 0, so **all three EMU slots start empty**; icon mask 3; icon cursor 0; selected curve `sel` (scr+0xE0) = 0; graph scale `zoom` (scr+0xDC) = 2.

**Slots live only in screen memory, never in the save** (FACT): leaving CUSTOM PARTS always passes the state-14 "yes", which clears every EMU flag; a new screen object starts empty.

**Save data touched** (RAM only; no memory-card call seen in these handlers): the car record (FUN_00258410 / 00258590) and the spare-part stock (section 4). Writes happen only in state 2 YES and state 11 YES.

## 1. Keys
OK 0x10, CANCEL 0x20, directions by widget (section 2). Outside the widgets (FUN_002DDA20, FACT):
| Key | Effect |
| --- | --- |
| 0x200 / 0x1000 | `zoom` -1 / +1, clamped 0..4, acts in **every state**; the cue (3, or 4 at the end) sounds only in state 0 |
| 0x400 / 0x2000 | `sel` to previous / next curve with shown=1, wrapping 0..4; not in states 11..14 |
| 0x4000 | debug counter, ignore |

0x1000 = R1 (measured elsewhere); 0x200 / 0x400 / 0x2000 = L1 / L2 / R2: GUESS.

Widget behaviour (step functions FACT): **H** = LEFT/RIGHT, **V** = UP/DOWN.
| State | Cursor | Keys and rule |
| --- | --- | --- |
| 0 icons | scr+0xD1 0..1 | H, wrap |
| 1 ROM value | scr+0xD8 | H, step 1, clamp |
| 3 custom menu | scr+0xD2 0..8 | H (icons in one row), wraps, skips masked |
| 4 / 5 part kinds | scr+0xD3 / 0xD4 0..2 | V, wrap |
| 6 part list | scr+0xFC | V, clamp, no wrap |
| 7 SAVE slot | scr+0xE4 0..2 | V, wrap |
| 9 ERASE / 10 PUT slot | scr+0xE4 | V, wrap, skips masked |
| dialogs 2, 8, 11, 14, 16 | scr+0x648 (0 = YES, 1 = NO) | V, wrap (the two buttons) |

Cue: cursor move 3, blocked 4, OK 0, CANCEL 2.

## 2. States (FUN_002DC070 OK, FUN_002DBD60 CANCEL)
Dialog CANCEL (states 2, 8, 11, 14, 16) only moves the answer to NO; the dialog stays. "back" = pop the state stack (cursor kept).
| State | Page | OK | CANCEL |
| --- | --- | --- | --- |
| 0 | icons ROM SETTING / CUSTOM PARTS | 0 -> 1; 1 -> 3 | leave to screen 0x2C with fade |
| 1 | ROM value on the graph | -> 2, answer preset **YES** | back; hide AFTER, sel=0 |
| 2 | confirm ROM change | YES: **write** (4.1), hide AFTER, sel=0, -> 0. NO: -> 1 | answer = NO |
| 3 | custom menu (9 icons) | section 3 | -> 14, answer preset NO |
| 4 | ENGINE PARTS A/B/C | -> 6 with category d3+1 | back (3) |
| 5 | TURBO PARTS (3 kinds) | -> 6 with category d4+6 | back (3) |
| 6 | part list | section 3.1 | AFTER = committed, back |
| 7 | choose slot to SAVE | empty (saved=0): copy, -> 3. Else -> 8, preset NO | back (3) |
| 8 | overwrite? | YES: copy, -> 3. NO: -> 7 | answer = NO |
| 9 | choose slot to ERASE | 3.2, -> 3 | back |
| 10 | choose slot to PUT | 3.2, -> 3 | back |
| 11 | ADJUST? (fit curve `sel`) | YES: **swap parts and write** (4.2), -> 12. NO: -> 3 | answer = NO |
| 12 | "done" (OK only) | -> 3 | -> 3 |
| 13 | "NOW is selected" (OK only) | -> 3 | back |
| 14 | leave custom parts? | YES: clear all EMU/AFTER flags, committed = car, sel=0, -> 0. NO: -> 3 | answer = NO |
| 15 | turbo kit level too low (OK only) | -> 6 | back |
| 16 | turbo kit change warning | YES: 3.1, -> 3. NO: -> 6 | answer = NO |

Entering 3 from state 0 resets cursors d2, d3, d4, e4 to 0 (FUN_002DD9C0).

### State 0 OK
- ROM SETTING: NOW and AFTER = car; value = `rec+0x6B`; shown[1]=1; sel=1.
- CUSTOM PARTS: committed = car, AFTER = committed; value = `rec+0x6B`; shown[1]=1, saved[1]=1; sel=1; menu cursor 0.

### ROM value
`rec+0x6B` (s8, x100 rpm). Range by ROM level `rec+0x1F`: 0 -> 0 only; 1 -> ±2; 2 -> ±4; 3 -> ±8; 4 -> ±10; 5 -> ±20 (FACT, ctor). Level 0 can still be opened; the value cannot move.

## 3. Custom menu (state 3)
| Row d2 | Name (msg 0xB25+d2) | Help (0xB2E+d2) | OK |
| --- | --- | --- | --- |
| 0 | ENGINE PARTS | 0xB2E | -> 4 |
| 1 | MUFFLER | 0xB2F | -> 6, category 9 |
| 2 | TURBO KIT | 0xB30 | -> 6, category 5 |
| 3 | TURBO PARTS | 0xB31 | -> 5 |
| 4 | COOLING MODULE | 0xB32 | -> 6, category 12 |
| 5 | SAVE EMULATION CURVE | 0xB33 | -> 7 |
| 6 | PUT EMULATION CURVE | 0xB34 | -> 10 |
| 7 | ERASE EMULATION CURVE | 0xB35 | -> 9 |
| 8 | ADJUST EMULATION CURVE | 0xB36 | answer preset NO; sel != 0 -> 11; sel = 0 -> 13 |

Menu mask (scr+0x8A8): 0x1FF, or 0x1F3 (rows 2, 3 disabled) when the car has no factory turbo (DB+0x2C5 == 0) and no bolt-on turbo (`rec+0x11` == 0) (FUN_0031B2A0 at construction). Updated every frame: bit 6 (PUT) set if any slot is saved but not shown; bit 7 (ERASE) set if any slot is shown. SAVE and ADJUST are always enabled.

### 3.1 Part list (states 4/5 -> 6)
Contents (FUN_002DBA90, FACT) as a bitset over part ids 0..0x30D, listed in ascending id:
`(stock bitset sys+0x4960 | always list 0x500470 | parts fitted in the real car) & category ids`, and for categories 1, 2, 3, 9 also `& parts whose engine-kind byte == rec+0x0A` (part info FUN_0035CE90, byte [2] below; table 0x5014F0 covers ids 0..0x167 and 0x1CA..0x1F9; FACT FUN_0035D910).
| Category | Ids | Record field written (FUN_00186710) | Kind name msg (0x966+cat) |
| --- | --- | --- | --- |
| 1, 2, 3 engine A/B/C | 0..0x77, 0x78..0xEF, 0xF0..0x167 | level/maker pair at +0x0B, +0x0D, +0x0F; engine kind to +0x0A, +0x19 | 0x967..0x969 |
| 5 turbo kit | 0x16A..0x16F | +0x12 | 0x96B |
| 6, 7, 8 intercooler / turbine / air cleaner | 0x170..0x18D, 0x18E..0x1AB, 0x1AC..0x1C9 | pair at +0x13, +0x15, +0x17 | 0x96C..0x96E |
| 9 muffler | 0x1CA..0x1F9 | +0x19.. (+0x1A = 0 / 1 by sub-type, types 10 / 11) | 0x96F |
| 12 cooling module | 0x1FA..0x1FF | +0x1E | 0x972 |

Always list ids (level 0 of each group): 0, 1E, 3C, 5A, 78, 96, B4, D2, F0, 10E, 12C, 14A, 16A, 170, 18E, 1AC, 1CA, 1D0, 1D6, 1DC, 1FA, 200, 206, 20C, 212, 21E, 224, 22A, 230, 236, 265, 26B (hex; FUN_0035D910).

- Start cursor: the row whose part is fitted in *committed* (FUN_0031AE80).
- **Preview**: every frame the hovered part is installed into AFTER (FUN_00186710), so the green curve follows the cursor.
- OK: category 5 -> 16 (preset NO). Category 6..8: if part level > committed `+0x12` -> 15 (message 0xB43 with level name 0x98E+level), else commit. Others: commit. Commit = committed = AFTER, -> 3. Nothing else: no cost, no stock change yet.
- State 16 YES: in AFTER also install 0x170, 0x18E, 0x1AC (stock intercooler, turbine, air cleaner), then commit (FACT).
- Part info (5 bytes): [0] type, [1] sub-type, [2] engine kind, [3] maker, [4] level. Muffler fields: `+0x19` = [2], `+0x1A` = [1] (then forced 0 / 1 by type 10 / 11), `+0x1B` = [4] level (FUN_0035C7C0).
- Row name (FUN_003187C0): if level != 0, a prefix and a space (msg 0x32E): engine types 1..3 msg `0x9A5+[3]`; turbo parts 6..8 `0x9AA+[3]`; muffler type 10 0x9A3, type 11 0x9A4. Then the level name (FUN_00319C40): `0x98E+level` for all categories of this screen.
- List title (FUN_00318B70): category name `0x966+type`; muffler always 0x96F. Engine A/B/C and muffler put a kind prefix before it, chosen by [2]: 0 -> 0x9C2, 1 -> 0x9C4, 2 -> 0x9C3, 3 -> 0x9C5.

### 3.2 Slots (FACT)
- List row r = 0..2 = curve r+2. SAVE (7/8): that slot = AFTER (whole record); saved[r+2]=1, shown[r+2]=1. It asks to overwrite if saved[r+2]=1, even when erased.
- ERASE (9, list mask = shown slots): only shown[r+2]=0 (data and saved flag stay). If it was `sel`, sel moves to the previous shown curve.
- PUT (10, mask = saved and hidden): shown[r+2]=1. So PUT undoes ERASE; it does not load anything into the car or AFTER.

## 4. Writes
### 4.1 State 2 YES
NOW.`+0x6B` = value; NOW record -> save (current car). Only +0x6B differs from the car.

### 4.2 State 11 YES (FUN_002DB360, then record write)
Let E = curve `sel` (AFTER or EMU k). Parts of types 0..3 and 5..12 that are tracked (0x5004E0) are collected for NOW and for E:
1. In NOW but not in E: returned to stock (FUN_00238EC0): count `sys+0x4650+id` +1 (max 99), bit in `sys+0x4960` set.
2. In E but not in NOW: taken from stock (FUN_00238E30): count -1 (min 0); bit cleared when the count reaches 0.
3. If the muffler part differs: E.`+0x1C`, `+0x1D` = 0 (meaning OPEN).
4. Whole record E -> save current car; then fitted = car, NOW = E.
`sel` and all slots are kept; *committed* and AFTER are not reset.
Tracked set 0x5004E0 = all ids minus the always list, then ANDed with constants for id words 0..19 (32 ids each), FUN_0035D910: FEFBEFBF FFBEFBEF FFEFBEFB BFFBEFBE EFFEFBEF FBFFBEFB BEFFEFBE EFBFFBEF FBEFFEFB BEFBFFBE EFBEFFEF EFBFFEFB FBEFFEFB BEFBFFBE FFFFFFEF FFEFBEFB FBBFFFFF EFFFFFFF ABB6BEFB FFFFFDFE.
OPEN: the check before SAVE/ADJUST that the same spare part exists is only the part list itself; an EMU slot made before an earlier ADJUST can name a part no longer in stock (the decrement just stays at 0).

## 5. Graph (all states; FUN_002DF230, 002DE900, 002DE770, 002DE390, 002DDFB0)
### 5.1 Curve data
For each shown curve: DB record with that record's parts (FUN_00360CF0, ROM byte forced to 0), then FUN_001871F0 + FUN_00186F50(shift). shift = the record's `+0x6B`; for AFTER it is the screen value (scr+0xD8). Result: n points `(rpm = 400 (i+1), torque N m, PS = rpm*T*2π/9.8/4500)`, peak torque, peak PS, and peak-torque rpm = clamp(shift*100 + (top+1)*400, 800, redline).
**Native**: this is `power_band(d, shift)` in `native/src/game/car_tuning.cpp:56` (`torque[i]` at `(i+1)*400`, `torque_rpm`, `ps`, `ps_rpm`), applied to the record after `apply_parts`. It is file-local and does not return n or the peak torque: export it and add both. `car_stats` returns only the peaks. Part bitsets/tables of 3.1 may need adding (formats/car_parts not checked).

### 5.2 Axes and mapping
Screen pixels (640 x 448):
- `x = 264 + 32 * rpm / m0`
- torque line: `y = 304 - 16 * (T / 9.8) / m2`
- power line: `y = 368 - 32 * PS / m1`

Maxima come from one "reference" curve: zoom 0 = shown curve with the smallest peak torque; zoom 4 = the largest; zoom 1..3 = NOW. z = {1.0, 0.5, 1.0, 2.0, 1.0}[zoom] (0x3C6BA0). T = reference peak torque N m, P = peak PS, R = redline; "trunc" = to integer.
| zoom | m0 (rpm) | m1 (PS) | m2 (kgf m) |
| --- | --- | --- | --- |
| 0, 4 | (R+2500) z/10 | trunc((P+50)/50)*50 z/10 | trunc((T/9.8+5)/5)*5 z/10 |
| 1 | (R+2500)/10 (no z) | trunc((P+100)/50)*50 z/10 | trunc((T/9.8+10)/5)*5 z/10 |
| 2 | (R+2500) z/10 | as zoom 1 | as zoom 1 |
| 3 | 1300 | as zoom 1 | as zoom 1 |

(Tie rule in states 1/2 for the reference curve: equal torque, larger PS; negligible.)

Labels (number format msg 0x326) in package 19595, box numbers:
- rpm (x100): boxes 10..15, i = 0..5: `trunc(2 i m0 + 0.5) / 100` (integer division). Columns every 64 px from x 264.
- torque, right axis: boxes 21 down to 16, i = 0..5: `trunc(2 i m2 + 0.5)`.
- power, left axis: boxes 9 down to 0, i = 1..10: `trunc(i m1 + 0.5)`.

### 5.3 Lines
- Smooth curve (FUN_00142110): sample t = j/n, j = 0..n (n segments). i = trunc(t (n-1)), u = t (n-1) - i. Inner intervals: Catmull-Rom of P[i-1..i+2]. First interval (t < 1/(n-1)): quadratic through P0, P1, P2 at u = 0, 1, 2. Last (t + 1/(n-1) > 1, and t = 1): quadratic through P[i-1], P[i], P[i+1] at u = -1, 0, 1. rpm, T and PS are all splined. (n is never 4 here; that case is a different cubic.)
- Each segment is one 2-point line primitive, one colour, both graphs for each curve (torque first, then power). Width 1 px: GUESS.
- Clip: left x(800 rpm), right min(x(R), 584), top 24, bottom 408.
- Order: curves 0..4 except `sel`, then `sel` on top. Hidden curves are not drawn.
- RGB (0x3C6BC0): 0 (192,0,0), 1 (0,128,0), 2 (0,0,160), 3 (192,96,0), 4 (176,176,0). Alpha 0x80 (full) for `sel`, 0x35 for the others (PS2 scale, 0x80 = 1.0).

### 5.4 Other graph parts (19595)
| Object | What |
| --- | --- |
| roots 80 / 81 at (224,40) | axis texts, frame / panel; loop 0x239 blinks group 77 (legend highlights), 0x23A blinks group 36 (holds the knob 33, a 16x16 sprite scaled 1 x 20) |
| root 82 at (24,64) | badges: header sprite 59; object 47+k at x 36, 52+k at x 84, y 64+16k |
| root 83 at (120,48) | legend: highlight 60+k (only k = `sel`), swatch shapes 72+k (all four vertex colours = curve colour), label pictures 65..71 |
| root 84 at (424,28) | object 78: sprite id = 30 - zoom (zoom indicator) |
| 33 (0x21) | ROM knob: x = `32 * torque_rpm(AFTER) / m0 - 2` in group at (264,48) |
| 42 (0x2A) | ROM range: x = `32 * f(min)/m0`, scale x = `2 (f(max) - f(min))/m0`, f = torque_rpm of NOW with that shift |

33 and 42 are shown only in state 1 (state 2 hides them, FUN_002E1090). Badges per shown curve: object 47+k = engine set (FUN_0035EAF0 on `+0x0A`), 52+k = turbo set (FUN_0035E840): 2 -> sprite id 23, 1 -> id 24, 0 -> hidden (native: `set_match`, car_tuning.cpp:36). The selected curve's badges are drawn like the others.

## 6. Packages, pages, texts
List 0x3C5BA0: instance 0x152 = TOC 19557 (backdrop, as SETTING), 0x16C = 19581 (no draw call found), 0x16D..0x173 = 19594..19600, instances 6 / 7 = common OK / YES-NO dialogs.
| Inst / TOC | Role | Text boxes and groups | Seq in (len) / out (len) |
| --- | --- | --- | --- |
| 0x16D / 19594 | state 0: two icons | box 8 (32,273) = 0xB21+d1; icon group 11 (32,304), mask 3; cursor group 12 | 0x236 (29) / 0x237 (17) |
| 0x16E / 19595 | graph, all states | section 5 | 0x238 (40); loops 0x239, 0x23A (30) |
| 0x16F / 19596 | custom menu | box 29 (32,289) = title; 9 icons 56x56 at (32+64i,320); mask group 32; cursor group 33 | 0x23B (35) + 0x23C (30) / 0x23D (17) + 0x23E (10); 0x23F / 0x240 (10): while 4/5 are open (below) |
| 0x170 / 19597 | kinds popup (4, 5) | boxes 0..2 centred, at (16,293), 32 apart = kind names; cursor group 28 | 0x241 (22) / 0x242 (16) |
| 0x171 / 19598 | part list | see below | 0x243 (22) / 0x244 (18); scroll 0x245 / 0x246 (6) |
| 0x172 / 19599 | sequenced with state 6 (0x247 / 0x248) but no draw call found: do not draw (GUESS) | - | |
| 0x173 / 19600 | slot chooser (7..10) | boxes 0..2 at (16,277), 32 apart = 0xB40 "EMULATION n"; header sprite 27 (32,216), picture 0 SAVE / 1 PUT / 2 ERASE; mask group 28; cursor group 29 | 0x241 / 0x242 |

Part list (19598): title box 96 (40,185); names boxes 4..9 (width 136, at (52,221) + 32 r); **5 visible rows** (a 6th only while scrolling); cursor group 101 at (32,216); row plates = children of group 102; up arrow obj 2 (32,224) shown if top > 0, down arrow obj 3 (32,360) if more rows below, blink 0x2B. Scroll: top follows the cursor, 6 frames. Per row r a marker group 46+r at (200,216+32r): object `10+6r+k` shown when curve k is shown and that record contains the row's part (k=1 tests *committed*) (FACT).

Sequences on screen entry: 0x1EA (40, backdrop) + loop 0x1EB, graph 0x238, icons 0x236; input after 40 frames. Re-entering state 0 replays 0x236 (29). Leaving a page waits for its out sequence, entering waits for the in sequence; input locked meanwhile (FUN_002E13D0, 002E19A0). State 1/2 show no icons (0x237 played).

Which layers per state (besides 19557 and graph): 0: 19594. 1: none. 2: dialog 7. 3: 19596; 4/5: 19596 + 19597; 6: 19598 (menu hidden); 7, 9, 10: 19600; 8: 19600 + dialog 7; 11, 14: 19596 + dialog 7; 12, 13: 19596 + dialog 6; 15: 19598 + dialog 6; 16: 19598 + dialog 7.

Help bar: state 0 `0xB23+d1`; 1 0xB37; 3 `0xB2E+d2`; 4 0xB39; 5 0xB41; 6 0xB3A; 7 / 9 / 10 0xB3B / 0xB3D / 0xB3E (slot number as argument); others 0x32E (empty).

3 <-> 4/5 (FUN_002E13D0 / 002E19A0): opening plays 0x23D + 0x23F: the **nine icons scale out** and only the title and name bar (objects 29, 30, 31) slide up 32 px; returning plays 0x23B + 0x240. So in 4/5 the icons are not on screen under the popup. Title box 29 there = 0xB25 / 0xB28.

Dialogs (buttons YES 0x2C7, NO 0x2C8; msg ids, Japanese bodies):
| State | Msg | Argument | Preset |
| --- | --- | --- | --- |
| 2 change ROM | 0xB38 | - | YES |
| 8 overwrite slot | 0xB3C | slot n | NO |
| 11 adjust with curve | 0xB49 | curve name 0xB44+sel (AFTER, EMU1..3 = 0xB45..0xB48) | NO |
| 12 done | 0xB4B | same name | OK only |
| 13 NOW selected | 0xB4A | - | OK only |
| 14 leave custom parts | 0xB44 | - | NO |
| 15 needs turbo kit level | 0xB43 | 0x98E+level | OK only |
| 16 turbo kit change (turbo parts go to stock parts) | 0xB42 | - | NO |

## 7. Measured (PCSX2_ref captures)
- Keys: L1 / R1 change the graph scale, L2 / R2 the selected curve.
- Curves are lines one field line thick (2 frame lines), clipped to the graph (top y = 48). Axis numbers use the narrow digits.
- First picture 20 frames after the fade out in the original (load); the native version waits only with `--load-waits on`.
- Dialog lengths: YES/NO in 26, out 24 (seq 0xB); OK only: out 15 (seq 0x9). When the dialog leads to another page, the page under it leaves at the same time, without texts and with an empty help bar; the new page starts after the longer of the two. After ADJUST YES the "done" dialog opens when the first one has closed.
- CANCEL in a part list goes back to the page it was opened from (ENGINE / TURBO kinds or the icons). Opening a kinds page puts its cursor on row 0.
- Icons <-> kinds: the title and the name move with the bar (32 px); the title does not play its entry again.
- A list opened from the icons shows its marks from the start, one opened from a kinds page only with its texts.
- The menu cursor moves on to the next enabled icon when its icon becomes masked.
- State 15 text: the level is that of the turbo kit in the committed (AFTER) record (0x98E + kit level).
- 0x23C (menu title) plays once; it is not a loop.
- Record +0x1C = muffler tip choice % 3, +0x1D = choice / 3 (parts_library.md 4.2).

## 8. Open
1. Role of packages 19581 and 19599.
2. The "PS" and "x10^2 rpm" labels are drawn a fraction of a pixel off.
