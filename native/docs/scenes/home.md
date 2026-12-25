# CONQUEST MODE sub menu, select -> HOME transition, and the HOME screen (screen id 0x0D)

Status: phase 1 (sections 0-7) is STATIC reverse engineering (2026-12-04); phase 2 oracle traces, save map, draw lists and timelines are in section 8 (FACT, measured). Where section 8 contradicts sections 0-7, section 8 wins (corrections are listed in 8.2).
FACT = read directly from a decompiled / disassembled function (address given) or from disc data (TOC id given);
GUESS = inferred. Everything marked FACT still needs the phase 2 dynamic confirmation listed in section 6 where
timings are involved (this document has NO measured vsync timings except those copied from mode_select.md).

Sources: Ghidra 12.1.4 decompiles in `build/native_ref/re/home/` (`x/s0d.c` .. `x/s21.c`, `h1.c`, `h2.c`; not committed),
disc data via `native/tools/kaido_ui.py` (package trees `tree_*.txt`, contact sheets `img/toc*.png`, motion-bank dump
`mb_out.txt`, message decode `msg.py`), recompiled MIPS in `PS2Recomp/ps2xRuntime/src/runner/sub_XXXXXXXX_*.cpp`.
Names: `mgr` = screen manager `*(0x4FEB98)`; `scr` = current screen object `*(0x4FEBA0)` (slot 0); `menu` = `scr + 4`;
`sys` = `FUN_00313B20(0)` = `*(0x4FFA58)` (game/save-state struct). Message ids: id < 709 -> TOC 19074, else TOC 19075[id-709]
(codes: 1..10 digits, 37.. = A-Z, 63.. = a-z; kanji/kana codes >= 100 are not decoded here).

## 0. Headline results

1. FACT: screen 0x0D is HOME. Its title bitmap is "HOME" (TOC 19328/19673 picture 0). It is a 2D UI screen: the load list
   `PTR_DAT_003C5EA0[13]` (0x3C5440) contains only UI packages. No model/3D package is loaded.
2. FACT: HOME icon row (7 icons, or 8 when `sys+4 != 0 || sys+0xCD4 & 4`; see 4.3). Order, label message, target:

   | idx | icon (TOC 19328 picture) | label (message id) | big art frame (TOC 19329) | target |
   |---|---|---|---|---|
   | 0 | car (pic 1) | GARAGE (974 = 0x3CE) | 2 (engine bay) | screen 0x0A |
   | 1 | shopping cart (pic 2) | MYSTERIOUS SHOP (980 = 0x3D4) | 10 (shop interior) | screen 0x10 |
   | 2 | mountain road (pic 3) | GO PASS (976 = 0x3D0) | 4 (road) | screen 0x0B |
   | 3 | person with card (pic 4) | TIE-UP SPONSOR (977 = 0x3D1) | 5 (race gate) | screen 0x2B (but the icon is disabled: mask bit 3 clear, 4.2) |
   | 4 | arrow + moon (pic 5) | GO DAY TIME (979 = 0x3D3) | 6 (moon, night) | HOME state 1 "TODAY'S RESULT", OK there -> screen 0x0C |
   | 5 | game pad (pic 6) | OPTION (997 = 0x3E5) | 7 (speedometer) | screen 0x16 |
   | 6 (7-icon) / 7 (8-icon) | arrow + door (pic 8) | END GAME (982 = 0x3D6) | 8 (exit) | HOME states 2/3 (confirm dialogs) -> screen 0x01 or 0x0F |
   | 6 (8-icon only) | clapper (pic 7) | KAIDO THEATER (981 = 0x3D5) | 9 (film) | screen 0x0E |

   GARAGE is the first icon, target screen 0x0A (FACT: target; the identification of 0x0A as the 3D garage is a GUESS from
   the label and from memory "real GARAGE is the 3D screen beyond HOME": its resource list holds 12 packages, section 4.9).
3. FACT: the CONQUEST MODE sub menu is a vertical 3-item list: CONTINUE (2595 = 0xA23), NEW GAME (2596 = 0xA24), ADVANCE NEW GAME
   (2597 = 0xA25, only shown when `scr+0x1F8 == 1`). CONTINUE -> screen 0x0D (0x0C when `sys+0xD14 == 0`); NEW GAME and ADVANCE
   NEW GAME -> screen 0x00 (GUESS: name registration, see 2.6).
4. FACT: every target request arms a 40-frame fade-out (`mgr+0x4C = 0x28`); `mgr+0x1C` is written when that counter reaches 0
   (explains the measured +40 of mode_select.md section 6).
5. FACT/DISCREPANCY: select icon 1 (RECORD CHALLENGE, target 0x1E) is NOT HOME. mode_select.md section 6 / 11 guess "0x1E =
   HOME" is contradicted by the label (message 2590 "RECORD CHALLENGE") and by this document: the HOME title bitmap belongs to
   screen 0x0D. (mode_select.md was corrected in phase 2: 0x1E = RECORD CHALLENGE, HOME = 0x0D via CONQUEST -> CONTINUE.)
6. FACT: `sys+0xD14` is NOT a "first play" flag. `FUN_00239940` (called from HOME's leave hook when the target is 0x0C) flips it
   (0 -> 1, or 1 -> 0 together with `sys+0xD10 += 1`: a day counter) and `FUN_0023B970` (new-game init) clears it. It also
   selects the BGM (`FUN_0020CBD0`: ids 1 / 2, or 3 when an event is pending) for screens 0x0C/0x0D. Reading: D14 = 1 -> CONTINUE
   goes to HOME (0x0D), D14 = 0 -> CONTINUE goes to screen 0x0C (HOME-like day/event screen, 4.8). "Day phase / night" is a GUESS.
   The oracle trace (`t_0`) went to 0x0D, so D14 != 0 in the oracle save (FACT from mode_select.md).

## 1. Screen framework facts used below (FACT: decompiled)

* Screen constructors by id (`FUN_0020DCA0` switch, called from 0x20E21C): 0x0C -> FUN_00243BB0, 0x0D -> FUN_00247C90, 0x0E ->
  FUN_0027BB60, 0x0F -> FUN_0023EE80 (select), 0x16 -> FUN_002960F0, 0x1E -> FUN_002CDD70, 0x21 -> FUN_002D3E50, 0x23 -> FUN_00310880,
  0x2F -> FUN_0030F3D0, 0x00 -> FUN_00320B50, 0x01 -> FUN_00369180, 0x0A -> FUN_00273FF0, 0x0B -> FUN_00277800, 0x10 -> FUN_0027D1B0,
  0x2B -> (see `x/f1.c`). Per-screen resource list = `PTR_DAT_003C5EA0[id]`, an array of u16 UI-instance ids terminated by 0xFFFE,
  loaded by FUN_0020D400 / FUN_0020D720; instance id -> `{TOC, n_pics, vram_blocks}` at 0x3C3BE0 + 12*id (same table as mode_select.md 10).
* Vtable layout of a screen (select 0x3E1EA0, HOME 0x3E2040): +0x08 dtor, +0x10 build instances (reads the list), +0x14 leave hook,
  +0x18 (default), +0x1C update (called by FUN_002118F0 each frame), +0x20 redraw-state dispatcher, +0x24 state-enter hook
  (starts the sequences of the new menu state), +0x28 default, +0x2C poll-sequences (nonzero while animations run), +0x30 draw,
  +0x34 default.
* `FUN_0020B820(menu)` is the shared per-frame menu/transition state machine. menu fields: `+0x0C` state, `+0x28` target screen
  (FUN_0020B7D0 writes it), `+0x2C` requested state (FUN_0020C0C0 writes it), `+0x1C/+0x20` in/out animation busy flags. It forces the
  pad command word `P[0] = 0` (input lock) whenever an in-animation, out-animation, `mgr+0x48` (fade-in counter) or `mgr+0x4C` (fade-out counter)
  is nonzero; it copies the target into `mgr+0x1C` only when `mgr+0x4C == 0`.
* Commands: `P = *(0x4FEBB8)`; `P[1]` command word: 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL (mode_select.md 4.6).
  Cursor widgets map them through the 14-record table at 0x3C68A8 `{cmd, 0, vtable_offset, 8}`: cmd 1 -> vtable +0x0C, 2 -> +0x10,
  4 -> +0x14, 8 -> +0x18, 0x10 -> +0x1C, 0x20 -> +0x20 (FACT: data dump). A widget vtable slot is either "prev" (FUN_00216270),
  "next" (FUN_00216370) or a no-op (FUN_0023D7C0 family).
  * Icon-row widget (select page 0, vtable 0x3E1380): +0x14 prev = FUN_00216270, +0x18 next = FUN_00216370: LEFT/RIGHT.
  * Select sub-menu widget (page 1, vtable 0x3E1EE0): +0x0C -> thunk FUN_00216270 (prev), +0x10 -> thunk FUN_00216370 (next),
    +0x14/+0x18 -> no-ops: so the sub menu moves with UP / DOWN only.
  * HOME icon row (vtable 0x3E1030): +0x14 = FUN_00217AF0, +0x18 = FUN_00217BF0 (the HOME analogues of prev/next, not decompiled): LEFT/RIGHT (GUESS on direction; same slot layout).
  Prev/next step through the enable mask (FUN_001E8E60 / FUN_001ED560; wrap-around is the earlier GUESS of mode_select.md 10).
* Sound cue helper `FUN_0020CFD0(n)` -> `FUN_001D7510(cue, 0x60, 0x3C)`; n: 0 -> cue 5 (OK), 1 -> 4, 2 -> 6 (cancel), 3 -> 7, 4 -> 8 (error/blocked), 5 -> 0x0F, 6 -> 0x12, 7 -> 0x15. (Cue ids themselves are not identified.)

## 2. CONQUEST MODE sub menu (select screen state 1)

### 2.1 Opening (first cross on icon 0) - FUN_0023DD80, state 0 branch

FACT (`h1.c`, MIPS 0x23DD80..): with menu state `FUN_0020C0B0(menu) = 0` and cursor byte `scr+0xCD`:
* cursor 0 (CONQUEST) and cursor 2: no target, `lVar6 = 1` (new state 1). Cursor 1/3/4/5 -> direct targets (0x1E, 0x2F, 0x23, 0x16; section 2.5).
* After the switch: `scr+0xCE = 0` (sub cursor reset; this code is also reached for cursor 1/3/4/5), then the mask block (below),
  `FUN_0020C0C0(menu, 1, 0)` (menu+0x2C = 1, no fade counter), `FUN_0023D070(list = scr+0x38, 1)` (switch the cursor-widget page
  0 -> 1: calls vtable +0x48 on the old page, sets list+0x0C = 1, calls +0x44 on the new page; the new page's +0x44 =
  FUN_00216470 normalises the sub cursor onto an enabled item with FUN_001E8E60), then pushes the old state on the history stack
  (`scr+0xBC` depth; entry `scr+0x3C+8*i = {old state, 0}`).
* Item enable mask `scr+0xD4` (written at the confirm): `2` (NEW GAME always); if cursor 0 and `*sys == 1`: `|= 1` (CONTINUE enabled) and
  `|= 4` (ADVANCE NEW GAME) if `scr+0x1F8 == 1` else `&= ~4`. (Bit 2 therefore also needs `*sys == 1`.) For cursor 2 (RECORD TOUR?, 2591
  "RECORD TOUR" - see 2.5): `2`, plus `|= 1` and `&= ~4` when `*(short*)(sys+0x210F0) == 1`.
* `scr+0x1F8` = `puVar6[0x7E]` set in the constructor FUN_0023EE80: `(*(u32*)(sys+0xCD4) & 4) != 0 || *(u32*)(sys+4) != 0` (GUESS: "game
  cleared / unlocked" flag; the same expression gates the 8th HOME icon).
* Constructor also builds page 1 once (FUN_0023F240 over `scr+0xCE`, mask `scr+0xD4` = `2 | (*sys==1 ? 1 : 0) | (flag ? 4 : 0)`).
  `*sys == 1` is GUESS "a usable save/system record exists"; the oracle run took the CONTINUE path.

### 2.2 Objects and animations (FACT: FUN_0023EA70 state-enter, FUN_0023E380 redraw, FUN_0023E770 / FUN_0023E8B0 polls)

State 1 uses instance 0x2A = TOC 19300 (5 pictures, 34 VRAM blocks; package tree in `tree_*`: pictures 0..2 = 32x32 grey bar pieces (9 CLUT banks each),
3/4 = 32x24 / 32x24 gold bar pieces, 9 groups, 3 text-box helper objects). Screen-15 instance 0x28 (19298 backdrop) and 0x29 (19299 icon bar) stay
in the list and keep being drawn (their draws continue; the 19299 icon row plays its pop-out). On entering state 1 (`FUN_0023EA70`, case 1):
* `FUN_00222850(inst 0x2A, slot 0, seq 5, 0)`: OPEN, motion-bank sequence 5, length 18, runs on every frame (FUN_0023E8B0 polls slot 0 while state == 1).
* `FUN_00222850(inst 0x2A, slot 1, seq 6, 0)`: CLOSE, sequence 6, length 14, started on the same frame but only STEPPED by FUN_0023E770 when the
  requested state is 0 (`FUN_0020C0A0(menu) == 0`, i.e. a cancel / state 0 return) - same "started but stepped elsewhere" pattern as seq 7 of the icon bar.
* `FUN_00221590(list=inst+0x4C, group 0x1C, cursor = scr+0xCE, ...)`: cursor widget setup for the 3-row list (group 0x1C = 28).
* Texts (FUN_0023E380, redrawn every frame while state 1): `FUN_002221F0(inst 0x2A, item 0, msg 0xA23)` "CONTINUE", item 1 msg 0xA24 "NEW GAME", item 2 msg
  0xA25 "ADVANCE NEW GAME" only when `scr+0x1F8 == 1 && cursor(0xCD) == 0`; `FUN_002217C0(inst 0x2A, group 0x1B, scr+0xD4)` greys items whose mask bit is clear (alpha 0.3, as the VS
  icon); `FUN_00222260/FUN_002222B0(inst, 0x1A)` shows / hides the third row (group 0x1A = 26) according to the same condition;
  FUN_00220E50(inst+0x4C, scr+0xCE, 4) moves the highlight (blink restarts like mode_select.md 7).
* Icon bar while in state 1 (FUN_0023E380): `FUN_00222720(inst 0x29, 1)` steps slot 1 = sequence 7 (the 17-frame pop-out of the six icons,
  started at C and parked, mode_select.md 4.1). So the icons pop out while the sub menu opens (GUESS: because seq 7 is only polled here; confirm in phase 2).
* Sequence keys (FACT, mode_select.md 4.3 / `mb_out.txt`): seq 5 {obj 29 alpha 0 -> 1 over 14; obj 24 scale-x 0 -> 1 over c 0..10; obj 25 over c 4..14; obj 26 over c 8..18}
  (three rows grow horizontally, 4 frames apart, over a fading backdrop); seq 6 {obj 29 alpha 1 -> 0 over 14; obj 26 scale-x 1 -> 0 c 0..10; obj 25 c 2..12;
  obj 24 c 4..14}. Obj 24/25/26 are the three row bars. Mapping obj -> pixel position: GUESS from 19300 tree (rows at (80,272) etc., mode_select.md 15 notes "19300 popup lists ... at (80,272)").
* The 19298 car-art and 19299 label stay as drawn in state 0 (GUESS: the label group 0x14 keeps showing "CONQUEST MODE", it is rewritten each frame with `0xA1D + scr+0xCD`).

Help bar / bottom text for state 1: FACT only that `FUN_0023E070` stores `mgr+0x7C = 6` in state 0 and `2` otherwise (bit 1 = "cancel
available" help; value 6 = OK + CANCEL hints, 2 = CANCEL only?). Meaning of the bits is a GUESS.

### 2.3 Input in state 1 (FACT: FUN_0023E070, FUN_0023DD80)

* Per frame: FUN_0020B820; commands decoded with the masks `P[5]/P[6]` (pad 1/2 connected); cursor step via FUN_0023CC30 on page 1:
  UP = prev, DOWN = next (section 1). A moved cursor plays cue `FUN_0020CFD0(n)` with n from the widget result type byte `scr+0xC8` (0 / 1 / 3 -> 0 (or 3), 2 -> 4; in the icon-row case 3 is `FUN_0020CFD0()` default).
* OK (0x10): `FUN_0020CFD0(0)`, then `FUN_0023DD80` state-1 branch (2.4).
* CANCEL (0x20): `FUN_0020CFD0(2)` (state 1) / `FUN_0020CFD0(4)` (state 0); pops the history stack: `{state, 0}` -> `FUN_0020C0C0(menu, state, arg)` and `FUN_0023D070(list, state)`. With state 1 the pop returns state 0:
  the close animation (seq 6 on slot 1) runs and the icon row re-enters (seq 4, slot 0 of 0x29 replays via FUN_0023EA70 case 0; seq 1/2 of 0x28 are NOT restarted because `FUN_0020C090(menu) == 1`, the previous state, is tested). In state 0 with an empty stack: no state change, the error cue (4).
* Input is locked (P[0] = 0) while the open animation runs (sequence slots busy: `FUN_0020B820` gating via +0x1C/+0x20 and FUN_0023E8B0's return value). Expected unlock about 18-19 frames after the cross (GUESS from seq 5 length 18; select screen's seq 1 of 60 frames matched C+61/62, mode_select.md 1).

### 2.4 OK in state 1 (FACT: FUN_0023DD80, state-1 branch; a2 = 1 on every jal to FUN_0020B7D0 per MIPS 0x23DDA4)

| `scr+0xCD` (icon) | `scr+0xCE` (sub item) | action |
|---|---|---|
| 0 CONQUEST | 0 CONTINUE | `FUN_0020B7D0(menu, 0x0C, 1)` if `*(u8*)(sys+0xD14) == 0` else `FUN_0020B7D0(menu, 0x0D, 1)` (MIPS 0x23DEB8..0x23DEE0), then `FUN_0023A3C0(sys)` = empty function |
| 0 | 1 NEW GAME | `FUN_0020B7D0(menu, 0)` -> screen 0x00 |
| 0 | 2 ADVANCE NEW GAME | `FUN_0020B7D0(menu, 0)` -> screen 0x00 |
| 2 | any | `FUN_0020B7D0(menu, 0x21)`; and if `scr+0xCE == 0`: `FUN_00316BE0(sys + 0x210F0)` (initialises the record-tour data) |

`FUN_0020B7D0(menu, target, 1)`: `mgr+0x60 = (mgr+0x58 == 1)`; `menu+0x28 = target`; with the third argument 1: `mgr+0x4C = 0x28` (fade-out counter). All paths of FUN_0023DD80 reach the call with `$a2 = 1` (set at 0x23DDA4 and not clobbered before the jal), so the 40-frame fade is armed for every select target, matching the measured +40 for all five targets.
After the call: `FUN_0020C0C0(menu, state, 0)` (`state` = the current state 1 again), `FUN_0023D070(list, 1)`, push history. The screen stays in state 1 visually until the manager switches.

### 2.5 What the other icons / items are (FACT labels, GUESS meaning)

Select icon labels: 0 CONQUEST MODE (2589), 1 RECORD CHALLENGE (2590) -> 0x1E, 2 RECORD TOUR (2591) -> 0x21 (has a sub menu too), 3 VS BATTLE (2592) -> 0x2F, 4 REPLAY THEATER (2593)
-> 0x23, 5 GAME OPTION (2594) -> 0x16. (mode_select.md 4.4 names the six icons by message `0xA1D + cursor`; this decode shows the full set.) GAME OPTION = 0x16 is also HOME's OPTION target (consistent). Item 2's sub menu (RECORD TOUR) reuses the same
page 1 widget and the same messages 0xA23/0xA24 (CONTINUE / NEW GAME) - the OK handler goes to 0x21 for either, only the sub item 0 initialises data first (GUESS: "NEW" semantics inverted? untested).

### 2.6 NEW GAME target 0x00 (GUESS)

Screen 0's resource list (`PTR_DAT_003C5EA0[0]` = 0x3C5030) = common set + 0x2B, 0x2C, 0x2D = TOC 19376 (1 pic), 19377 (12 pics: the on-screen character keyboard with "End", "Bs", `@kaido`), 19378. So screen 0 is the name-entry (player registration) screen (FACT: package content; the flow NEW GAME -> name entry is a GUESS). Not reproduced here.

## 3. Transition select -> HOME

### 3.1 Timeline in game vsync (V0 = the vsync of the second OK press, the FUN_0020B7D0 call). FACT where it quotes code, `[ ]` = prediction to confirm in phase 2

| V | event | evidence |
|---|---|---|
| V0 | OK handled: `menu+0x28 = 0x0D`, `mgr+0x4C = 40`, input locked from now (P[0] = 0 while `mgr+0x4C != 0`) | FUN_0020B7D0, FUN_0020B820 |
| V0..V0+39 | `FUN_0020C230` (per-frame, driven by `FUN_0020C3A0` chain) draws the fade-out overlay: ONE black quad through `FUN_001A8EB0(2, 9, 1, &col)` with `col = A << 24`, `A = (40 - n) * 128 / 40` (unsigned int division, n = counter value before the decrement), then `n -= 1`. So A = 0, 3, 6, 9, 12, 16, 19 ... 124 over 40 vsync (A(k) = floor(128 k / 40), k = 0..39). Alpha register: ALPHA 0x44 as the other overlays (GUESS: same helper as the movie fade, mode_select.md 2) | FUN_0020C230 decompile |
| V0 + 39/40 | counter reaches 0. If `mgr+0x50 == 0` and `mgr+0x8C` is 2 or 4: `mgr+0x48 = 0x14` (20), `FUN_0023DA50()` (clear some draw state). The same function that decrements writes nothing to `mgr+0x1C` | FUN_0020C230 |
| V0 + 40 | `FUN_0020B820` (select screen update, `param_1[3] ... mgr+0x4C == 0` branch) copies `menu+0x28` into `mgr+0x1C` (request 0x0D) - measured as +40 in mode_select.md 6 | FUN_0020B820 lines "mgr+0x1C = iVar2" |
| next vsync | manager FUN_00211270 state machine (slot state at `mgr+0x34+slot*4`): 1 (running) sees `mgr+0x1C != mgr+0x18` and `mgr+0x4C == 0` -> `mgr+0x7A = 0`; because slot 0 and `mgr+0x7A == 0`: slot state := 2 (teardown), `FUN_0023DA50` | FUN_00211270 |
| +1 | state 2: `FUN_0020DAC0(old id)` -> select screen's vtable +0x18 (dtor) and +0x14 (leave hook; for select this is the default `FUN_0020C030` no-op), then `FUN_0020D050` (unload instances of the old list) and falls to state 4 | FUN_00211270, FUN_0020DAC0 |
| +1..+N | state 4 (`FUN_00211270` case 4): `FUN_0020F690(0, -1)` (transition-kind chooser), BGM decision `FUN_0020CBD0` (sets `mgr+0x30`; see 3.3), state := 3, `FUN_0020D400` (start loading the resource list of screen 0x0D). State 3: `FUN_0020D720` polled each vsync until it returns 0 (all reads done), then state := 0. | FUN_00211270 |
| +N | state 0 -> `FUN_0020DCA0(0x0D, 0)` calls the constructor FUN_00247C90; state := 1; state 1 calls the new screen update through vtable +0x1C each frame | FUN_002118F0 |
| ctor frame C_home | `mgr+0x20` (previous screen id) = 0x0F is read by the constructor to pick the initial cursor (4.2: 0x0F is not in its table so cursor = 0). `mgr+0x48` (20) counts the fade-in (alpha int(128*(20-c)/20) as mode_select.md 4.5, GUESS: same overlay as for select, because both set `mgr+0x48 = 0x14`) | FUN_00247C90; FUN_00247340 |

[N] (load time + teardown) depends on disc reads of the list 0x3C5440: instances 0x143 (19513), 0x52..0x57 (TOC 19329, 19328, 19673, 19633, 19578, 19579) plus the common set. Sizes (VRAM blocks from the table): 19329 = 78, 19328 = 37, 19673 = 37, 19633 = 26, 19578 = 12, 19579 = 87, 0x143 = 53. The select load took 24 vsync (V = 7987 -> 8011) with 19297 (298 sectors), 19298 (556), 19299/19300; HOME's load count must be measured (phase 2).
Both icon-row packages (19328 and 19673) are loaded unconditionally: the list is static; the constructor picks one.

### 3.2 What is visible during the 40 frames (FACT / GUESS)

* FACT: the select screen is NOT torn down until V0 + 41; its update keeps being called, but input is dead (`P[0] = 0`) so its cursor does not move, and its sequences keep stepping (blink loop, backdrop shine loop seq 2).
* FACT (code): the overlay is drawn by FUN_0020C230 after the screen's own draws (GUESS on order; the select fade-in overlay was measured as drawn last, mode_select.md 4.5).
* GUESS: between the last fade-out frame (A = 124) and the HOME constructor the display is black (loading: nothing is drawn; the movie -> select hand-over showed black frames F 7941..8001, mode_select.md 1).
* The pad lock during HOME's constructor: HOME is entered with the same FUN_0020B820 gating, so it ignores input until its fade-in counter and its in-animation have finished (2 + ~60 frames after C_home; see 4.6).

### 3.3 What "0x0C vs 0x0D" means (FACT + GUESS)

* FACT: select CONTINUE target = `sys+0xD14 == 0 ? 0x0C : 0x0D` (FUN_0023DD80).
* FACT: HOME (0x0D) leaves to 0x0C only through its "TODAY'S RESULT" state (state 1, OK -> `FUN_0020B7D0(menu, 0x0C, 1)`, FUN_00244AA0 case 1); the leave hook `FUN_002452F0` (vtable +0x14) calls `FUN_00239940(sys)` when `menu+0x28 == 0x0C`, which toggles `sys+0xD14` and, on 1 -> 0, `sys+0xD10 += 1` and re-initialises per-day counters. So one HOME visit of "D14 = 1" ends with D14 = 0 and screen 0x0C (day change / event screen).
* FACT: screen 0x0C's load list (0x3C53E0) = common set + 0x143 + HOME packages 0x52, 0x53, 0x54, 0x57 + 0x58..0x69 (TOC 19634..19650, 19729: 18 extra packages) + 0x22..0x24 (TOC 19736..19738). So 0x0C is HOME-like (same icon bar + dialog frame) plus ~18 packages of something else (GUESS: night / day-start event, battle intro, mail).
* FACT: `FUN_0020CBD0` (BGM chooser) for 0x0C / 0x0D / 0x10 / 0x11 ...: `mgr+0x30 = 3` if an event record (type 9/10/11 at `+0x17D` of a `FUN_0032C720` entry) is currently achievable, else `1` when `sys+0xD14 == 0`, `2` when `sys+0xD14 != 0`. (BGM ids index the 3027 audio stream area; not decoded.) Case 0xB uses 0x47 / 0x48 the same way.
* The oracle (sys data present, D14 != 0) therefore always saw HOME (0x0D) from CONTINUE. Starting a fresh game (`*sys == 0`, NEW GAME) does not go through this path.

## 4. HOME screen (screen 0x0D): FUN_00247C90

### 4.1 Functions (FACT: vtable 0x3E2040)

| slot | function | role |
|---|---|---|
| ctor | FUN_00247C90 | builds the screen object, instance list pointers, cursor widgets |
| +0x08 | FUN_00247BD0 | dtor |
| +0x10 | FUN_00247B20 | builds the instances: iterates `DAT_003C5440` (u16 ids until 0xFFFE); each `FUN_0020C1D0(i)` + `FUN_00222920(inst, id, 1, 1)`; stores them at `scr+0x108 + 4*i` (count `scr+0x220`) |
| +0x14 | FUN_002452F0 | leave hook: state 4/5 refreshes the pending-event record (`scr+0xF4/0xF8/0xFC`); state 1 with target 0x0C calls `FUN_00239940(sys)` |
| +0x1C | FUN_002454B0 | update (input, state changes) |
| +0x20 | FUN_00247A70 | redraw dispatcher: states 0..5 -> table 0x3D88B0 (state 1 -> 0x247AC0, others 0x247AB0; the jump targets are not recognised functions: GUESS the draws are FUN_00245A30 (state 1) and FUN_002461C0 (states 0, 2..5)) |
| +0x24 | FUN_00247340 | state-enter hook (starts the sequences per state) |
| +0x2C | FUN_002470B0 | poll sequences (busy = animation still running) |
| +0x30 | FUN_00246E30 | draw / highlight refresh (calls `FUN_00220CE0` on the list widget) |

Redraw helpers: FUN_002461C0 (dynamic texts, states 0/2/3/4/5), FUN_00245A30 (state 1 "TODAY'S RESULT" texts), FUN_00245940 / FUN_002459C0 (cursor -> art frame, 4.5).

### 4.2 Constructor facts (FUN_00247C90)

* `scr+0xC0 = 0` (`puVar8[0x30]`), `FUN_0023CB80`, `scr+0xBC = 0` (history depth, `puVar8[0x2F]`), `scr+0x220 = 0` (instance count, `puVar8[0x88]`), `scr+0xCC = 0` (`puVar8[0x33]` low byte, initial menu state passed to `FUN_0020C100(menu, 0)`: state 0).
* `scr+0xD0` (variant flag, 0xD0 = `puVar8[0x34]`) = `(*(u32*)(sys+0xCD4) & 4) != 0 || *(u32*)(sys+4) != 0 ? 1 : 0`. 1 = 8-icon variant (instance 0x54 = TOC 19673), 0 = 7-icon variant (instance 0x53 = TOC 19328).
* `scr+0xD4 = 0` (state-1 scroll index), `scr+0xD8 = 0`, `scr+0xDC` (result list length, set at the OK of GO DAY TIME), `scr+0xE0 / 0xE4` = icon masks 0x77 / 0xF7 (4.2 widgets), `scr+0xE8 / 0xEC / 0xF0` copied from `FUN_00318730 / 00318450 / 00318280` ( "news" flags: `FUN_00318730` etc. are getters; GUESS: new-mail / BBS / event-available flags used to show the three info lines).
* Initial cursor from `mgr+0x20` (previous screen id): FACT (the table in the code):

  | prev screen | 7-icon `scr+0xCD` | 8-icon `scr+0xCE` |
  |---|---|---|
  | 0x0A (GARAGE) | 0 | 0 |
  | 0x10 (SHOP) | 1 | 1 |
  | 0x0B (GO PASS) | 2 | 2 |
  | 0x2B (SPONSOR) | 3 | 3 |
  | 0x16 (OPTION) | 5 | 5 |
  | 0x0E (THEATER) | 0 (not reachable in 7-icon) | 6 |
  | 0x01 | 6 | 7 |
  | anything else, incl. 0x0F (select) | 0 | 0 |

  So from the select screen HOME starts on GARAGE (item 0). FACT. (Both bytes are written, only the one matching `scr+0xD0` is used.)
* Widgets: `scr+0x38` list (`FUN_0023D830(0x10)`, `FUN_0023D240(list, 6)`: six pages = states 0..5): page 0 = icon row (FUN_00217D30, vtable 0x3E1030; widget `{mask by value, cursor byte pointer}`: 7-icon = cursor `scr+0xCD` with mask `scr+0xE0 = 0x77`, 8-icon = cursor `scr+0xCE` with mask `scr+0xE4 = 0xF7`, both stored by the constructor; FACT: values). Bit 3 is CLEAR in both masks, so item 3 (TIE-UP SPONSOR) is disabled: greyed by `FUN_002217C0(inst, 0x1A or 0x1D, mask)` and skipped by the cursor walk (FACT: the mask values; "skipped" follows the select-screen VS icon behaviour, mode_select.md 5; nothing else in FUN_002454B0 / FUN_00244AA0 rewrites the masks, so it stays disabled in this build: GUESS, verify by trace). Its OK arm (0x2B) is therefore unreachable; page 1 = TODAY'S RESULT scroll list (FUN_00213FC0, vtable 0x3E2080, data `scr+0xD8/0xDC/0xD4`); pages 2 and 3 = YES/NO dialog cursor (FUN_00217A70, vtable 0x3E1FD0, byte `scr+0x104`, mask 2 bits); pages 4, 5 = no-op pages (FUN_0023D540).

### 4.3 The two icon-row variants (FACT: tree dumps)

* TOC 19328 (instance 0x53), 14 pictures, 24 sprites, 4 groups, 1 text helper: group 1 = 7 icon sprites (pics 1, 2, 3, 4, 5, 6, 8 at x offsets 0, 104, 176, ... in the file; they are driven by the sequence), group 2 = 7 frame sprites (pic 10, 80x80, bank 0), group 3 = 7 highlight sprites (pic 11, 80x80, 8 CLUT banks), group 0 = text bar (pics 12/13 caps, a 8.5x stretched middle at (0,264)); root sprite "HOME" bitmap (pic 0 128x32) at (32,224) alpha 0.5; text helper object (cmd 24) = the item label box.
* TOC 19673 (instance 0x54): same pictures, 27 sprites, 8 icons (extra pic 7 clapper placed 2nd from the end), text helper cmd 27 (0x1B).
* The label box: `FUN_002221F0(inst 0x53, 0x18, msg)` (7-icon) / `FUN_002221F0(inst 0x54, 0x1B, msg)` (8-icon) with `msg = table[cursor]` (tables 0x3D8780 / 0x3D87A0, ids in the table of section 0). FACT.
* Help bar (bottom text): `FUN_00227760(msg)` with `msg = DAT_003D87C0[cursor]` / `DAT_003D87E0[cursor]` (ids 0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F8 (+0x9F4 for THEATER); Japanese text, kana codes: not decoded).

### 4.4 Instances (FACT: list at 0x3C5440, TOC via the 0x3C3BE0 table)

Common instances (every screen): 0..9 = TOC 19301, 19302, 19303, 19304, 19305, 19739, 19306, 19307 (the YES/NO dialog, 15 pics), 19580, 19614; 0x25, 0x26, 0x27, 0xF7, 0xF1..0xF6 = TOC 19425, 19426, 19484, 19435, 19429, 19430, 19431, 19432, 19433, 19434; 0x143 = 19513.
HOME-specific, in load order: 0x52, 0x53, 0x54, 0x57, 0x55, 0x56:

| inst | TOC | content (FACT) | used in states |
|---|---|---|---|
| 0x52 | 19329 (25 pics) | HOME backdrop + info panels: 288x256 art frames (pics 2..10, PSMT8), "FAN" badge (pic 0), info row groups 1-3 at (248,160), (232,192), (216,224), side marks group 0 (584,152), curtain wedges (pics 17..20, 11, 12), 5 text helpers cmd 29..33, art sprites cmd 48 / 49 at (0,48) | 0 (and others: it is polled in state 0 only) |
| 0x53 | 19328 | 7-icon row (4.3) | 0 when `scr+0xD0 == 0` |
| 0x54 | 19673 | 8-icon row | 0 when `scr+0xD0 == 1` |
| 0x57 | 19633 (11 pics) | "Genki Racing Project" checkered-flag frame (pic 0 384x232 PSMT8) + corner pieces: the event popup of states 4/5 | 4, 5 |
| 0x55 | 19578 (5 pics) | state-1 backdrop (2 landscape bands + sweeping band + corner marks) | 1 |
| 0x56 | 19579 (23 pics) | "TODAY'S RESULT" / "TODAY'S BATTLE" / WIN / LOSE / WINNING PERCENTAGE panel with 6 result rows (group 7 -> 3 rows x 3 text helpers), arrows | 1 |
| 7 | 19307 | YES/NO dialog | 2, 3 |

### 4.5 State 0 (the menu) - FUN_00247340 case 0, FUN_002461C0

On entering state 0 (and on first frame): FACT
* inst 0x52: `FUN_00222850(slot 0, seq 0x37 (55), 0)` + `FUN_00222850(slot 1, seq 0x38 (56), loop)`: seq 55 = 60 frames (see below), seq 56 = 140-frame loop of three pale streaks (cmd 18/19/20, x -48 -> 664, staggered) = the idle animation (period 141).
* inst 0x52: `FUN_00220410(inst+0x4C, 2, N, 0x30, 0x31, 0x387, frame-2)` N = 7 or 8: the art swap helper. It starts motion-bank sequence 0x387 (903, length 10: cmd 48 alpha 1 -> 0) on slot 0xD, sets cmd 48 and cmd 49 to picture frame `2 + (frame - 2)` = `frame`. Frame(cursor) = FUN_002459C0 (7-icon: 2, 10, 4, 5, 6, 7, 8) or FUN_00245940 (8-icon: 2, 10, 4, 5, 6, 7, 9, 8). So moving the cursor cross-fades (10 frames) cmd 48 (old art) over cmd 49 (new art); the same helper is in select (FUN_00220410 with seq 3).
* 7-icon: inst 0x53: `FUN_00222850(slot 0, seq 0x39 (57), 0)`; `FUN_00221590(inst+0x4C, group 0x1B, 7, 0, 1, -1, -1, 0)` (cursor widget over 7 items). seq 0x39: 41 frames: icon i (cmd 16..22 = scale 0 -> 1 over 10 frames, staggered by 4 frames, start c = 0, 4, 8, 12, 16, 20/20, 24) then the rotation pop of 7 degrees-like units over 7 frames, plus alpha of cmd 23 (0 -> 0.5), 25 (0 -> 1), 26 (0 -> 1 from c 24). (Same pattern as the select icon pop-in.)
* 8-icon: inst 0x54: seq 0x305 (773): 45 frames, icons cmd 18..25 with 4-frame stagger.
* Redraw every frame (FUN_002461C0, FACT): `FUN_001EB7B0(inst, 6, 0, 9)` on the icon package (sets cmd 6 frame to 9 = the highlight frame), `FUN_001EB7B0(inst 0x52, 0x2B / 0x2C, 0x17, 1)` (CLUT bank 1 of the two curtain sprites), the cursor/highlight `FUN_00220E50(widget, cursor, 4)` (blink, like mode_select.md 7) when no event popup is pending, texts:
  * inst 0x52 text cmd 0x1D: `FUN_00222080(inst, 0x1D, 0x330, FUN_00319FF0(sys+0x17), FUN_00319FE0(sys+0x18))` (message 816 = two inserted values: GUESS "month / day" date from `sys+0x17/0x18`)
  * cmd 0x1E: `FUN_00222080(inst, 0x1E, 0x326, *(u32*)(sys+0xD6C))` (message 806 = one number: GUESS fan count shown next to the "FAN" badge)
  * cmd 0x1F / 0x20 / 0x21: messages 0x9FD (2557), 0x9FE (2558), 0x9FF (2559) are drawn only if the flags `scr+0xE8 / 0xF0 / 0xEC` are nonzero (Japanese notice lines: GUESS "mail / news / BBS" notifications; 0x9FF starts with "BBS"); sprite cmd 0x1C (the 40x40 marker at (236,132)) is shown only if one of the two bit sets in `sys+0xC88+4*FUN_0023B8D0` is nonzero.
  * label (cmd 0x18/0x1B) = item name table (4.3); help bar `FUN_00227760`.
  * conditional extra message through `FUN_00222AF0(rec, 1, 0x30E)` (a ticker line) when `FUN_00353110(sys+0xD0B8, type 9)` finds no pending event.
* Highlight / blink: same mechanism as select (FUN_00220E50 -> sequence 0 style alpha loop): GUESS (not read here).

Per-frame polling (FUN_002470B0, state 0): `FUN_00222720(inst 0x52, 0)` OR `FUN_00222720(inst 0x53 or 0x54, 0)` -> the state keeps the input lock until BOTH slot-0 animations end: seq 55 (60 frames) and seq 57 (41) / 773 (45). The slower is seq 55, so GUESS: input unlocks about 60-61 frames after the state-enter hook (the same rule predicts select's measured C+61 / C+62 from its 60-frame seq 1 FACT).

Sequence 55 (obj ids = cmd indices of 19329), length 60, FACT (`mb_out.txt`): cmd 34 / 38 / 39 / 41 alpha 0 -> 1 over c 50..60; cmd 35 / 36 / 37 scale-x 0 -> 1 (c 40..55, 42..57, 44..59) with alpha 0.15; cmd 42 alpha 0 -> 1 over c 40..60 and x -192 -> -320 (c 40..60); cmd 43 scale-y 0 -> 2.15 (c 0..20) -> 1 (c 20..40); cmd 44 y -240 -> 0 (c 20..40); cmd 48 alpha 0 -> 1 (c 50..60); cmd 49 alpha 0 -> 1 at c 59..60. Reading: panels and the curtain wedges sweep in during c 0..40, info rows grow at c 40..59, art appears last.

### 4.6 Input in state 0 (FACT: FUN_002454B0, FUN_00244AA0, FUN_00244980)

* LEFT / RIGHT: move the icon cursor (page 0 widget); the cue `FUN_0020CFD0(3)` (or 4 on a blocked move); UP/DOWN do nothing (GUESS from the widget layout: the HOME vtable 0x3E1030 uses the same slots as select's row).
* OK (0x10) -> `FUN_0020CFD0(0)` then FUN_00244AA0: state 0 table in section 0.2 (all arms call `FUN_0020B7D0(menu, target, 1)`: the a2 = 1 constant at 0x244D60 is in force for every arm; 40-frame fade like the select screen). Index selection uses `scr+0xCE` when `scr+0xD0 == 1`, else `scr+0xCD`.
  * GO DAY TIME (4): `scr+0xDC = (list_len < 6 ? 0 : list_len - 4)` (scroll window), state 1 (TODAY'S RESULT): not a target; seen in 4.7.
  * END GAME (6 / 7): `scr+0x104 = 1` (dialog cursor: NO), state 2 (dialog).
* CANCEL (0x20) (FUN_00244980): in states 4/5/1: nothing; state 3: back to the previous state (history pop; cue 2); any other state (incl. 0 and 2): the icon cursor jumps to END GAME (`scr+0xCE = 7` if `scr+0xD0 == 1` else `scr+0xCD = 6`), no state change; cue `FUN_0020CFD0(4)` unless the mask `uVar9 & 4` (cue 2). So CANCEL on HOME selects END GAME, it does not leave.
* Event popup: every frame of state 0 FUN_002454B0 asks `FUN_00353110(sys+0xD0B8, type 10)` (a pending-event record of type 10 via the container walkers FUN_0024C070 / FUN_0024C0E0 / FUN_002301D0) and `FUN_0020B750/B730` (not in transition): if found, `scr+0xF4 / 0xF8` are loaded from `FUN_00352FE0`, `scr+0xFC = 0`, and the menu switches to state 4 (popup with the checkered flag frame 0x57). Also `FUN_00229A70(scr+0x2BC, ...)` on first frame (`sys+8 == 0`): plays cue `FUN_0020CFD0(5)` and sets `sys+8 = 1` (first-visit stinger: GUESS). THIS MEANS THE ORACLE SAVE MAY OPEN HOME WITH THE POPUP: check in phase 2.
* Enable masks: `mgr+0x7C` (help-bar mode) = 7 in state 0 when no type-9 event, else 2 / 6 per state (FUN_002454B0 tail).
* Selecting an item gives the FUN_0020B7D0 call with a2 = 1 -> mgr+0x4C = 40 (fade-out, 3.1), then the target screen's constructor.

### 4.7 States 1 .. 5 (FACT structure, GUESS texts)

| state | enter hook (FUN_00247340) | content |
|---|---|---|
| 1 TODAY'S RESULT | inst 0x55: seq 0x208 (520, 40 frames: bands move y 136 -> 120 / 288 -> 256, alpha 0 -> 0.2 / 1) slot 0, seq 0x2C5 (709, 140-frame loop of 3 streaks) slot 1; inst 0x56: seq 0x209 (521, 50 frames) slot 0 and, if the result list has > 5 entries, `FUN_002202A0(widget, scr+0xD4, scr+0xDC, 0x20A, 0x20B)` (scroll arrows seq 0x20A / 0x20B) + `FUN_002227C0(inst, 0x6D, 2, 0x2B, 1)` (seq 0x2B: 120-frame alpha pulse 1 -> 0.2 -> 1 of arrow cmd 2) | texts (FUN_00245A30): cmd 0x71 = message 0x330 (date), 0x48 / 0x49 = "TODAY" (0x9F9) / "TOTAL" (0x9FA), 0x4A..0x4D = win / loss counts (message 0x326), 0x4E / 0x4F = win percentage (message 0x40A with `FUN_001290C8(win*100/(win+loss))`, or message 0x312 "-----" when 0 games), up to 6 rows: rival name `FUN_00319FB0(id)` + two counts; cursor = scroll list; OK -> target 0x0C |
| 2 | `FUN_0021D2C0(dialog 7, -1, -1, 0)` (buttons YES 711 = 0x2C7, NO 712 = 0x2C8, open/close seq 10/11) | question message 0xA00 (2560, Japanese, same wording as the END GAME help text 0x9F8). OK with cursor YES (`scr+0x104 == 0`) -> state 3 (cursor reset to 0); with NO (`!= 0`) -> back to state 0 (history pop) |
| 3 | same dialog | question 0xA01 (2561, Japanese: GUESS "save?"). OK with YES (`scr+0x104 == 0`): `FUN_0031CE40(1)` (sets a request flag) and `FUN_0020B7D0(menu, 1, 1)` -> screen 0x01; with NO: `FUN_0020B7D0(menu, 0x0F, 1)` -> screen 0x0F (the game-mode select) - FACT: both calls have a2 = 1 (0x244F74 `daddu a2, a1, zero` with a1 = 1; 0x244F94 `addiu a2, zero, 1`). Screen 0x01 = FUN_00369180 (GUESS: save / confirmation flow). CANCEL in state 3 -> state 2 (pop). |
| 4, 5 | inst 0x57: seq 0x2C2 (706, 15 frames: cmd 19 scale 0 -> 1) slot 0 and seq 0x2C3 (707: scale 1 -> 0, the close) slot 1 | event popup (checkered flag frame); texts via the table 0x3D8800 (message ids 0xA02, 0xA05, 0xA09, 0xA0C, 0xA0E, 0xA11, 0xA12, 0xA15, 0xA16..0xA19, 0xA1A..0xA1C; e.g. 2562 "WELCOME TO KAIDO WORLD ... NEW CAR DEALER / USED CAR DEALER") selected by event type `scr+0xF4` and page `scr+0xFC`; OK steps pages (`FUN_00244AA0` case 4/5 loops while `DAT_003D8710[type] == page + 1`) then back to state 0. This is a tutorial / news popup queue. |

### 4.8 Screen 0x0C

FACT: the list is a superset of HOME's (0x52, 0x53, 0x54, 0x57 + 18 packages) so 0x0C shares HOME's icon / dialog resources. Its constructor is FUN_00243BB0 (not analysed). Treat as a separate scene (phase 3, only needed for fresh saves / D14 = 0).

### 4.9 Targets (not analysed here)

0x0A (GARAGE, FUN_00273FF0): load list 0x3C5350 = common set + TOC 19500, 19501, 19556, 19324, 19448, 19427, 19428, 19555, 19568, 19705; 0x10 (SHOP, FUN_0027D1B0): 19582, 19583; 0x0B (GO PASS, FUN_00277800): 19386, 19387, 19388, 19389, 19436, 19537, 19653, 19445, 19526, 19670, 19671, 19672; 0x2B (SPONSOR): 19449 .. 19460, 19715; 0x16 (OPTION): 19654 .. 19663, 19669, 19735; 0x0E (THEATER): 19397, 19400 .. 19404, 19488, 19314, 19694 .. 19701, 19621, 19618. (FACT: lists; TOC 19500 = a cloud / noise texture, 19501 = streaks: the garage list shows no 3D model package by itself; the car model is GUESS loaded elsewhere.)

## 5. Native-port notes (what a C++ port needs from this document)

* Reuse the select-screen machinery (UiComposer, motion-bank player, `modesel_scene.py` object walk): HOME needs packages 19329 + 19328 or 19673, motion bank 19297 sequences 55, 56, 57 / 773, 903, messages 19074/19075 (labels 974, 980, 976, 977, 979, 997, 982, 981 and the table of 4.3), width table 19073 and fonts as for the select screen.
* Oracle state reference: CONTINUE with `*sys == 1`, `sys+0xD14 != 0`, `scr+0xD0` unknown (7- or 8-icon: phase 2 WATCH), possible event popup (4.6).
* Because the 40-frame fade (A = floor(128 k / 40)) and the 20-frame fade-in are generic manager behaviour, implement them once in the scene manager (the C++ select screen already has the fade-in).
* Draw order of the HOME instances is NOT known statically (GUESS: instance list order 0x52, 0x53/0x54, 0x57, 0x55, 0x56, dialog 7; FUN_00246E30 / FUN_002461C0 call `FUN_002224D0` per instance); get it from the phase 2 GS draw trace.

## 6. Phase 2 traces (nothing was run; script times are relative)

Oracle script proposal (reuse the select-screen run: Start at P = 7920 -> select constructor C = P + 91 = 8011; input unlocked at C + 62):
* cross #1 at `X1 = C + 330` (as `t_0`), cross #2 at `X2 = X1 + 150` (CONTINUE -> HOME), idle 700 frames on HOME, then RIGHT x6 (spacing 180 frames, GARAGE ... END GAME; do NOT confirm GO DAY TIME or END GAME), CANCEL (cursor jumps to END GAME), CANCEL again, LEFT x1 ... end. Back up `game/mc0` and `mc1` first: GO DAY TIME -> OK flips `sys+0xD14` (and `+0xD10`); END GAME -> YES -> YES goes to screen 0x01 (save?). Also do a SECOND run with: cross #1, DOWN, DOWN, UP, CANCEL (sub menu navigation without leaving), and a third with cross #1 then cross #2 on item 1 only if the name-entry screen is safe (NEW GAME does not write data by itself, FUN_0023DD80; screen 0x00 may on its own - prefer to skip).

Env traces (names as in mode_select.md 12; `PS2X_TRACE_CALLS` hex without 0x, trailing `r` logs return values):

1. `PS2X_TRACE_CALLS` (sub menu, window P1 - 2 .. P1 + 60): `23DD80,20B7D0,20C0C0,23D070,222850,202450,221590,220410,2221F0,222080,2217C0,222260,2222B0,222720,20CFD0,1D7510,23CC30,216270,216370,316BE0,23A3C0`
2. `PS2X_TRACE_WATCH`: manager `*4FEB98+18,*4FEB98+1C,*4FEB98+20,*4FEB98+30,*4FEB98+34,*4FEB98+48,*4FEB98+4C,*4FEB98+50,*4FEB98+78,*4FEB98+7C,*4FEB98+8C,*4FEB98+8D`; screen object `*4FEBA0+10` (menu state), `*4FEBA0+2C` (target), `*4FEBA0+30` (requested state), `*4FEBA0+CC` (cursor bytes CD/CE), `*4FEBA0+D0` (variant flag HOME / mask select), `*4FEBA0+D4`, `*4FEBA0+E0`, `*4FEBA0+E4`, `*4FEBA0+E8`, `*4FEBA0+EC`, `*4FEBA0+F0`, `*4FEBA0+F4`, `*4FEBA0+F8`, `*4FEBA0+FC`, `*4FEBA0+104`, `*4FEBA0+1F8` (select's flag), `*4FEBA0+BC` (history depth); save `*4FFA58+0`, `*4FFA58+4`, `*4FFA58+8`, `*4FFA58+D10`, `*4FFA58+D14`, `*4FFA58+CD4`, `*4FFA58+210F0`, `*4FFA58+17` (date). Watches are per word (+CD/+CE live in word +CC); `*4FEBA0` re-points when the screen is rebuilt, expect pointer noise at that moment. Also `4FEBB8` pad words (`*4FEBB8+0,*4FEBB8+4`).
3. `PS2X_TRACE_CALLS` (transition and HOME build): `20C230,20F690r,211270,2118F0,20D400,20D720r,20D050,20DAC0,20DCA0,247C90,247B20,244AA0,244980,2454B0,247340,2452F0,239940,353110r,24C070,20CBD0,20C3A0,1D7850,23DA50,1A8EB0,247A70,2461C0,245A30,220410,220330,222850,202450,2221F0,222080,222AF0,227760,21D2C0,21CDA0,2202A0,2227C0,1D7510` (large; use windows: X2 - 2 .. X2 + 45 for the fade-out, X2 + 38 .. C_home + 100 for load and build, then cursor-move windows). `PS2X_TRACE_ALLCALLS` only for single vsync probes (`C_home`, `C_home + 1`).
4. `PS2X_TRACE_FILES=1` for the whole window X2 .. C_home + 100: TOC reads and times of 19329, 19328, 19673, 19633, 19578, 19579, 19513, the common instances, 19297 (motion bank; already loaded for select, check re-read) and the audio stream chunks (3027): gives the load duration `N` and which packages really load.
5. `PS2X_TRACE_GS` windows (draw lists + texture dumps + uploads; scratch dir like `trace_gs_modesel`): (a) `P1 - 2 .. P1 + 45` sub menu open (draws of 19300 rows, icon pop-out, bar growth); (b) `X2 - 2 .. X2 + 45` fade-out (confirm A(k) = floor(128 k / 40), overlay prim type, ALPHA, whether the select screen keeps animating); (c) `X2 + 40 .. C_home + 4` (black / load frames); (d) `C_home .. C_home + 120` (fade-in, seq 55 / 57 fill-in, input unlock time); (e) 2 vsync of static HOME (cursor 0), for the draw list (V and V + 1 for the field pair), and the same for cursor 1 and for an 8-icon variant if reachable; (f) RIGHT press windows (press .. press + 40): art cross-fade (seq 0x387, frame index swap), highlight blink; (g) the CANCEL jump (END GAME highlight) and the YES/NO dialog open (only if END GAME is selected and OK pressed, then CANCEL: this goes to state 2 and back, no data change; the dialog is state 2 -> pop via NO/cancel); (h) the event popup if it appears.
6. Questions the traces must answer (checklist): (1) frames from cross #1 to input unlock in state 1; seq 5 / 6 / 7 stepping; whether item 2 shows for the oracle; the highlighted initial item (CONTINUE or NEW GAME); (2) A(k) of the fade-out and what is drawn until C_home; N (load + teardown vsync); (3) `scr+0xD0`, initial `scr+0xCD/0xCE` (expected 0), whether a popup (state 4) occurs, date and fan numbers (`sys+0x17/18/0xD6C`), the three notice lines (flags `scr+0xE8..F0`), (4) HOME input unlock vsync (expected about C_home + 61), (5) GS draw order of the HOME instances, (6) BGM request value `mgr+0x30` (1 / 2 / 3) and the audio cue ids of `FUN_001D7510` for move / OK / cancel, (7) whether Up/Down are no-ops on HOME and sub-menu wrap-around.

## 7. Open questions

* Which icon's CLUT banks / highlight sprite is used for the HOME cursor frame (group 3 pic 11 has 8 banks): sequences 57 / 773 rotate (cmd 16..22 prop 23); the blink sequence id for HOME (the select screen uses seq 0 through FUN_00220E50 -> FUN_00201...): confirm by trace.
* Meaning of `sys+0xD14` ("night"), `sys+0xD10`, `sys+0xCD4`, `*sys`, `sys+4`, `sys+8`; the type-9 / type-10 event records (`sys+0xD0B8` containers); a decode of `sys` is the next step after the traces (load_system_data.md does not name these fields).
* Message text of the Japanese strings (help bar 0x9EE.., questions 0xA00 / 0xA01, notice lines 0x9FD.., event pages 0xA02..): need a kana/kanji font reader (TOC 19068-19070) before they can be shown in English; the labels (item names) are already ASCII.
* HOME vtable 0x3E1030 slot functions FUN_00217AF0 / FUN_00217BF0 (direction mapping) and the +0x44/+0x48 page hooks of widget 0x3E1030 were not decompiled.
* Screens 0x0A, 0x0B, 0x10, 0x2B, 0x16, 0x0E, 0x0C and 0x00 were only identified by their load lists.

## 8. Oracle runner log (phase 2, 2026-12-04, owner: oracle runner)

### 8.1 Reference save protection (milestone a) - FACT

* The runtime maps `mc0:` to `<elfDirectory>/mc0` (`Path.h` 92, `ps2_runtime.cpp` 430/1320/1339) = `game/mc0` for `game\SLPM_660.22`
  (the `build\ps2xRuntime\Release\mc0` directory exists but is EMPTY and unused; `dist/.../mc0` and RelWithDebInfo/mc0 are not used by
  this runner). Three save folders, 9 files, all dated 2026-11-29 17:26:47 (before the frames_home run of 2026-12-04 11:06..11:09):
  `BISLPM-66022-SYS.00` (system data, 138808 B), `BISLPM-66022-RCQ.00` (71664 B, probably RECORD CHALLENGE / conquest data: GUESS from the
  name), `BISLPM-66022-RTA.00` (71664 B, probably RECORD TOUR / time attack: GUESS), each with `icon.sys` (964 B) and `icon.00` (27806 B).
* Neither CONTINUE nor entering HOME wrote any file in the frames_home run: all mtimes predate the run (FACT: mtime comparison; the
  runtime writes with host `fopen`, which updates mtime).
* Snapshot: `build/native_ref/save_snapshot/mc0/` (NOT committed) with `SHA256.txt`; checker `build/native_ref/save_check.sh`
  (compares `game/mc0` with the snapshot, restores and logs to `save_snapshot/restore.log` when different). It is run before and after
  every runner invocation. SHA-256 (frames_home reference state):

  | file | SHA-256 |
  |---|---|
  | SYS.00/BISLPM-66022-SYS.00 | 84fb14a76f7d41bdaa511ebf852321c41aa81659635fca6a2bd24bf849d5cdaa |
  | RCQ.00/BISLPM-66022-RCQ.00 | 930daf2626b6ffe85847cdb098e1324f6537ff781205f078bc4b6d7ae7c01712 |
  | RTA.00/BISLPM-66022-RTA.00 | f844eaf5198773f6689e898e5823654727049b2e505dfa916ec3bba747dae7c8 |
  | SYS.00/icon.sys | 375c8a45bc5f9776a133618d03271dd187257d18af1fbf78e861381a5ea604d5 |
  | RCQ.00/icon.sys | 646e63b75dc745b9d90d0b40ff3764801e00dce79383815fd86fdbc1ba8cb3de |
  | RTA.00/icon.sys | c13b9f2b9cee98e4f982721910f4f8c0145727164063f4c7966539806b7891bc |
  | icon.00 (all three identical) | aa1155b9b77358d2fe0c00031e4df4c8bff3734dc8cd37def4d3968e16af301d |
* Safety rule for scripts: never confirm NEW GAME, ADVANCE NEW GAME, GO DAY TIME, END GAME -> YES, or any saving OPTION screen.

### 8.2 Save struct map (milestone b) - FACT, details in FORMATS.md section 8b

* `sys` = constant `0x00759320`, a plain chunked copy (0x2000 bytes per vsync, vsync 120..136) of the SYS.00 payload (file offset 0x10..). No
  decompression or transform; the LOAD SYSTEM DATA progress bar is this copy. RDRAM dumps at vsync 8550 and 8900 equal the file except the last u32.
* Header corrections to 4.x / 3.3: the HOME header strip (`FUN_00227C50`, shared with screens 0x2B/2/0x1A/9/0xB) shows days from `sys+0xD10` (140), the
  month/week derived from it (5 M, 4 W with 28-day months, 7-day weeks), NIGHT from `sys+0xD14 == 1` (so `D14` = day(0)/night(1) phase: the earlier "night" GUESS is
  now FACT), the DOLL mark from `sys+0xCE0` (4 = none), CP = `sys+0xD70` x 1000 (963498 -> "963,498,000 CP"), FAN = `sys+0xD6C` (2391).
* Correction to 4.5: message 0x330 (cmd 0x1D) is NOT a date. Its two arguments are message ids `0x650 + sys[0x17]` and `0x688 + sys[0x18]` (here 4 and 5 ->
  messages 0x654 and 0x68D, 4 kana each): the car nickname plate "カミカゼエボルブ" (two words). cmd 0x1E = FAN number via message 0x326.
* Car panel: `FUN_00222AF0` gets a 216-byte car record; for the reference save `sys+0x387C == -1` so the record is `sys+0x3880`; its s16 at +8 is the car model id
  (247). Short name = message `0x142 + id` ("RIV322"), full name = message `0x16 + id` ("RIVAL CAR 322"). "322" is part of those strings.
* Oracle variant facts: `*sys == 1`, `sys+4 == 0`, `sys+0xCD4 == 7` (bit 2 set) -> the 8-icon HOME (`scr+0xD0 == 1`, instance 0x54 = TOC 19673) and the
  ADVANCE NEW GAME row are shown; `FUN_00353110(sys+0xD0B8, 9 / 10)` returns 0 every frame -> no event popup and the ticker line is drawn through `FUN_00222AF0(rec, 1, 0x30E)`.

### 8.3 Runs, clocks and conventions (phase 2) - FACT

* Runs (all `PS2X_GS_BACKEND=gl`, script `132:start:150,140:cross:150,145:cross:150` = Start at V 7920, cross 1 at V 8400, cross 2 at V 8700; logs in
  `build/native_ref/hr/`, not committed): `home2` (CALLTRACE list of 6.3 + WATCH list of 6.2 + FILES), `gs4` (GS trace labels 8395..8905 with DUMPTEX and HOSTDUMP, FILES),
  `cancel1` (script `...,140:cross,148:triangle,152:circle`, GS counts), `home1`/`home3` (RDRAM dumps at vsync 2000, 8550, 8900; ALLCALLS at V 8890). Save hashes were identical
  before/after every run (8.1); no restore was ever needed. All runs reproduced the vsync-keyed events exactly (cross 1 -> `20C0C0` at V 8400, cross 2 -> `20B7D0` at V 8700 in
  every run), only presentation timing is nondeterministic.
* Clocks: `V` = guest vsync (`[CALLTRACE] vsync=`), `L` = GS trace label (draw issued in V is labelled V + 1, mode_select.md 0), `F` = frame index of `frames_home`.
  Measured here: **F = L - 11 = V - 10** at the fade-out (first fade frame F 8691 = L 8702 = first A = 3), at the HOME start (F 8745 = L 8756 = first HOME fade-in draw, A = 121)
  and at the sub-menu press (first change F 8391 = L 8402). (`frames_home` presents are V = F + 16 as in the task note; the content offset is V - 10.)
* Pad words: `P = *(0x4FEBB8)`; `P[0]` (`0xCDD5D0`) is the input lock (1 = input enabled; it is cleared every frame by `FUN_0020B820` while a transition is active), `P[1]` (`0xCDD5D4`)
  the command word: cross 1 / cross 2 write `0x10` at V 8400 / 8700 for exactly one vsync; triangle writes `0x20` (CANCEL), circle also acts as OK (`20CFD0(0)` + state request at V 9120 in `cancel1`).

### 8.4 Answers to the seven questions of 6 (phase 2) - FACT unless marked

1. **Sub menu, cross 1 -> unlock.** Cross read at V 8400 (`FUN_0023DD80` state 0: `20CFD0(0)` OK cue, `20C0C0(menu, 1, 0)`). The state does NOT change at once: `FUN_0023DA50` / state-1 enter hook
   (`FUN_0023EA70`) run at **V 8419** (= press + 19), where `FUN_00222850` starts seq 5 (slot 0, instance `D7CC50` = 0x2A, open) and seq 6 (slot 1, close, parked) in the same vsync. During V 8401..8418
   the select screen runs the 17-step pop-out of the icon bar (instance 0x29, seq 7; GS draw count 195 -> 193 at L 8402, 181 at L 8412), then the 18-step open (199 draws from L 8421, objects complete at
   **L 8439 = 237 draws**: the highlight bar and the three texts appear), input unlock `P[0] = 1` at **V 8439 = press + 39**. Seq 6 is never stepped while the menu stays open.
   Item 2 (ADVANCE NEW GAME) IS shown (3 rows, `scr+0x1F8 = 1`, mask `scr+0xD4 = 7` read from the RDRAM dump), the highlighted initial item is CONTINUE (`scr+0xCE = 0`; frame 8550).
   CANCEL (triangle at V 8880, cue `20CFD0(2)`, state request `20C0C0(menu, 0, 0)` at V 8880): the texts vanish at L 8882 (237 -> 199 draws), the state returns to 0 at **V 8896 (cancel + 16)**
   where seq 4 (slot 0), seq 7 (slot 1) and seq 0xC (slot 2) of instance 0x29 restart (181 draws at L 8896), the icon row refills (193 draws at L 8918) and input unlocks at **V 8935 (cancel + 55)**.
2. **Fade-out and load.** The overlay is ONE black quad per vsync with alpha `A(k) = floor(128 k / 40)`, k = L - 8701, k = 0..40: L 8701 A 0, L 8702 A 3, 6, 9, 12, 16, 19, 22 ... L 8740 A 124, **L 8741 A 128**
   (verified on the GS trace for all 41 labels, one field per label). The select screen keeps drawing underneath (231 draws L 8702..8740, 237 before: 6 draws (3 quads) leave at the first overlay frame **[cause not identified]**).
   `mgr+0x4C` counts 40 -> 1 over V 8700..8738, becomes 0 at V 8739 (`mgr+0x48` = 20 is armed then), `mgr+0x1C` (request 0x0D) is written at **V 8740** (= V0 + 40, as predicted) and the teardown
   (`FUN_0020DAC0`, `FUN_0020D050`, `FUN_0020CBD0` BGM, `FUN_0020D400` load of the HOME list) runs at **V 8741**. Disc reads (TOC ids from the read LBNs): V 8741 TOC 19329 (247 sectors) + 19328, V 8747 TOC 19673 + 19633 + 19578,
   V 8748 TOC 19579 (the common instances stay loaded; only the six HOME packages are read; the BGM stream chunks at V 8473, 8601, 8759, 8861 are unrelated 128-frame stream refills).
   `FUN_0020D720` polls V 8741..8750; **ctor `FUN_00247C90` at V 8750**; `247B20` (instance build) and `247340` (state-0 enter, seq 55 / 56 / 773 start) at **V 8756**. N (load + teardown) = 10 vsync (8741..8750), ctor to enter = 6.
   GS: L 8741 = full black quad (A 128 with 199 draws), L 8742..8750 = 102 draws (the persistent header sprites; the visible frames are black), L 8751..8755 = 0 draws, HOME draws start at L 8756.
3. **HOME state.** `scr+0xD0 = 1` (8-icon variant; instance 0x54 = TOC 19673), initial `scr+0xCD = scr+0xCE = 0` (GARAGE), no popup (`FUN_00353110` returns 0 for type 9 and 10 every frame), notice flags
   `scr+0xE8 / 0xEC / 0xF0 = 0` (no notice lines), `scr+0xE4 = 0xF7` (icon 3 disabled, alpha 38/128 = 0.3 in the GS trace), `mgr+0x20 = 0xF` (previous screen), `mgr+0x7C = 7`. Displayed values: see 8.2 (car nickname word
   ids 4 and 5, FAN 2391, header 140 days / 5 M / 4 W, CP 963,498,000).
4. **HOME input unlock:** `P[0] = 1` at **V 8817 = F 8807 = enter + 61 = ctor + 67** (the 60-frame seq 55 + 1, as predicted).
5. **HOME draw order:** see 8.5 (traced, 375 draws per field at static).
6. **BGM request:** `mgr+0x30 = 2` written at V 8741 (D14 != 0, no type-9 event; FACT, matches 3.3). Sound cue helper `FUN_0020CFD0`: arg 0 at both presses (OK cue); arg 2 on CANCEL; `FUN_0020CFD0(5)` (first-visit stinger) was NOT called
   (`FUN_00229A70` runs every frame of state 0 but no cue). The cue ids inside `FUN_001D7510` were not logged (the function is not reached through the traced guest call path).
7. **Up/Down and wrap-around:** see 8.7 (sub-menu moves, second capture). HOME Up/Down are not exercised yet.

### 8.5 GS draw lists (traced) - FACT unless marked

Source: `gs4` (labels 8395..8905), one static vsync pair per screen, both fields (L 8549 / 8550 sub menu, L 8899 / 8900 HOME). A field is one vsync; the structure is that of mode_select.md 15 (fb0 backdrop stage, field
buffer 140 / 210 with the field copy, field objects, trailing CLEAR strips). Texture identity = last host upload to the draw's `tbp0` before the draw, matched byte-wise against the TOC entries (`pN` = TIM2 picture N of the
package); `?` = not resolved by the match (flat pixel data or shared VRAM slot), a role guess follows in brackets. Sub-menu field-to-field differences (L 8549 vs 8550): FBP (140 / 210 alternate), XY (half field row offset), UV
(parity row phase of the copy strips), 6 vertex colours (blink) and the CBP of 2 CLUT slots; the HOME pair differs the same way (275 XY, 40 UV, 2 RGBA).

**Static sub menu, L 8549 (237 draws, 38 runs)**; all textured draws ABE 1, ALPHA 0x44, TEST 0x30000 unless noted; "tri-pair" = 2 triangle draws = one quad:

| # | n | target | tex (tbp / psm / size / csa) | colour / alpha | identity |
|---|---|---|---|---|---|
| 0 | 20 | fb0 | clear strips (tme 0, uv 2816,512) | 0,0,0,0 | fb0 CLEAR |
| 1 | 1 | fb0 | gradient quad | 0/20/75/128 .. 27/53/120/128 | 19298 backdrop shape |
| 2 | 2 | fb0 | 12576 / 19 / 512x512 / cbp 10736 cld 1, x 335..640 | 128 | 19298 p12 (car art, right half; CLUT p12) |
| 3 | 20 | field | field CLEAR | 0 | |
| 4, 5 | 20 + 20 | field | tbp 0 / CT32 (fb0 read-back), alpha reg 0x40000000a8 and 0x4000000068 | 128 | glow copy of fb0 (2 taps x 20 strips) |
| 6 | 2 | field | gradient quads | 0/20/75, 13/36/97, 27/53/120 | bar background shape |
| 7 | 1 | field | 11680 / 20 / csa 3, x -0.5..343, y 96..224 | A 64 | 19298 p2 |
| 8, 9 | 1 + 1 | field | 10752 csa 5 (128x16); 10912 csa 4 (256x512) | 128 | 19298 p4, p3 |
| 10, 11 | 1 + 1 | field | 12320 (CLUT 19298 p1); 12192 / 19 cld 1 | A 26; 128 | 19298 p1 (shine), p11 |
| 12..16 | 2 + 1 + 1 + 1 + 4 | field | 11168 csa 10 (p8) ; 10784 csa 8 (?) ; 11680 csa 7 (?) ; 11168 csa 6 (p5) ; 10752 csa 0 (p0 x 4) | A 38, 38, 26, 26, 26 | 19298 icon rings / VS pair / car silhouette strips |
| 17 | 6 | field | 10720 / 20 / 128x128 / csa 1 | 128 | 19299 p0 (the six icon pictures, drawn here at their pop-out positions) |
| 18, 19 | 1 + 1 | field | 10688 csa 9 (?) ; csa 11 (19299 p3) | A 102 | 19299 label bar pieces |
| 20..28 | 3 x 3 | field | grey row bars, bottom row first: right cap 128x32 csa 2 = **19300 p2**, middle 32x32 csa 0 = 19300 p0 (stretched), left cap 64x32 csa 9 = **19300 p1** | A 90 (0.7) | rows at y 167.75 / 151.75 / 135.75 (screen 336 / 304 / 272), x 79.5 .. 319.5 |
| 29, 30 | 1 + 2 | field | 128x32 csa 11 (?) and 32x64 csa 12 = **19300 p4** (x 2) | A 74 | gold highlight of row 0: centre x 119.5..279.5, caps at x 87.5 and 279.5 (y 135.75..147.75) |
| 31 | 45 | field | 10688 / 20 / 512x128 csa 0, sprites, TEST 0x3000d | 128 | font atlas **19072**: "CONQUEST MODE" (13, incl. space) + "CONTINUE" (8) + "NEW GAME" (8) + "ADVANCE NEW GAME" (16), spaces drawn |
| 32 | 3 | field | notex | 0 / 0,0,0,38 / 11,23,94 / 192 | bottom bar strips |
| 33..36 | 1 each | field | 10720 csa 0 (256x16), 10688 csa 5 (128x16), csa 3 (64x32), 10720 csa 2 (256x32) | 128 | 19241 p0, p3, p2, p1 (help bar: footer, SELECT, OK, CANCEL) |
| 37 | 20 | field | trailing field CLEAR | 0 | |

Sub-menu row geometry (field coordinates; screen y = 2 x field y): bars at x 79.5..319.5 (240 px wide: 32 + 176 + 32), rows 16 field rows (32 px) tall, pitch 16 (32 px); texts at y ~ 133 / 149 / 165 + glyph cell; the CONQUEST MODE label stays at
its icon-screen place ((47.5, 116.75) first glyph). Row text X: first glyph x = 47.5 for the label; item texts start x ~ 100-110 (centered). **[exact text x not extracted: the 45 glyph sprites are in `gs4.err`]**.

**Static HOME, L 8899 (375 draws, 77 runs, 8-icon variant, cursor GARAGE)**:

| # | n | target | content (tex tbp / csa) | alpha | identity |
|---|---|---|---|---|---|
| 0 | 20 | fb0 | clear strips | 0 | |
| 1 | 1 | fb0 | full-screen quad 183/182/175 (light grey) | 128 | background fill |
| 2 | 2 | fb0 | 11776 / 19 / 512x256 / cld 1, x -0.5..287.5, y 47.5..303.5 | 128 | **19329 p2** (art frame of the cursor item = engine bay for GARAGE; CLUT p2) |
| 3 | 3 | fb0 | notex gradients (153/154/146, 183/182/175 with A 0 / 128) | | grey sweep panel |
| 4, 5 | 1 + 1 | fb0 | 10880 csa 5 (**19329 p12**), 10752 csa 3 (?) 256x256 | 128 | curtain wedges |
| 6..8 | 3 | fb0 | 11264 / 512x512 csa 10 (19329 p15, drawn twice at x -320 and -0.5), csa 11 (?) | A 115 | big arc bands |
| 9, 10 | 1 + 1 | fb0 | 11008 csa 13 (**19329 p20**), 11264 csa 12 (**19329 p19**) | A 77 | arc shading |
| 11 | 3 | fb0 | 10720 csa 14 64x128 (ident 19298 p0 is unreliable) | A 26 | the three idle streaks (seq 56) **[guess]** |
| 12..14 | 20 + 20 + 20 | field | field CLEAR, glow copy of fb0 (2 taps) | | as the select screen |
| 15..20 | 6 | field | 10720 csa 5 / 7 / 14 etc. (32x128, 128x128, 64x128), x 239.5..623.5, y 59.75..75.75 | 128 | car-nickname plate: left cap, stretched middle, right cap, plus the FAN badge **19329 p0** (64x32 at x 479.5..527.5) |
| 21..26 | 2 + 1 | field | notex gradient bars + **19329 p16** 128x16 slanted caps at (215.5, 111.75), (231.5, 95.75), (247.5, 79.75) | A 19 | the three grey info rows (empty here) |
| 27..29 | 1 + 1 + 1 | field | 10720 csa 8 / 7 / 6 = **19329 p15, p14, p13** at x 583.5..615.5, y 107.75 / 91.75 / 75.75 | 128 | side marks (marker, flag-like, hand marks) |
| 30 | 12 | field | tbp 0 / PSMT4 / sprites, CLUT 19069 | 128 | **kana font 19069 (16 px cells)**: nickname 8 glyphs + FAN digits 4 at x 295.5..607.5, y 62.75..70.75 |
| 31 | 8 | field | 10720 / 128x128 / csa 2 at x 31.5 .. 615.5 (pitch 72 px), y 151.75..191.75 | 128 | 8 icon frames (19328 pic 10 80x80) |
| 32 | 1 | field | 10688 csa 10, x 31.5..111.5 | A 62 | cursor highlight (19328 pic 11), blink alpha |
| 33..40 | 8 | field | 10784 csa 8, 7 ; 10816 csa 9 ; 10752 csa 4, 3, 2, 1 (icon pictures, last first) | 128, icon 3 A 38 | 8 icons = 19328 pictures 8, 7, ?, 5.., 4, 3, 2, 1 (x 535.5, 463.5, 391.5, 319.5, 247.5, 175.5, 103.5, 31.5) |
| 41, 42 | 1 + 1 | field | 10688 csa 3 / csa 5 (-0.5..303.5, y 131.75..147.75) | A 102 | label bar ("GARAGE") |
| 43 | 1 | field | 10688 / 128x32 csa 0 at (31.5, 111.75) | A 64 | **19328 p0** "HOME" bitmap (alpha 0.5, as 4.3) |
| 44 | 6 | field | font atlas 19072 sprites at (31.5, 136.75) | 128 | label "GARAGE" |
| 45..51 | 2 + 20 + 6 + 30 + 8 + 3 | field | glyph sprites of a 256x256 atlas (tbp 10688, csa 0 / 4 / 3, **unidentified**) at x 405..629, y 23.75..55.75; notex bar 0/0/0/38 .. 192 | 128 | car info panel text (4WD / TURBO / SPECIAL / "RIV322" / "RIVAL CAR 322" / kg PS rpm / cc kg-m rpm), 64 sprites **[atlas TOC not identified]** |
| 52..63 | 12 | field | 19301 p23, p0 (CT32 clut), p3, p12 x2, p13, p9, p8, p35, p19, p1 | 128 | shared header (TOC 19301, drawn by `FUN_00227C50`): NIGHT / DAY panel, digits 1 4 0 "DAYS", 5 M, 4 W, weekday, rank tag |
| 45, 46 | 2 | field | 19304 p7, p0 at (325.5, 23.75) | 128 | CP counter frame (TOC 19304) |
| 64 | 4 | field | notex bottom bar strips | 0 / 38 / 11,23,94 / 48,69,126 | |
| 65..68 | 1 each | field | 19241 p0, p3, p2, p1 (footer, SELECT, OK, CANCEL) | 128 | help bar bitmaps |
| 69..73 | 23 | field | tbp 0 / PSMT4 sprites, CLUT 19068, y 196.75..207.75 (11 field rows = 22 px) | 128 | **kana/kanji font 19068 (22 px cells)**: the help line (23 glyphs) |
| 74, 75 | 11 + 1 | field | 19072 atlas glyphs at (470.5, 11.75) .. (612.5) and a 32-px "CP" cell at (591.5, 11.75) | 128 | CP digits "963,498,000" (11 glyphs incl. commas) + CP |
| 76 | 20 | field | trailing field CLEAR | 0 | |

(Identification caveat: HOME has no `tbp` re-use free of ambiguity: shared slots 10688 / 10720 / 10752 / 10784 are re-uploaded before almost every draw, so the table above labels each run with the picture whose bytes were uploaded last;
runs marked `?` or "ident unreliable" matched flat pictures. The ordering and geometry columns are exact; draw order within the field buffer = table order.)

### 8.5b Japanese text: which font - FACT

The select / HOME item labels, CP digits and the help-bar words use the 32x32 Latin atlas TOC 19072 (TIM2, 512x128 PSMT4; sprites with TEX1 0x340, TEST 0x3000d). All Japanese (kana and kanji) is NOT in that atlas: it comes from the glyph
fonts TOC 19068 (22 x 22 px glyph, 32 x 22 cell, 352 B cells, 2069 cells), 19069 (16 x 16, 128 B cells, ~2083 cells) and the alternate sets 19070 / 19071 (462 / ~740 cells); the message code IS the cell index (`Font.cell_offset(code)` in `kaido_ui.py`,
header fields 0x16 / 0x10 = glyph size, first cell 0x1B0, cell size 0x160 / 0x80). On the GS side every glyph is uploaded to block 0 (tbp 0, PSMT4, CLUT from the font's own bank) right before its sprite is drawn (HOME: 12 glyphs of 19069 for the nickname + FAN digits, 23 glyphs of 19068 for the help line).
Verified by decoding: message 0x654 / 0x68D (codes 223 273 223 240 / 220 270 285 264) rendered from 19069 and 19068 give "カミカゼ" + "エボルブ", message 0x9EE (the HOME help line for GARAGE) renders "ガレージでレースの準備や情報の閲覧を行います。" exactly as in the oracle frame.
So the existing font reader covers everything HOME shows; the native port needs the 19068 / 19069 glyph path (per-glyph upload is only an artefact of the PS2 VRAM budget).

### 8.6 Event timeline (milestone d) - FACT; F = frame index of `frames_home` (F = L - 11 = V - 10)

| event | V (guest) | L (GS label) | F |
|---|---|---|---|
| cross 1 read, `20C0C0` state request, OK cue | 8400 | 8401 | 8390 (first pixel change F 8391, big motion F 8393) |
| icon-bar pop-out seq 7 (17 steps; 195 -> 193 draws at L 8402, 181 draws from L 8412) | 8401..8418 | 8402..8419 | 8391..8408 (F 8408 diff 0.000) |
| state-1 enter hook, seq 5 (open, 18 steps) and seq 6 (parked) started | 8419 | 8420 | 8409 |
| open growth (199 draws) | 8419..8437 | 8421..8438 | 8410..8427 (diff 0.0 -> 0.65 -> 0.14) |
| objects complete (237 draws: highlight, texts), P[0] = 1 (input unlock) | 8438 / 8439 | 8439 | 8428 (diff spike 1.24, 8429 1.15) / unlock F 8429 |
| static sub menu (blink only) | 8439.. | 8439.. | 8430..8690 |
| cross 2 read (`20B7D0(menu, 0x0D, 1)`, `mgr+0x4C = 40`) | 8700 | 8701 (A 0) | 8690 |
| fade-out A = floor(128 k / 40), k = 0..40 | 8700..8740 | 8701..8741 | 8691..8730 (F 8691 first darker, mean RGB 80.57; F 8730 mean 1.06; F 8731 0.00) |
| black frames (L 8741 full A 128 quad, L 8742..8750 102 header draws not visible, L 8751..8755 no draws) | 8741..8755 | 8741..8755 | 8731..8744 (mean 0.00) |
| `mgr+0x4C` = 0 / `mgr+0x1C = 0x0D` written | 8739 / 8740 | | |
| teardown + HOME load start (TOC 19329, 19328; 19673, 19633, 19578 at V 8747; 19579 at 8748) | 8741..8750 | | |
| HOME ctor `FUN_00247C90` | 8750 | | |
| HOME first draws, fade-in A = int(128 (20 - c) / 20): 121, 115, 108, 102, 96, 89, 83, 76, 70, 64, 57, 51, 44, 38, 32, 25, 19, 12, then 0 | 8755..8772 | 8756..8773 (c = 1..18) | 8745..8762 |
| overlay gone (F 8763 diff 12.3) | 8773 | 8774 | 8763 |
| instance build `247B20`, state-0 enter `247340`: seq 55 (60 frames), seq 56 (idle loop), seq 773 (45 frames) start (c = 0) | 8756 | | |
| curtain / panel sweep seq 55 c 0..40 | 8756..8796 | 8757..8797 | 8746..8786 (diff 8.3 per frame while fade-in, then 0.3..2.5) |
| draw-count steps: +16 (255) the last (8th) icon starts, c = 28 | 8784 | 8785 | 8774 |
| +6 (261): cmd 42 / 35-37 sweep start, c = 40 | 8796 | 8797 | 8786 (F 8786 diff 1.9, ramp to F 8801 2.5) |
| +24 (285): alpha fills c 50 | 8806 | 8807 | 8796 |
| +88 (375): art / info rows complete, c = 60 | 8816 | 8817 | 8806 (diff spike 1.5 at F 8806) |
| HOME input unlock `P[0] = 1` (c = 61) | 8817 | | 8807 |
| HOME static | 8818.. | 8818.. | 8808.. (diff < 0.03) |

Remarks: (1) the 40 frames of the fade-out are exactly the V0..V0+39 draws plus k = 40 at L 8741; the HOME fade-in is the generic 20-frame overlay (c = 1..18 visible), identical to the select screen's.
(2) The HOME "wipe" F 8746..8805 of the capture notes is the fade-in (F 8745..8762) overlapping the seq-55 curtain sweep (c 0..40); seq 56 (3 pale idle streaks, 140-frame loop) and the cursor blink run afterwards.
(3) Presents are not 1:1 with logic frames (doubled / dropped presents appear as zero or double diffs in `home_framestats.csv`).
(4) Uncertainty +-1: the first HOME draw label (8756) precedes the `247340` call logged at V 8756 by one frame (the instance list is already built at 8755 by `FUN_00247C90`'s own build or the logged vsync counters differ by one at that point); all F values above come from GS labels (exact) and the frame-stat jumps agree (F 8745 first HOME frame).

### 8.7 Second capture `frames_home2` and sub-menu cursor timeline (milestone e) - FACT unless marked

Capture: `build/native_ref/frames_home2`, script `132:start:150,140:cross:150,143:down:150,146:down:150,149:up:150,152:up:150,156:cross:150`, frames F 7850..9704 (1855 frames, 1.6 GB, `ring_*` files from the game are also present).
Frames below 7850 were deleted by a side process while the run was going (the dumper has no lower bound). Pre-press identity check: F 7850..7905 byte-identical to `frames_title` (0 of 56 differ, 1st attempt, no retry needed).
Save hashes identical before and after (8.1); the script never confirms NEW GAME / ADVANCE NEW GAME. Press vsyncs observed: Start 7920, cross 8400, down 8580, down 8760, up 8940, up 9120, cross 9360 (every `P[1]` pulse at the expected V).
The cursor starts on CONTINUE (row 0, `scr+0xCC = 0x80000000`), so the final cross is on CONTINUE as intended and leads to HOME (the same transition as 8.6).

| move | press V | `scr+0xCC` (`0x8000_0000 + (row << 16)`) | first changed frame F | visual |
|---|---|---|---|---|
| down 1 (CONTINUE -> NEW GAME) | 8580 | 0x80010000 written at V 8580 | F 8569..8571 (diffs 0.66, 0.64 then 0.02) = V - 11 .. V - 9 | highlight bar jumps to row 1 in ONE frame pair, no slide |
| down 2 (-> ADVANCE NEW GAME) | 8760 | 0x80020000 at V 8760 | F 8749..8751 (0.46, 0.53) | jump to row 2 |
| up 1 (-> NEW GAME) | 8940 | 0x80010000 at V 8940 | F 8929..8931 (0.68, 0.67) | jump back to row 1 |
| up 2 (-> CONTINUE) | 9120 | 0x80000000 at V 9120 | F 9109..9111 (0.62, 0.58) | jump to row 0 |

Findings: (1) the cursor index changes in the same vsync as the press (no delay) and the highlight is redrawn at its new row on the next presented frame; the two spike frames are the old highlight leaving and the text colour of the rows swapping, the following drift (0.02..0.15) is the highlight blink only.
(2) No wrap-around was exercised (the script never presses up on CONTINUE / down on ADVANCE NEW GAME); **[guess]** wrap not present; question 7 for the sub menu is only partly answered. HOME-level Up/Down remain unexercised.
(3) Cross on CONTINUE (V 9360): `scr+0xD4` (item mask) 7 -> 2 -> 7 is the single-vsync press marker; fade-out first visible F 9350 (V - 10), mean brightness falls linearly 82.1 -> 0 over F 9350..9392 (~40 frames), black F 9393..9404, fade-in from F 9405, HOME art visible by F 9425 (mean 159) and static at 130.6 from F 9475.
`scr+0xD4 = 0` at V 9410 and `scr+0x10 = 0` at V 9415 mark the teardown of the select screen (**timing differs from 8.6 only by the cursor path**; the sequence is the same as the CONQUEST -> CONTINUE transition of `frames_home`, shifted by +660 frames: CONTINUE is read at V 9360 here against V 8700 in `frames_home`; measured by the Python reference, which scores the same with the build start moved by +660).

### 8.8 Open questions / guesses (phase 2)

* Sub menu wrap-around and HOME-level Up/Down/Left/Right handling: not exercised (the cursor-wrap needs one more capture with `up` on CONTINUE; no save risk).
* Seq 6 (close) stepping on CANCEL: the draw counts and timings in 8.4 item 1 are measured (`cancel1`), but the seq-6 frame-by-frame content was not captured as frames (no frame dump of that run).
* 8.5: atlas of the car-info panel text and some shared-slot textures are not TOC-identified (flagged `?`); exact glyph x positions of the sub-menu texts are in `hr/gs4.err` only.
* The 6-draw drop at L 8702 and the 1-vsync offset at HOME build (8.6 remark 4) have no identified cause.

## 9. Python reference (2026-12-04): `native/tools/home_scene.py`, `compose_home.py`, `kaido_save.py`

Files: `kaido_save.py` (read-only save reader, `--dump` prints the fields), `home_scene.py` (scene), `compose_home.py` (CLI scorer, reuses the
`compose_modesel` renderer: progressive candidates, `--deinterlace-aware` metric by default, `--field-aware` legacy, `--mode field` = the oracle's own two-stage
structure for diagnosis, `--regions` per-region error shares, `--first L` build start label, `--oracle DIR`). Nothing is read from an oracle pixel; no game or
save bytes are stored. The save is opened with mode `rb` only (`game/mc0`, else the protected copy in `build/native_ref/save_snapshot/mc0`).

### 9.1 Save fields read (`kaido_save.py`, FORMATS 8b offsets)

`+0x00` usable save, `+0x04` and `+0xCD4` (bit 2) -> 8-icon variant, `+0x17 / +0x18` nickname word ids, `+0xD10` days (header: min(n, 999), month `((n-1)/28)%12+1`, week
`((n-1)/7)%4+1`, weekday `(n-1)%7`), `+0xD14` night flag, `+0xD70` CP (x 1000), `+0xD6C` FAN, `+0x387C / +0x3880` current car record -> model id `+8` (247). The popup check
(`FUN_00353110` on the `+0xD0B8` container) is NOT decoded: the reader returns `None` and the scene assumes no popup (true for the reference save, FACT 8.4).
Reference values: 140 days / month 5 / week 4 / weekday index 6 (SUN) / night / CP 963,498,000 / FAN 2391 / car 247 / 8 icons.

### 9.2 Mechanisms (all data-driven unless marked)

| part | how it is drawn |
|---|---|
| backdrop, curtains, arcs, info rows, side marks | object walk of TOC 19329 (parts in reverse order, depth first, layer >= 12 -> backdrop stage), sequences 55 (build, c = 0..60) and 56 (idle streaks, period 141) from motion bank 19297; CLUT bank 1 on cmd 43 / 44 (`FUN_002461C0`) |
| art frame | cmd 48 / 49 frame = `FUN_00245940(cursor)` table (cursor 0 -> frame 2); both quads drawn (identical picture; cmd 48 should be invisible at the end, no visible effect) |
| icon row | TOC 19673 (8 icons) / 19328 (7), sequence 773 / 57; generic reverse order reproduces the traced order; group 3 (picture 11, 80x80, CLUT bank 0..7 by the sequence) = frames, group 2 (picture 10) = gold highlight of the cursor icon only, blink alpha = sequence 0 (period 31, starts c = 61, peaks measured at F 8838 / 8869 = 8807 + 31 n: matches), group 1 = icons; icon 3 alpha 0.3; at night the 5th icon uses picture 9 (arrow + sun, "GO DAY TIME"), by day picture 5 |
| nickname plate, FAN | text helpers cmd 29 / 30 of 19329 drawn with glyph font 19069 (16 px, advance 16; FAN digits advance 8, codes 1..10), alignment kind 18 centre / 20 right (node word +4 = 17 left, 18 centre, 20 right: FACT from the boxes) |
| item label | text helper of the icon package, message of the cursor item (974 ...), Latin atlas 19072, advances from 19073 |
| help line | message `0x9EE...` through glyph font 19068 (22 px cells, advance 11 below code 130, 22 otherwise), origin (24, 394) from the trace |
| help panel | TRACED constants: the HOME help panel is taller than the select screen's: shadow gradient (alpha 0 -> 38, y 376..392), grey (192) panel y 392..448, blue tab (x 16..24, y 393..414), dark line y 390..392 replace the three shapes of 19241 (its sprites are walked as usual) |
| header strip | walk of TOC 19301: digits = pictures 8 + digit (right aligned in 4 / 3 / 3 slots, higher slots hidden), panel p12 = picture 18 + night, banner p20 = picture 22 + night (weather: clear), weekday p13 = picture `[33, 37, 38, 36, 32, 34, 35][weekday]` (alphabetical FRI MON SAT SUN THU TUE WED = 32..38), CLUT bank of p0 = night |
| CP | helper p11 of 19301, kind 20 right aligned, digits of `format(cp, ',') + ',000'` (comma = atlas cell 21) + "CP" ligature cell 33 with CLUT bank 4 (TRACED) |
| car panel | TOC 19304 group (4WD / NA-TURBO badges: picture 7 = TURBO for model 247 [TRACED table `CAR_TURBO`, database lookup `FUN_00185C10` not implemented]) and its 16 text helpers in the narrow font TOC 19067 (256x192 PSMT4, 24x16 cells, cell = message code, fixed pitch 10, unit labels 24); name rows from messages `0x16 + id` / `0x142 + id` (ids < 709 are in TOC 19074), the five-dash value fields and the unit cells are TRACED constants for model 247 (no database values shown), class row text "SPECIAL" TRACED |
| fade-in | overlay A = int(128 (20 - c) / 20), c = L - first + 1, c = 1..18 (generic manager) |

Texts (nickname, FAN, label, car panel text and its badge group) are drawn only from c >= 60 (the +88 draw step of 8.6): FIT from frames 8780-8800 (no text before), cross-checked with the trace.
Timing: first HOME draw label `first` = 8756 (frames_home; 9416 in frames_home2), sequence counter c = L - first - 1.

### 9.3 PSNR (deinterlace-aware, x = 639 dropped, `compose_home.py --range A B`)

| window (frames_home) | frames | min dB | mean dB | `--mode field` (oracle structure, field-aware metric) |
|---|---|---|---|---|
| fade-in (A 121 .. 0) | 8745-8762 | 29.58 | 38.79 | |
| build (curtain sweep, icons, text pop at c = 60) | 8763-8805 | 27.57 (F 8782) | 30.00 | min 28.67 / mean 36.5 over 8744-8810 step 2 |
| black -> build total | 8744-8810 | 27.57 | 33.35 | |
| static HOME + blink | 8808-9084 | 29.11 (F 8900) | 29.90 | min 32.80 / mean 34.92 (step 10) |
| frames_home2 build (first = 9416) | 9400-9470 | 27.57 (F 9442) | 37.05 | |
| frames_home2 static | 9470-9704 | 29.11 (F 9560) | 29.90 | |

The frames_home2 numbers equal those of frames_home frame by frame (F 9442 = 8782 + 660), which confirms the +660 shift and that the scene is a pure function of the build start.
Per-region share of the squared error on the static window (`--regions`): help line + footer 46 %, CP digits 21 %, car panel text 13 %, nickname / FAN plate 5 %, label 4 %, art + arcs 11 %
(mean 26 per px), icon row 4 % (mean 14), header 2 %; rows and side marks are exact (1.2).

**The 35 dB target is NOT reached on HOME** (29-30 dB static). Diagnosis (FACT, measured): 90 % of the error is in small text and icon edges, i.e. in the oracle's two half-height fields. A glyph is a 22 / 16 / 32 px cell
point-sampled to half height; the two fields of one frame sample texel rows that differ by one full-height row (help line: field A prefers a progressive dy of +1 (MSE 299), field B dy = -1 (332), the parity-independent
compromise dy = 0 gives 347 / 348, a two-row mean 503 / 532 at best), so a progressive candidate cannot follow both. Rendering the same scene in the oracle's own two-stage structure (`--mode field`) reaches 32.8 min / 34.9 mean on the
static window, so about 5 dB of the gap is the interlace sampling that the parity-independent rule forbids to fit; the remaining 2 dB is blink phase / sub-pixel differences. All geometry (x, alpha, order, banks) of the 375-draw list was checked against the traced list:
backdrop stage draws identical (positions, alpha 115 / 77 / 26, UV), icon row x 31.5 + 72 i, text x exact (an x shift of 1 px costs 4x the error).

#### 9.3a Text-exclusion rule (DESIGN.md section 7): PSNR on everything except text rectangles

`compose_home.py --text-mask` (rects from the scene's own draws: glyph cells of fonts 19067 / 19068 / 19069 / 19072 and the
19301 digit / weekday pictures, + 2 px / 2 rows margin, `HomeScene.is_text_item`; `--write-rects` for `compare_native.py --exclude-rects`).
Excluded pixels: 13.6 % on the static HOME (all texts shown), 6.7 % before the texts pop at c = 60 (header digits and weekday only).

| window | frames | excluded | min dB | mean dB | frames < 35 dB |
|---|---|---|---|---|---|
| fade-in | 8745-8762 | 6.7 % | 31.73 (F 8761) | 44.77 | 3 |
| build (before the text pop) | 8763-8805 | 6.7 % | 29.41 (F 8782) | 35.43 | 16 |
| static HOME + blink | 8808-9084 | 13.6 % | 34.85 (F 9055) | 40.83 | 16 of 277 (34.85 .. 34.99) |
| frames_home2 build + static | 9400-9704 | 6.7 / 13.6 % | 29.41 (F 9442) | 41.20 | same frames as frames_home (+660) |

(Unmasked: 29.11 min / 29.90 mean static.) Static HOME: the 16 frames under 35 are the lowest-blink phases (period 31:
8837, 8868, 8899-8900, 8930 ... 9054-9055), all within 0.15 dB of the bar. What is left there (F 9055, text masked): icon row 79 % of the remaining
squared error (the cursor icon with its highlight, picture edges point-sampled per field: the same interlace limit as text), art + arcs 19 %, header 5 %,
everything else under 1 % (rows, CP, car panel, plate, label, help are all exact outside the text). The fade-in / build frames below 35: the oracle's
fast curtain sweep (blue arc edge moves several px per field, the two fields show different positions, fixed progressive rule cannot follow) and
the icon / header fly-in at F 8777-8785 and 8797-8804, not text. Not fitted: no model change was made for this rule (BLINK_LOW 0.25 / curtain timing would
be a fit to these frames).
Per-frame text rects of a visual check: `scratchpad textcheck` PNGs (oracle above, reference below, 3x) for F 8900.

### 9.4 Facts, fits, guesses

FACT: object trees, sequences used, banks (cmd 43 / 44 bank 1), alpha values, draw order, text positions and fonts, help panel shape, peak positions of the blink (period 31), the +660 shift, text-visible-from c = 60.
FIT: text visibility c = 60 (scan by eye on 8780-8806), first-draw label offset (sequence counter c = L - first - 1, `SEQ_DELAY`), blink start c = 61 (select rule; peaks agree with the frames), blink low point 0.3 (0.25 fits the alpha series and the traced 62/128 slightly better but gives no PSNR gain).
GUESS: hidden cmd 48 art (alpha) during the build (art not visible before c = 60 in the model either: matches the oracle by eye), car-database values (dashes only for model 247), "SPECIAL" class row text, weekday index 0 = Monday, the 7-icon variant (never rendered here), popup path.
Open: exact alpha curve of the HOME highlight blink (a plateau of 4 frames in the oracle alpha series is frame pacing, not logic); the idle streaks (seq 56) phase is 0.5 px off at F 8900 (x -42.8 vs -43.3 traced), i.e. the loop restart rule of sequence 56 is +-1 label uncertain; Up / Down / Left / Right cursor moves on HOME are implemented only as a static `cursor` parameter (no art cross-fade 903, no move blink restart).

### 9.5 Sub menu re-check with the traced draw list (section 8.5, L 8549)

The 45 glyph sprites of the traced list (CONQUEST MODE 13, CONTINUE 8, NEW GAME 8, ADVANCE NEW GAME 16, spaces drawn) were compared with `SubmenuScene.items`: all 45 x positions equal (traced x + 0.5 = pen), y = 2 (traced y + 0.25) (the 1 px TEXT_DY rule), all alpha 128, same order of rows. So text placement and alpha were already exact; the remaining 0.01 dB (34.99 at F 8488) is the documented
two-field glyph-edge limit. Tried, no gain: doubling every glyph at two vertical offsets with half alpha (-2 .. -3 dB), blink low point 0.2 (34.79). `modesel_submenu.py` is unchanged (before = after: static 34.99 min / 35.04 mean, open 35.05, fade-out 35.04).

## 10. HOME cursor and OK on GARAGE (2026-12-04, static + `garage_a1` trace + `frames_garage` numbers)

Sources: decompiles `build/native_ref/re/home_cur/w1..w9.c` (FUN_00217AF0/BF0, 217380/210, 1ED560, 23CC30/D0F0/D070/D940, 220330/410/E50/CE0, 221590, 201B20/A70/B90, 202450/380, 2454B0, 244980/AA0, 2452F0, 20B820/B730/B750, 245940/59C0, 227760, 2221F0), data dumps (vtable 0x3E1030, command table 0x3C68A8, label / help tables 0x3D8780..0x3D87F0), the oracle run `build/native_ref/hr/garage_a1.err` (script `132:start,140:cross,145:cross,150:up,153:down,156:right x7 every 3 s,177:triangle,180:left x6,198:cross`; presses at V 9000 up, 9180 down, 9360 + 180 k right (7x), 10620 triangle, 10800 + 180 k left (6x), 11880 cross) and numeric frame diffs of `build/native_ref/frames_garage` (script in the scratchpad, regions: art x 0..288 y 48..304, icon row y 300..385, label y 262..296, help y 390..425).
`garage_runs.md` did not exist when this was written: the cross-check below is against the raw trace and frames, not against the runner's notes. V = guest vsync, L = V + 1 (GS label), F = frame index = V - 10 at the content level (8.3). "c" = vsyncs since the press vsync V (c = 0 at V).

### 10.1 Order inside one HOME vsync (FACT: CALLTRACE order at V 8900, repeated in `garage_a1`)

`FUN_00211270` -> `FUN_002118F0` -> `FUN_0020C3A0` -> **`FUN_002454B0`** (update: `FUN_0020B820`, pad -> cursor widget `FUN_0023CC30`, cues, `FUN_00244980` / `FUN_00244AA0`) -> **`FUN_00247A70`** (redraw dispatcher; its jump table lands in the body of `FUN_002461C0`: art swap `FUN_00220330`, label `FUN_002221F0`, blink `FUN_00220E50`, help bar `FUN_00227760`) -> overlay `FUN_0020C230`. So a cursor change and ALL its visual consequences are issued in the SAME vsync V as the press (c = 0). Measured: `P[1]` pulse, cursor word `0xD6CC7C` change, `20CFD0`, `220E50(a1 = new cursor)` all carry `vsync = V` (e.g. V 9360).

### 10.2 Item table, mask and art frame (FACT: ctor FUN_00247C90, FUN_00245940 / 002459C0, tables 0x3D8780.. 0x3D87E0)

Cursor byte: `scr+0xCE` (8-icon, `scr+0xD0 == 1`; oracle) or `scr+0xCD` (7-icon). The icon-row widget stores `{mask by value (+0xC), pointer to the cursor byte (+0x10)}`; masks `0xF7` (8-icon: bits 0,1,2,4,5,6,7) and `0x77` (7-icon: bits 0,1,2,4,5,6). Bit 3 is clear in both: TIE-UP SPONSOR is skipped (the mask never changes in this build).

| idx (8-icon) | item | label msg | help msg | art frame (cmd 48/49 picture, 19329) | OK target |
|---|---|---|---|---|---|
| 0 | GARAGE | 974 (0x3CE) | 0x9EE | 2 | screen 0x0A |
| 1 | MYSTERIOUS SHOP | 980 (0x3D4) | 0x9F5 | 10 | 0x10 |
| 2 | GO PASS | 976 (0x3D0) | 0x9F0 | 4 | 0x0B |
| 3 | TIE-UP SPONSOR (masked, never selectable) | 977 | 0x9F1 | 5 | (0x2B, unreachable) |
| 4 | GO DAY TIME | 979 (0x3D3) | 0x9F6 | 6 | state 1, not a target |
| 5 | OPTION | 997 (0x3E5) | 0x9F3 | 7 | 0x16 |
| 6 | KAIDO THEATER | 981 (0x3D5) | 0x9F4 | 9 | 0x0E |
| 7 | END GAME | 982 (0x3D6) | 0x9F8 | 8 | state 2 (dialog, cursor NO) |

7-icon variant (never seen live): idx 0..6 = GARAGE, SHOP, GO PASS, SPONSOR (masked), GO DAY TIME, OPTION, END GAME; labels 0x3D8780 = 974, 980, 976, 977, 979, 997, 982; help 0x9EE, 0x9F5, 0x9F0, 0x9F1, 0x9F6, 0x9F3, 0x9F8; art frames 2, 10, 4, 5, 6, 7, 8 (FUN_002459C0); END GAME = idx 6.

### 10.3 Step table, state 0, input enabled (`P[0] == 1`, no popup) - FACT unless marked

Command word `P[1]` (a 1-vsync pulse at the press): 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL. Vtable 0x3E1030: +0x0C UP = FUN_0023D7C0 (no-op), +0x10 DOWN = FUN_0023D7A0 (no-op), +0x14 LEFT = FUN_00217AF0, +0x18 RIGHT = FUN_00217BF0, +0x1C OK / +0x20 CANCEL = no-op widget slots (OK and CANCEL are handled in FUN_002454B0 itself).
`FUN_001ED560(mask, cur, step)`: repeat `cur += step` (step -1: from 0 jump to 31; step +1: from 31 jump to 0) until bit `cur` of the mask is set. Therefore **wrap-around exists**, **item 3 is skipped in both directions**, and a move is "blocked" only if the mask has a single bit (never here). The widget result byte: 0 = moved without wrap, 1 = moved with wrap, 2 = blocked (cursor unchanged). Widget also runs `FUN_00217CF0` every frame (step 0: moves the cursor to the next set bit if it sits on a clear one; no-op for HOME).

| input at V | cursor byte | cue `FUN_0020CFD0(n)` | everything else |
|---|---|---|---|
| RIGHT | 8-icon: 0->1, 1->2, 2->4, 4->5, 5->6, 6->7, **7->0 (wrap, result byte 1)**; 7-icon: ..., 6->0 | `n = 3` for result byte 0 AND 1 (trace: V 9360..10260 `20CFD0(3)` from 0x24566C with a2 = 0, V 10440 the wrap press `20CFD0(3)` from 0x24567C with a2 = 1) | 10.4 |
| LEFT | 8-icon: 7->6, 6->5, 5->4, 4->2, 2->1, 1->0, **0->7 (wrap)**; 7-icon: 0->6 (the wrap LEFT at idx 0 was NOT in the trace: derived from code, FACT-by-code only) | `n = 3` (same code path; trace V 10800..11700, 6 LEFTs, all result 0) | 10.4 |
| UP, DOWN | unchanged | **no cue** (trace: V 9000 and 9180: no `20CFD0`, no cursor WATCH hit); result flag 0 | nothing: art, label, help, blink phase unchanged (frames: label / help / art diffs 0 around F 8990 and 9170; the blink reset seen there at F 8992 / 9178 is the periodic 31-frame loop, 9178 - 8992 = 6 * 31) |
| CANCEL (0x20) | jumps to END GAME: `scr+0xCE = 7` (or `scr+0xCD = 6`), no state change, no history push (FUN_00244980: not in states 1/3/4/5) | `n = 2` (`uVar9 & 4` is set in state 0: 7 or 6; trace V 10620: `20CFD0(2)` from 0x2456B8). `n = 4` would only occur in states 1/4/5 | same visual consequences as a move (10.4); CANCEL while already on END GAME: nothing changes (art / blink / label untouched), cue 2 still plays |
| OK (0x10) | unchanged | `n = 0` (cue 5), at V | `FUN_00244AA0` state-0 switch (10.6); input then dead |
| any other bit (0x40, 0x80, 0x200 ...) | table entries exist (vtable +0x24.. no-ops) | none | none |

Gating: `cmd = 0x100000` (no match) if `P[5] & cmd == 0`, or if `P[0] != 1` (unless cmd == 0x80000). `P[0]` is cleared by `FUN_0020B820` whenever the in/out animation flags or `mgr+0x48` (fade-in) or `mgr+0x4C` (fade-out) are nonzero. **No lock after a cursor move**: nothing in the move path writes `P[0]` or any animation busy flag (FACT: code; the traced presses were 180 vsync apart so this is not exercised dynamically - trace request 1). Auto-repeat of held directions lives in the pad layer, not analysed (GUESS: none inside the first 9 vsync as in mode_select.md 4.6).

### 10.4 What a LEFT / RIGHT / CANCEL move starts (c = 0 at V) - FACT unless marked

All of this runs in the redraw of vsync V (10.1), driven by the new cursor value `n`:

1. **Label**: `FUN_002221F0(inst 0x54, cmd 0x1B, msg[n])` is issued EVERY vsync (7-icon: inst 0x53 cmd 0x18): the label text is the new message at V (drawn L = V + 1). No transition on the text. **Help bar**: `FUN_00227760(help[n])` every vsync, same: new text at V. Frames: label / help regions change at F = V - 10 (mixed field pair) and F = V - 9 (full), then are static (e.g. V 9360: label 9.79 / 9.10, help 13.3 / 13.2 at F 9350 / 9351, 0.0 from 9352).
2. **Art cross-fade** (`FUN_00220330(widget = inst 0x52 + 0x4C, frame - 2)` every vsync; widget words: `[0x1C]` cur, `[0x1D]` prev, `[0x1B]` sequence 0x387, `[0x1E]` base 2, cmd 0x30 = 48 = old layer, cmd 0x31 = 49 = new layer). State: `cur` = art frame of the cursor item, `prev` = frame shown on the old layer.
   * At V: if `frame != cur`: `FUN_00201A70` (slot 13 keys written to their end values), `prev := cur`, `cur := frame`, `FUN_00202450(inst, slot 13, seq 0x387, no loop)` (counter 0). Then (prev != cur and the slot is still running) the slot is stepped once, so **c = 0 evaluates the first key at V**.
   * Sequence 0x387 (903): length 10, one track `obj 48 prop 15 (alpha) type 1 (smoothstep): 0:1.0, 10:0.0`. alpha48(c) for c = 0..10 = **1.0, 0.972, 0.896, 0.784, 0.648, 0.5, 0.352, 0.216, 0.104, 0.028, 0.0** (`MotionBank.seq(903).value(48, 15, c)`), then stays 0.
   * Each vsync c = 1..10 the slot is stepped again (the helper `FUN_00201B20` steps while the slot runs); the step at c = 10 writes alpha 0 and clears "running". At c = 11 (V + 11) `prev := cur` and both cmd 48 and cmd 49 show the NEW picture (alpha48 stays 0, invisible).
   * cmd 48 (old picture `2 + prev - 2`) is drawn ABOVE cmd 49 (new picture; parts are walked in reverse order, p49 first): visible result = old art fading out over the new art. c = 0: alpha 1 (no visible art change yet). Cmd 49 is not animated by this sequence (alpha 1 from sequence 55).
   * Second move before c = 10: `prev := cur` (the FIRST move's target, not the art that was visible), `cur := new`, restart at c = 0 with alpha 1.0: the old layer pops to the intermediate picture at full opacity (FACT by code, not seen in the trace).
   * Frames (`frames_garage`, art region diff per frame, label share removed): bell from F = V - 10 .. V + 2 (0.08, 0.36, 0.99, 1.88, 2.51, 2.84, 2.99, 2.82, 2.52, 1.89, 1.06, 0.36, 0.0 for F - V = -10 .. +2), centre F = V - 4.0; the model (c = 0 at F = V - 10, diffs at F - V = -9 .. 0) centres at V - 4.5: **+- 1 frame, the extra half frame is the 2-field presentation blur** (GUESS). Identical for RIGHT (V 9360), the wrap RIGHT (V 10440) and CANCEL (V 10620, peak F 10616 = V - 4).
3. **Highlight blink restart** (`FUN_00220E50(widget = inst 0x54 + 0x4C, n, 4)`, group 0x1E, 8 children = the 80x80 highlight sprites at x = 31.5 + 72 i; 7-icon group 0x1B): runs when `FUN_0020B750() == 0 && FUN_0020B730() == 0` and no type-10 event, i.e. only while no fade-in (`mgr+0x48 == 0`), the menu target equals the current screen id, the in-animation flag `menu+0x1C == 0` and `mgr+0x4C == 0`. When `n != widget[4]`: old highlight child hidden (`FUN_00201900(obj, 8)`), new child shown (`FUN_002018E0`), `FUN_00202380(inst, slot 15, target = new child, seq 0, loop)` restarts the blink with counter 0, then **the slot is stepped in the same call** (every `FUN_00220E50` call ends with `FUN_00201B90(slot 15)`): **blink phase reset: alpha = 1.0 at V (c = 0)**.
   * Blink alpha for c >= 0 since the last reset: `k = c mod 31`, `alpha = seq0(k)`: 1.0 at k = 0, `0.3 + 0.7 * (1 - smoothstep(k / 30))` for k = 0..30 (0.998, 0.991, ... 0.65 at 15, 0.3 at 29 and 30), reset to 1.0 at k = 31 (period 31, 8.4 / mode_select.md 7).
   * Without a move the same call keeps stepping the blink every vsync; the blink is first started at c = 61 after the HOME constructor (unlock) and the loop reset phase is `F_first + 31 n` (F 8807 + 31 n; confirmed here: resets at F 8992, 9178 (= 8992 + 6 * 31), 9350 (move) ...).
   * Frames (icon region means, new icon 1 at V 9360): old icon 94.58 -> 82.06 (c = 0, mixed 88.32 at F = V - 10, full at F = V - 9), then monotone rising to 90.98 at c = 29, **next reset at F 9381 / 9382 = 31 frames later**; the previous cursor icon drops to the unhighlighted value 98.79 (mixed 94.75 at F = V - 10).
4. **Other effects**: none (no cue other than the move cue, no other sequence started, no input lock, no header / car panel change; those do not depend on the cursor). The idle streak (seq 56, slot 1 of inst 0x52, looping) is stepped every vsync by the redraw and is independent of the cursor.

### 10.5 Cue ids (FACT: `FUN_0020CFD0` switch, `FUN_001D7510(cue, 0x60, 0x3C)`)

`n -> cue id`: 0 -> 5 (OK), 1 -> 4, 2 -> 6 (CANCEL), 3 -> 7 (cursor move, wrap included), 4 -> 8 (blocked / error: never in HOME state 0), 5 -> 0x0F (secret button sequence done, not played in the oracle). Moves use `n = 3` (cue 7), CANCEL on HOME `n = 2` (cue 6), OK `n = 0` (cue 5). Mapping of cue ids to audio is not identified; the `FUN_0020CFD0` argument is what the trace records.

### 10.6 OK (0x10) in state 0 (FUN_00244AA0) - FACT

`FUN_0020CFD0(0)` then `FUN_00244AA0`. Index = `scr+0xCE` (8-icon). 0 -> `FUN_0020B7D0(menu, 0x0A)`; 1 -> 0x10; 2 -> 0x0B; 3 -> 0x2B (unreachable); 4 -> `scr+0xDC = (len < 6 ? 0 : len - 4)`, state 1 (TODAY'S RESULT, 4.7); 5 -> 0x16; 6 -> 0x0E; 7 -> `scr+0x104 = 1`, state 2 (YES / NO). Every `FUN_0020B7D0` arm is entered with `$a2 = 1` (set at 0x244D60, not clobbered; trace: `20B7D0 a1 = 0x0A a2 = 1` at V 11880), so the 40-frame fade-out is armed for all five targets. After the switch: `FUN_0020C0C0(menu, 0, 0)` (state request 0, no counter), `FUN_0023D070(list, 0)` (page 0 re-entered), history push `{0, 0}` (`scr+0xBC` 0 -> 1). The menu state stays 0.

### 10.7 What HOME does during the 40-frame fade-out to 0x0A (V0 = the OK vsync; measured V0 = 11880)

| V | event (trace unless marked) |
|---|---|
| V0 | pad `P[1] = 0x10`; `20CFD0(0)`; `20B7D0(menu, 0x0A, 1)`: `menu+0x28` (0xD6CBDC) 0x0D -> 0x0A, `mgr+0x4C` (0xD6CA9C) 0 -> 0x28 -> 0x27 in the same vsync (the overlay decrements it later in V0); `20C0C0(menu, 0, 0)`. The redraw of V0 still draws the highlight but does NOT step the blink: `FUN_0020B750()` is already 1 (`menu+0x28 != mgr+0x18`), so `FUN_00220E50` is skipped (FACT: code) and instead the else branch sets cmd 48 / 49 to the current art frame. Overlay quad A(0) = 0 (invisible) |
| V0 + 1 | `FUN_0020B820` sees `menu+0x28 != mgr+0x18` and raises the redraw flag (`menu[8] = 1`), which calls vtable +0x30 = `FUN_00246E30` -> `FUN_00220CE0(highlight widget, 0)`: **all 8 highlight sprites hidden** and `widget[4] = -1`; it is re-raised every vsync of the fade, `FUN_00220E50` is never called again. The highlight is gone from the draw of V0 + 1 (L = V0 + 2) until the screen is torn down. Frame evidence (icon 0 / icon 1 mean ratio, cursor on icon 0): 1.004 at F = V0 - 10, mixed 1.039 at F 11871 (= V0 - 9), 1.077 at F 11872 and a constant 1.075 for the rest of the fade = the unhighlighted ratio (1.083 / 1.087 measured with the cursor elsewhere); a blink that kept running would reset to 0.89 at F 11877 (it does not) and a frozen blink would stay at about 1.00. Same mechanism explains the unexplained 6-draw drop at L 8702 in the select -> HOME fade (8.4 item 2): GUESS-consistent, same hook at the select screen |
| V0 .. V0 + 40 | HOME keeps updating and drawing everything else: all 374 other draws unchanged; idle streak seq 56 keeps stepping (`FUN_00222720(inst 0x52, 1)` is unconditional in the redraw), label / help / car panel / header static, art cross-fade (if one was running) finishes; input dead (`P[0] = 0` while `mgr+0x4C != 0`, no press can start anything). Overlay: ONE black quad, `A(k) = floor(128 k / 40)` at L = V0 + 1 + k, k = 0..40 (8.4 item 2; measured frame mean 1.83 at F 11910 = k 40, 0.00 from F 11911) |
| V0 + 39 | `mgr+0x4C` -> 0 (11919); `mgr+0x48 = 0x14` armed |
| V0 + 40 | `mgr+0x1C` (0xD6CA6C) 0x0D -> 0x0A (11920) |
| V0 + 41 | teardown: leave hook `FUN_002452F0` is called with menu state 0 and target 0x0A: **it does nothing** (it acts only for states 4 / 5, and for state 1 with target 0x0C where it calls `FUN_00239940`); load of the 0x0A list `FUN_0020D400` (11921), `FUN_0020D720` polled 11921..11932 |
| V0 + 53 | GARAGE constructor FUN_00273FF0 (`221590` from 0x273DE4 at V 11933); black frames F 11911..11922 (V0 + 41 .. V0 + 52 content), first GARAGE pixels F 11923 (frame mean 3.6, 10.5, 17.7 ... 143 at F 11942: its own 20-frame fade-in) |

So N (teardown + load + constructor) is 12 vsync for 0x0A, against 9 for 0x0D after the select screen. The screen id `mgr+0x20` seen by GARAGE's constructor is 0x0D. BGM chooser result for 0x0A (`FUN_0020CBD0`) was not read.

### 10.8 Implementer summary (Python / C++)

```
state0 per vsync V (after unlock, c_home >= 61), pad cmd at V:
  if cmd in (LEFT, RIGHT): n = step(cursor, -1/+1, mask 0xF7, wrap 31<->0); cue(3)   # always moves
  elif cmd == CANCEL:      n = 7;           cue(2)          # 6 in 7-icon
  elif cmd == OK:          cue(0); fade-out(target[cursor]) # 10.6 / 10.7
  else (UP, DOWN, ...):    n = cursor                       # nothing
  cursor = n
  redraw(V):
    label = LABEL[cursor]; help = HELP[cursor]                       # immediately
    art:   if ART[cursor] != cur: prev = cur; cur = ART[cursor]; a_c = 0; running = True
           if prev != cur:
               if running: alpha48 = A903[a_c]; a_c += 1; running = (a_c <= 10)   # steps at c = 0..10
               else:       prev = cur                                            # at c = 11
           (A903[0..10] = 1.0 .972 .896 .784 .648 .5 .352 .216 .104 .028 0.0)
           draw cmd 49 = pic ART[cur] (alpha 1), then cmd 48 = pic ART[prev] (alpha alpha48) on top
    blink: if cursor != hl: hl = cursor; blink_c = 0 ; alpha = seq0(blink_c % 31) ; blink_c += 1   # alpha 1.0 at V
           only while not fading out and not in the unlock animation
    fade-out (after OK): highlight hidden from V0 + 1; blink not stepped; overlay A(k)
```
`running` details: the slot runs from the start vsync until the step at c = 10 has been executed (11 steps, c = 0..10); `prev := cur` happens at c = 11.

### 10.9 Corrections to earlier sections (this section wins)

* 1 / 4.6 / 4.2: UP/DOWN are no-ops without cue (FACT, was GUESS); LEFT = vtable +0x14 = FUN_00217AF0 (step -1), RIGHT = +0x18 = FUN_00217BF0 (step +1) (FACT, was GUESS); wrap-around exists (RIGHT at END GAME -> GARAGE; LEFT at GARAGE -> END GAME by code), item 3 skipped both ways (FACT, trace: 0, 1, 2, 4, 5, 6, 7, 0 and 7, 6, 5, 4, 2, 1, 0).
* 4.6: the move cue is `FUN_0020CFD0(3)` for wrap too, cancel is `FUN_0020CFD0(2)` in state 0; the blocked cue (4) is never used on HOME state 0.
* 9.4 "no art cross-fade 903, no move blink restart": both specified in 10.4. 9.2 blink: the blink stops (and the highlight disappears) during the fade-out to another screen (10.7).
* 8.8 / 8.4: "HOME-level Up/Down/Left/Right: not exercised" -> answered; the 6-draw drop at L 8702 is the highlight hide (10.7, GUESS-consistent).

### 10.10 Open questions and trace requests

* Not exercised dynamically: LEFT at idx 0 (wrap to END GAME), rapid / held presses (input lock, art restart pop, pad repeat), the 7-icon variant, popup states.
* Trace request A (oracle, cheap, no save risk; same base script): after HOME unlock press `left` once at V 9000 (LEFT on GARAGE), then `right` at V 9180 and again at V 9183 (3 vsync apart), then hold `right` (pad mask pulses) for 90 vsync from V 9360. Env: `PS2X_TRACE_CALLS=2454B0,23CC30,220E50,220330,20CFD0,2221F0,227760,201B90` windows V 8998..9004, 9178..9200, 9358..9380; `PS2X_TRACE_WATCH` the cursor word `0xD6CC7C`, `0xCDD5D0` (`P[0]`), `0xCDD5D4` (`P[1]`). Answers: wrap LEFT result, no input lock, art restart pop, auto-repeat timing.
* Trace request B (OK window only, V0 - 2 .. V0 + 6 around the `garage_a1` OK at V 11880): `PS2X_TRACE_CALLS=246E30,220CE0,220E50,220330,20B750,20B730,20B820`; confirms the highlight hide at V0 + 1 and the skipped blink step at V0; GS draw counts at L V0 + 1, V0 + 2 (expect 375 -> 374).
* Meaning of the unknown widget at `scr+0x224` (`vtable+0x44` called every frame by FUN_002454B0) and `FUN_00229A70(scr+0x2BC)`: not read (no visible effect in the traces).

## TODAY'S RESULT data

FACT (FUN_00245A30; compared with PCSX2_ref, 46 dB or better, text included). Offsets in `sys`, 16 bit unless noted:

| Offset | Value | Text part of 19579 |
|---|---|---|
| +0x24 / +0x26 | wins / losses in all | 0x4B / 0x4D, percentage 0x4F |
| +0x60 / +0x62 | wins / losses today | 0x4A / 0x4C, percentage 0x4E |
| +0x64 + 4i (s32) | rival number of entry i | name = message 0x6C0 + number, part 2 + 3 x row |
| +0x5F8 (s32) | number of entries | |
| +0x5FC + 4 x rival | losses, then (+2) wins against this rival today | parts 4 + 3 x row, 3 + 3 x row |

- TODAY / TOTAL (0x48, 0x49) use CLUT bank 4. The nickname is message 0x330 in the big font.
- Five rows show. The sixth row (group 13, part 49) is only used while the list moves (sequences 0x20A / 0x20B, more than 5 entries); the native list jumps by one row instead (not compared: the save has 2 entries).
- Loading behind the black picture: 22 labels to the day HOME, 6 to the night HOME.
