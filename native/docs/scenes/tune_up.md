# TUNE UP screen (screen id 0x2C) and the path to the test course - static study

Status: static reverse engineering only (Ghidra 12.1.4 headless on a copy of the project; no oracle, no emulator).
Marks: **FACT** = read from code/data (address given), **GUESS** = inferred. Addresses are EE RAM / ELF virtual addresses.
Same framework as `garage.md` section 1 (screen vtable, FUN_0020B820, FUN_0020B7D0, pad words `P = *(0x4FEBB8)`).
Budget ran out before the whole chain was traced: sections 5 and 7 list what is still open.
**Update 2026-12-12: sections 8 (0x2C 2D render recipe), 9 (0x2A 2D recipe and states) and 10 (open) were added; they supersede the GUESSes of sections 0, 2, 3 on row labels (decoded: row 4 = TEST RUN), orientation (HORIZONTAL row of 5 icons) and 3D layer (kind 2, same as GARAGE).**

## 0. Summary
- FACT: TUNE UP is screen **0x2C**, constructor **FUN_002F84A0** (switch FUN_0020DCA0), vtable **0x3E2BF0**. It is a 2D menu with its own
  state machine (menu states 0..4), not a 3D screen of its own.
- FACT: from GARAGE the cursor starts on **row 0** (previous screen 0x0A takes the default branch, `scr+0xCD = 0`).
- FACT: the five rows of state 0 go to: row 0 -> screen 0x26, row 1 -> screen 0x25 (or state 2), row 2 -> state 1 (sub menu) -> screen 0x17,
  row 3 -> screen 0x15 (or state 4 popup), row 4 -> screen **0x2A**.
- FACT: screen 0x2A's OK handler (FUN_00351C30), in its states 7, 8, 9, builds the race descriptor (FUN_0034D250) and requests screen **0x34**
  (`FUN_0020B7D0(menu, 0x34, 1)`). Screens 0x1E, 0x33, 0x34, 0x35, 0x36 share one constructor FUN_002CDD70 (vtable 0x3E2910).
- GUESS: row 4 -> 0x2A -> 0x34 is TEST RUN -> TEST COURSE -> confirm -> confirm. Not proven: the row labels are message ids (0x1E5..0x1E9 in
  state 0; 0x216 / 0x217 in the sub menu) whose glyph strings were not decoded, so "TEST RUN" is an inference from the only 0x2C target
  that ends in a race descriptor.

## 1. SAVE SAFETY VERDICT (most important)
**Verdict: no memory-card write and no write to the persistent save payload found on the path GARAGE -> 0x2C -> 0x2A -> 0x34 up to and including
the race-descriptor build. One in-RAM sys write exists (section 1.2) and is a one-time initialisation; it only reaches the card if the game later saves.**

### 1.1 Memory card (FACT, direct-call reachability)
- FACT: every libmc write-class wrapper is called from exactly one function, the command executor **FUN_0014D3C0**: sceMcOpen 0x125488,
  sceMcMkdir 0x1255B0, sceMcWrite 0x125950, sceMcFlush 0x1262E8, sceMcDelete 0x1261C8 (callers: FUN_0014D3C0 at 0x14D434 / 0x14D49C / 0x14D4B0 /
  0x14D4CC / 0x14D554). Not individually checked for callers: sceMcFormat 0x1260F8, sceMcSetFileInfo 0x1263A8, sceMcRename 0x126578,
  sceMcUnformat 0x1266D0 (they were in the reachability target set, see below).
- FACT: FUN_0014D3C0 is called only from FUN_0014D7D0, whose address is stored as data by FUN_0014D950 (0x14DA0C): a worker/thread entry
  fed by requests. So the card I/O is asynchronous and a menu function can only trigger it by queuing a request, not by a direct call.
- FACT (call-graph BFS over `jal`, depth 14, script Reach.java, in the scratchpad): none of the nine card wrappers listed above is reachable by
  direct calls from
  - the 0x2C vtable (ctor FUN_002F84A0, update FUN_002F7140, OK FUN_002F6C10, FUN_002F73F0, FUN_002F7820, redraw FUN_002F8280, enter FUN_002F7F90,
    poll FUN_002F7E30, draw FUN_002F7C40): 724 functions reached, no hit;
  - the 0x2A vtable (ctor FUN_0034D6E0, update FUN_003523A0, OK FUN_00351C30, FUN_0034D250, and vtable entries 0x351B80 / 0x351B40 / 0x351AA0 /
    0x351040 / 0x350CD0 / 0x350940): 664 functions, no hit;
  - the 0x34 vtable (ctor FUN_002CDD70, update FUN_002C6340, entries 0x2CDCB0 / 0x2CBFF0 / 0x2C6750 / 0x2CBFB0 / 0x2CBEC0 / 0x2CADE0 / 0x2CA720 /
    0x2C9F90): 685 functions, no hit.
- GUESS (limits of this check): indirect calls (`jalr`, vtable dispatch, callbacks) are not followed, and a *request flag* that the main loop turns
  into a save was not searched for. HOME's save question uses such a flag (`FUN_0031CE40(1)`, home.md section 8). I did not find the equivalent
  setter in the 0x2C / 0x2A OK handlers, but I did not enumerate all flag setters.
- NOT CHECKED: GARAGE item 1 -> 0x2C transition itself (FUN_00273470, only reads the cursor and calls `FUN_0020B7D0(menu, 0x2C, 0)` per garage.md);
  return to GARAGE after the test run; what happens inside the race itself (course load and result handling).

### 1.2 Writes to the sys block (FUN_00313B20(0) = `*(0x4FFA58)`) (FACT)
- FUN_002CDD70 (ctor of 0x34 / 0x1E / 0x33..0x36): if `*(s16*)(sys+0xEC66) == 0` it calls **FUN_00315870(sys+0xD4C4)**. That function writes
  `sys+0xD4C4 + 0x17A2 = sys+0xEC66 = 1` (s16), zeroes 10 words at `sys+0xD4C4..+0xD4EB`, then sets bits in a 0x108-bit set (words 0..8) and a
  0x13-bit set (words 9..) from FUN_0031F6B0 / FUN_0031F640 (reads of tables). One-time initialisation of a record; skipped once `sys+0xEC66 != 0`.
  GUESS: in a played save `sys+0xEC66` is already 1, so the write does not happen; for the reference save this was not read.
- FUN_002CDD70 also READS `sys+0xEC68` (s16) and `sys+0x21D40` (int). FUN_00351C30 reads `sys+0x21D40` and the current car record
  (`sys+0x387C == -1 ? sys+0x3880 : sys+0xE48 + 0xD8 * index`, list link at `sys+0xE40`, `sys+0xD74/0xD76`); it copies the 216-byte car record into
  the screen object (`scr+0x240..`), it does not write it back (reads only in the code seen).
- FUN_0034D250 (race descriptor builder): calls `FUN_00313B20(0)` and discards the result (no sys access seen in the decompilation); writes only
  the race work area `*(0x4C9188) + DAT_003B1E84 * 0xFB0` (4 slots of 0xFB0 bytes, reset by FUN_001B09C0), the globals `DAT_003B1E94 = 1`, `DAT_003B1E80/84/88/8C/90/9C`
  (by FUN_001B09C0 / FUN_001B0870), and, if `race[+0xF04] == 1`, a 2-entry ring at `0x4FEBD8 + ((0x4FEBD4 + ++*0x4FEBD0) & 1) * 0x30` (FUN_001B0870).
  None of these is inside `sys` (GUESS: the 0x4C9188 area is a separate race work buffer; `sys` lives at `*(0x4FFA58)`).
- FACT: FUN_002F6C10 (0x2C OK handler) only reads sys: copies the current car record and `sys+18000` (0x4650) block to the stack for tests, calls
  FUN_0035C670 / 0035C680 / 0035C610 / 0035C530 / 001860E0 on stack copies.
- NOT CHECKED: whether FUN_0035C610 / FUN_0035C520 / FUN_0035C540 etc. write through a pointer into sys (they are called on stack copies in 0x2C).

### 1.3 End of the test run (GUESS)
- GUESS: results are kept in the race work area and the 2-entry ring at 0x4FEBD8 (FUN_001B0870 copies `race+0xF08..0xF34` there when
  `race[+0xF04] == 1`). Whether the end of a test run writes money / records to `sys` or queues a save was not examined. Do not assume the
  test run is save-neutral at its end: run `save_check.sh` before and after the first oracle test run, as the CLAUDE.md rule already requires.

## 2. Screen 0x2C layout (FACT, vtable 0x3E2BF0)
| vtable off | function |
|---|---|
| +8 dtor | FUN_002F8420 |
| +0x10 build | FUN_002F8370 (instantiates resource list, `scr+0x1EC` count, `scr+0xD4..` instance pointers) |
| +0x14 leave | FUN_0020C030 (shared) |
| +0x18 | FUN_002F8330 (release resources) |
| +0x1C update | FUN_002F7140 |
| +0x20 redraw | FUN_002F8280 (state 0,2,4 -> FUN_002F7820; state 1,3 -> FUN_002F73F0) |
| +0x24 state-enter | FUN_002F7F90 |
| +0x2C poll | FUN_002F7E30 |
| +0x30 draw | FUN_002F7C40 |

- Resource list (0x3C5D70, 31 entries, terminator 0xFFFE): identical to GARAGE's list: 0x00..0x09, 0x25, 0x26, 0x27, 0xF7, 0xF1..0xF6, 0x143, 0x123,
  0x124, 0x151, 0x0A, 0x0E, 0xEF, 0xF0, 0x4F, 0x15F, 0x19. TOC ids are as in garage.md section 2 (0x123 = 19500, 0x124 = 19501, 0x151 = 19556,
  0x15F = 19568). So TUNE UP loads no new 2D package compared with GARAGE.
- Screen object fields (FACT from ctor): `+0x1EC` resource count; `+0xBC` menu-state stack depth, stack at `+0x34 + 8*i` / `+0x3C + 8*i`;
  `+0xCD` = main cursor row (0..4), `+0xCE` = sub-menu cursor (0..2), `+0xC0..0xC8` cursor result of FUN_0023CC30, `+0x38` cursor widget list.
- 3D layer (FACT by absence): none of the 0x2C functions touches the 3D layer (no calls to FUN_0020F230 / FUN_0020F690 in the decompiled 0x2C
  functions). GUESS: the 3D layer object kept by GARAGE (kind 2) stays alive; garage.md section 11.2 records `scr+0x1F0 = 0` (no camera apply)
  for prev 0x2C, i.e. GARAGE itself does not drive the camera when returning from 0x2C. Kind picked by FUN_0020F690 for 0x2C was not read.
- Initial cursor (FACT, FUN_002F84A0): `scr+0xCD` by previous screen `mgr+0x20`: 0x2A -> 4, 0x15 -> 3, 0x17 -> 2 (also enters state 1 and sets
  `scr+0xCE = *(FUN_0020DAB0()+200)`), 0x25 -> 1, 0x26 -> 0, anything else (including GARAGE 0x0A) -> 0.
  `scr+0x1F0`-like field `puVar6[0x34] = 0x1F` is the cursor widget item count parameter (GUESS).

## 3. State machine and rows of 0x2C (FACT, FUN_002F6C10 = OK, FUN_002F7140 = update)
State 0 (main list, 5 rows, texts 0x1E5..0x1E9 set in FUN_002F7F90 on instance 0x151 slots 0..4):
| row (`scr+0xCD`) | OK action |
|---|---|
| 0 | `FUN_0020B7D0(menu, 0x26)` |
| 1 | if car field `bStack_1c < 2` and `FUN_0031CDD0(..) != 2` -> `FUN_0020B7D0(menu, 0x25, 1)`; else state 2 |
| 2 | state 1 (sub menu) |
| 3 | if `bStack_1c < 3` -> `FUN_0020B7D0(menu, 0x15)`; else state 4 |
| 4 | `FUN_0020B7D0(menu, 0x2A)` |
(`bStack_1c` = a byte of the 216-byte car record, GUESS: the car's tune / grade level; states 2 and 4 are popups, FACT that they use the
generic "pop to stored state" rule below.)
State 1 (sub menu on instance 0x15F, texts 0x216 / 0x217 in slots 0 / 1; instance 0x151 rows 2 and 3 hidden): OK checks by `scr+0xCE`
(0: car byte test, 1: bit count over 0x30E flags from `sys+18000` block must be non-zero, 2: parts-mask test) -> if OK `FUN_0020B7D0(menu, 0x17, 1)`
else state 3 (error popup). States 2 / 3 / 4 handled with the stack at `+0xBC`: OK in 3 pops back to the last state-1 entry, OK in 2 or 4 pops to
state 0 entry.
CANCEL (pad 0x20, FUN_002F7140): pops the state stack; if the stack is empty (state 0) -> `FUN_0020B7D0(menu, 0x0A, 0)` = back to GARAGE
(a2 = 0, no 40-frame fade). Cue helper FUN_0020CFD0: 2 on CANCEL, 0 on OK, 3 / 4 on cursor moves.
GUESS: the main list is vertical (UP = 1 / DOWN = 2 of dispatch table 0x3C68A8); orientation not read from the widget (instance 0x151 with
FUN_00222850 / FUN_00221590 and count 0x15).

## 4. Buttons and timing (FACT unless marked)
- Command word `cmd` per update: `(P[5] & P[1]) == 0 ? 0x100000 : (P[1] == 0x80000 ? 0x80000 : (P[0] == 1 ? P[1] : 0x100000))` (same code in
  FUN_002F7140, FUN_003523A0, FUN_002C6340; identical to garage.md 11.3). Cursor dispatch table 0x3C68A8: 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT,
  0x10 OK, 0x20 CANCEL.
- OK = 0x10, CANCEL = 0x20. FACT from home.md section 10 (traces): cross writes 0x10, triangle writes 0x20, circle also acts as OK.
  Input scripts: `cross` for OK, `triangle` for CANCEL.
- Extra masks seen on 0x34 (FUN_002C6340): 0x2000 and 0x1000 cycle options in its states 4/5/6 (`scr+0x300` mod 3, `scr+0x301` / `scr+0x2C8` toggle).
  Which physical buttons these are was not mapped (the oracle pad naming of home.md: circle = 0x2000? not verified, GUESS).
- Input lock: `P[0]` is 1 only when the framework's in/out animation and fade counters are idle (FUN_0020B820, garage.md 11.4).
  0x2C: poll FUN_002F7E30 returns the busy flag of motion slots of instances 0x151 (slot 3) / 0x15F (slot 0) in state 1 and of 0x151 slot 0..
  `FUN_00222720(inst, slot)` in state 0 (cursor row-dependent: for `scr+0xCE`/`+0x1E8`-like test `!= 2`, `!= 4`). So input is accepted when those
  sequences end. Their lengths were not read (the 2D motion sequence ids are set by FUN_002F7F90: state 0 -> sequences 0x1E5..0x1E9 on instance 0x151
  with FUN_00222850, cursor motion 0x15 on `inst+0x4C`).
- Frames before 0x2C accepts input: GUESS (not measured): same as GARAGE: 40-frame fade-in is not applied (GARAGE -> 0x2C request used a2 = 0, so
  `mgr+0x4C` stays 0 and there is no 40-frame fade-out), entry animation roughly 35 frames. Recommended script spacing: wait >= 90 frames
  (1.5 s of 60 vsync) after the OK that opened 0x2C before the next button, and >= 90 frames between presses (GARAGE traces used 150 frames per
  press, the safest spacing known; `PS2X_INPUT_SCRIPT_VSYNC=1` units are 60 vsync, so one unit = 1 s).
- Per press unlock after a cursor move: GARAGE had no lock after a cursor move (garage.md 11.3). 0x2C update has the same structure
  (cursor moves processed every update); no extra lock seen (FACT for FUN_002F7140: no `P[0]` write other than through FUN_0020B820).

## 5. Screen 0x2A (FACT where marked), target of row 4
- Ctor FUN_0034D6E0 (switch FUN_0020DCA0 case 0x2A), vtable 0x3E2FC0: +8 FUN_0034D660, +0x10 FUN_00351B80, +0x14 FUN_0020C030,
  +0x18 FUN_00351B40, +0x1C update FUN_003523A0, +0x20 FUN_00351AA0, +0x24 FUN_00351040, +0x2C FUN_00350CD0, +0x30 FUN_00350940.
- The ctor treats previous screens 0x2C / 0x1F / 0x2D / 0x2E: for prev = 0x2C it calls FUN_0031CED0 (stores the "return screen" id, FUN_0031CEE0
  reads it back) and copies the current car record from sys (`sys+0x387C` index, record size 0xD8) into the screen object at `scr+0x240..0x31C`
  (reads of sys only). CANCEL in state 0 returns to `FUN_0031CEE0()` (= 0x2C), a2 = 1 (40-frame fade).
- Update FUN_003523A0 is the same pattern as 0x2C: OK = FUN_00351C30, CANCEL pops state stack.
- OK FUN_00351C30 state machine (FACT): state 0 branches on `scr+0xC1` (0..3, the entry mode): mode 0 -> state 1, mode 1 -> state 2 (`scr+0x1FC...`
  cleared first), mode 2 -> state 3, mode 3 -> state 6. State 1 (and 4, 5, 6) copies `sys+0x21D40 == 1` to `scr+0x23C` and calls FUN_0031CCD0
  (car field `scr+0x248`), then goes to state 7 (from 1), 8 (from 4 / 5), 9 (from 6). State 2 sets `scr+0x208 = 0xF` -> state 4; state 3 sets
  `scr+0x208 = 1` -> state 5. States 7 / 8 / 9: `scr+0x1F8 = 0x13` (state 7; 0x14 in state 9: FACT line `0x1F8 = 0x14` in the third block),
  copy the car record into `scr+0x240`, call **FUN_0034D250(scr)** and `FUN_0020B7D0(menu, 0x34, 1)` (call sites 0x351ED8 / 0x3520DC / 0x3522D0).
  `scr+0x1F8` is the course-kind code passed through FUN_0022A0C0 to the race descriptor (`race+4`), `scr+0x1FB` = selected course index
  (from FUN_0022A?? via `scr+0x1FB`, GUESS test course number), `scr+0x1F9` / `scr+0x1FA` = flags (`0x1FA` forced to 1 when `0x1F8 == 0x14`).
- GUESS: state 0 -> (1|2|3|6) is the TEST COURSE choice and 7/8/9 the final confirm; the number of OK presses between 0x2C row 4 and the move to
  0x34 is two or three depending on `scr+0xC1` (mode 0: OK in state 0 -> state 1 (course list) -> OK -> state 7 -> 0x34 immediately, i.e. exactly
  two confirms after the list). Whether any state shows a YES / NO popup and its default was not decoded.

## 6. Race entry (FACT: build; GUESS: load)
- FACT: FUN_0034D250 builds the race request: resets the four 0xFB0-byte race slots (FUN_001B09C0), sets `DAT_003B1E94 = 1`, fills a local struct
  from the screen's car record and `scr+0x1F8..0x1FB` (course code FUN_0022A0C0(scr+0x1F8), difficulty / flags, car count 1 + opponent slots via
  FUN_00327360 / FUN_00327370 for mode `scr+0x304` of 2 or 3), stores `{course, flags, scr+0x1FB, scr+0x1F9, ...}` into `race+4..0x10`, appends the car
  to `race+0x20 + n * 0x6B0` (FUN_002531D0, only if the car list size FUN_00253400 < 0x108), and finishes with FUN_001B0620 / FUN_001B0870
  (`DAT_003B1E80 = 1` = race requested, GUESS).
- GUESS: the actual course load is done by the race module read through `DAT_003B1E94` (about 25 readers: FUN_001DB910, FUN_001D7C60, FUN_00139CC0,
  FUN_001D7DD0, FUN_0032DEE0, FUN_001FFFB0, FUN_001ECDD0, FUN_001D8080, FUN_001DE430, FUN_001B2C00 ...) after the 0x34 screen (ctor FUN_002CDD70 reached
  from 0x2A OK) or the 0x1E screen takes over. Screen 0x34 has its own OK handler FUN_002C5C40 which re-enters 0x34 (`FUN_0020B7D0(menu, 0x34, 1)` at
  0x2C625C) and sub-states 4/5/6 (pad 0x1000 / 0x2000 option cycle); a second OK there may be the "second confirm". Its content was not decoded.
- Course id / car / mode read by the entry (FACT from FUN_0034D250): course = FUN_0022A0C0(`scr+0x1F8`), index `scr+0x1FB` (via FUN_0034ED00 when
  `scr+0x1F8` is 0x13 or 0x14), flags `scr+0x1F9/0x1FA`, car = `scr+0x240..0x31C` (the car record copied from the save), mode `scr+0x304`.

## 7. Open questions
1. Row labels (message ids 0x1E5..0x1E9, 0x216, 0x217) were not decoded; the identification of TEST RUN with row 4 / screen 0x2A is a GUESS. If
   the real TEST RUN is under row 2 (state 1 -> screen 0x17) or row 3 (0x15), the safety verdict above still holds for rows 0..4 as far as the
   direct-call check goes for 0x2C itself, but 0x17, 0x15, 0x25 and 0x26 (parts / tune shops) were NOT checked and clearly are save-changing screens
   (purchases): do not enter them by accident (rows 0, 1, 2, 3).
2. YES / NO popups on the two confirms and their default option (0x2A states 1..9 and 0x34 states): not read.
3. Exact frames before input is accepted on 0x2C / 0x2A / 0x34 (poll motion sequence lengths).
4. What queues the actual course load after 0x34, and what the end of the test run writes (section 1.3).
5. Request-flag based saves (like `FUN_0031CE40(1)`) were not enumerated.
6. Pad masks 0x1000 / 0x2000 (and 0x400, 0x4, 0x8) used on 0x34 / 0x17: physical buttons not mapped.


## 8. Screen 0x2C TUNE UP: 2D render recipe (static, 2026-12-12; packages dumped with native/tools/kaido_ui.py, scratch scripts in build/native_ref/re/tuneup/)
Notation: instance -> TOC from the list tables (FACT, ELF data 0x3C5D70 + instance table 0x3C3BE0). "obj n" in a motion sequence = part index n of the package.
Message ids: id < 709 -> TOC 19074[id], else TOC 19075[id - 709] (home.md). Latin text decodes with codes 37.. = A-Z, 63.. = a-z, 1..10 = digits (+1).

### 8.1 Resources and what is NOT new (FACT)
- The list 0x3C5D70 is the GARAGE list (garage.md 2); TUNE UP draws only these of it: 0x123 = **19500** (GARAGE backdrop, two 320x224 halves + 0.3 picture + gradient; the same walk as `GarageArt::backdrop`), 0x151 = **19556** (the TUNE UP icon row, section 8.2), 0x15F = **19568** (PARTS LIBRARY sub list, 8.3), 0x6 = **19306** (dialog popup, 8.4). Instance 0x124 (19501, the GARAGE item row / GARAGE word) is not referenced by any 0x2C function (FUN_002F7820 / 73F0 / 7F90 / 7C40 / 7E30 look up only 6, 0x123, 0x151, 0x15F) -> not drawn. So **no new package**: 19556 and 19568 are already loaded by GARAGE's list (garage.md 3) but not drawn there.
- Shared kit (as GARAGE): top info panel 19301 (+ money), help bar 19241 + help text through `FUN_00227760(msg)` / `FUN_00227c50()` (the same pair GARAGE uses), font atlas 19072 for Latin labels, kanji font 19068 for the help line, motion bank 19297. The 3D car/room is the GARAGE layer (8.6).
- Stats block 19305 and the item-name bar of 19501 are NOT drawn (no FUN_00222AF0 call; GUESS from absence in the five 0x2C draw functions).

### 8.2 Package 19556 (instance 0x151), the 5-icon row (FACT, positions authored in the package)
Root (group -1, parts 17..22): p17 text box (kind 0x11 = left, box x 32, y 249, 192 x 16); p18 sprite (24,200) 192x32 alpha 0.8 = the screen's title word (picture 0); p19 group 0 at (0,240) = title bar (two sprites: pic 9 at x 240 and a 32x32 pic 8 stretched 7.5x, alpha 0.8; same trick as the GARAGE bar); p20 group 1 at (32,280) = **5 icons** 64x64 (pics 1..5) at x = 0, 72, 144, 216, 288 (authored pitch 72, anchor = centre per ui_engine.md); p21 group 2 at (32,280) = **highlight frames** 5 x 80x80 (pic 6, same x pitch); p22 group 3 at (32,280) = 5 x 80x80 (pic 7) offset (+32,+32) (second frame, drawn behind/over per walk order; revealed by the entry sequence).
- The row is **horizontal**: RIGHT/LEFT only on the cursor widget created in the ctor (FUN_0023D830 item 0x14 with mask `scr+0xC1`-style config; exact direction table not read, but the geometry is a row, and the oracle frames agree).
- Text: **header label** = `FUN_002221F0(inst151, box 0x11, msg 0xB14 + row)` (box = p17, Latin atlas, as the GARAGE item label): 0xB14 SETTING, 0xB15 ROM SETTING, 0xB16 PARTS LIBRARY, 0xB17 NUMBER PLATE, 0xB18 TEST RUN (FACT, decoded). **Help bar** = `FUN_00227760(0xB19 + row)`: Japanese text (kanji font, same 22 px cells, pen as GARAGE help (24,394)), codes 0xB19..0xB1D decoded only as raw codes (need the kanji atlas to read; not needed for the port: the oracle bytes pick them).
- Highlight: `FUN_00221590(inst+0x4C, obj 0x15 (= p21 = highlight group), start row = scr+0xCD, 0, 1, -1, -1, 0)` builds the cursor widget on group 2 (children = p7..p11 in the package group numbering of ui_engine.md, i.e. blink alpha of the selected child only, as GARAGE's group 2 of 19501, `kHlPart0`); `FUN_00220E50(cursor, row, 4)` is called in every state-0 redraw (FUN_002F7820) when the in/out gates are idle = the move command (arg 4 = "no wrap flag"; wrap 4 -> 0 observed in the oracle). The blink sequence is the generic highlight blink of the GARAGE/HOME kit (seq 0, period 31, garage_art.cpp `kSeqBlink`) - GUESS, not read here.
- Draw order per redraw (FUN_002F7820, state 0 / 2 / 4): `FUN_002224D0(inst 0x123, -1, 0)` (backdrop 19500) then `FUN_002224D0(inst 0x151, -1, 0)` (19556) then `FUN_0020F0E0` (3D draw hook) then help pair FUN_00227760 / 00227C50; the popup (instance 6) is drawn by its own call in states 2 / 4 (8.4). 3D is drawn by the layer hook after the 2D backdrop call (as GARAGE: backdrop below the 3D target).

### 8.3 Package 19568 (instance 0x15F): the PARTS LIBRARY sub list (state 1) (FACT)
Root p27 group 0 (32,253) = 3 text boxes (kind 0x12 centred, 240 x 16, y 0 / 32 / 64); p28 group 4 at (24,248) = three 248x24 plates (group 1..3; per plate: left cap pic 4 mirrored, right cap, 5.5x stretched middle, alpha 1); p29 group 8 at (24,248) = three 256x32 bars (groups 5..7; pics 0..2, alpha 0.7) = the highlight bars. Rows: `FUN_002221F0(inst15F, box i, msg 0xDDD + i)` = EQUIPMENT, SCRAP PARTS, TAKE OFF PARTS (FACT decoded); help bar `FUN_00227760(0xDE0 + scr+0xCE)` (Japanese); highlight = `FUN_00221590(inst15F+0x4C, obj 0x1C = 28 (= p28? group 4 of plates is obj 28), scr+0xCE, ...)`.
- GUESS: vertical list of 3 rows (UP/DOWN), no wrap read. The header/row layout under the five icons: while state 1 is active, instance 0x151 rows 2 and 3 are hidden by `FUN_00222680(inst151, 3)` and `(inst151, 2)` (slots 3 and 2 of 0x151 = sequences 0x1E8 / 0x1E7).
- The error popup in state 3 uses instance 6 with the messages 0xDE3 (cursor 0), 0xB20 (1), 0xDE4 (2) (Japanese; first line of 0xDE3 decodes to 4 kana codes).

### 8.4 Popup instance 6 = TOC 19306 (states 2, 3, 4) (FACT)
`FUN_0021D2C0(popup, -1, -1, 0)` in the state enter (FUN_002F7F90, states 2/3/4) creates the YES/NO-less dialog: for instance 6 it sets option message ids 8 / 9 (not 0x2C7/0x2C8) and no cursor; `FUN_0021CDA0(popup, -1, msg)` shows message `msg` (state 4: 0xB1F "RIVAL CAR / ..." Japanese; state 2: 0xB1E; state 3: 0xDE3 / 0xB20 / 0xDE4 by `scr+0xCE`); polled by `FUN_0021C220` (returns "closed"). Layout of 19306: group 0 (8 parts) and group 1 (7 parts) frames 560x208 + message text box p17 (56,144) 528x160 (kind 0x22 = multi line). The popup instance 7 (19307, used by 0x2A) has two option boxes (kind 0x12, 128 x 16 at y 0 / 32), same message box at 528 x 96 and the cursor frame groups (group 7..9, 560x208).

### 8.5 Animations (motion bank 19297, lengths read from the bank; FACT)
Slot -> sequence set by `FUN_00222850(inst, slot, seq, flag)` in FUN_002F7F90 (state 0, also the state-1 re-entry):
| slot (inst 0x151) | seq | length | objects / props |
|---|---|---|---|
| 0 | 0x1E5 (485) | 33 | objs 12..16 (group 3 sprites) + 20 (icon group): scale 12/13, alpha 15, bank 23 = **entry** of icons and highlight |
| 1 | 0x1E6 (486) | 29 | objs 18, 19 alpha = title word and bar fade-in |
| 2 | 0x1E7 (487) | 17 | same objects as slot 0 = **icon exit / hide** |
| 3 | 0x1E8 (488) | 10 | objs 17, 18, 19 prop 3 (y) = title + label slide (leaving state 0 for the sub menu) |
| 4 | 0x1E9 (489) | 10 | same, the reverse (returning to state 0) |
Instance 0x15F (sub list): slot 0 = 0x216 (534), slot 1 = 0x217 (535), 18 frames each, objs 24..26 + 29, scale 12 / alpha 15 (entry / exit of the three plates).
- Gates (FACT code, the numbers follow): `FUN_002F7E30` (vtable +0x2C, the "in" poll that FUN_0020B820 reads): state 0 busy = slot 0 of 0x151 (33 frames) except in sub state 2 / 4 (popups); state 1 busy = slot 0 of 0x15F (18) | slot 3 of 0x151 (10); `FUN_002F7C40` (+0x30, the "out" poll): state 0 busy = slot 2 (17) when the previous state was 1 or the previous screen was 10 (GARAGE) ; state 1 (sub state 0) busy = slot 1 of 0x15F (18) | slot 4 of 0x151 (10); states 2/3/4 the popup closing (FUN_0021C220). So **input is accepted ~33 vsync after the screen is built** (plus the 3D wait of 8.6); GARAGE used 35 (seq 386).
- **No fade on entry from GARAGE / exit to GARAGE**: CANCEL calls `FUN_0020B7D0(menu, 0x0A, 0)`; the 2D exit sequence slot 2 (17) is the visible exit (GUESS: the walk runs 0x1E7). Cursor-move animation: not a separate sequence; the highlight is the widget FUN_00220E50 (blink alpha, phase reset at each move as in GARAGE; its internal step length was not read) - OPEN.
- No `mgr+0x4C` fade is requested by any 0x2C path except the 0x2A / 0x15 / 0x17 / 0x25 / 0x26 targets (FUN_0020B7D0 a2 of those calls was not printed in this pass for 0x2A: OPEN).

### 8.6 3D layer (FACT)
- `FUN_0020F690` (the per-screen kind picker, mgr+0x1C = current screen) sets for **0x2C**: BGM request mgr+0xAC = 0x19 (same as GARAGE), kind `mgr+0x8D = 2` = the GARAGE car/room layer (object vtable 0x3E31B0, 0xA40 bytes; case `iVar3 == 0x2c`, the same branch as 0x0A, 0x10, 0x19). Kind unchanged from GARAGE => the layer is **not rebuilt** on GARAGE -> 0x2C -> GARAGE (garage.md 11.9 rule).
- Per redraw (FUN_002F7820 state 0/2/4; FUN_002F73F0 sub state 1/3): `FUN_0020F230(2, sys[0xD14] != 0)` (day/night env as GARAGE), `(3, 0)` (camera preset A), `(1, car record)` (update the car from the save record, same record chain as GARAGE), `(4,0)` and `(9,0)` in the sub-menu draw, then `FUN_0020F0E0()`. `FUN_0020F230(5, 1)` (re-apply camera, zeroes the turntable) only when the previous screen is not 0x0A / 0x31 and the layer is ready; `FUN_0020F230(0, car)` (full car load) only when the previous screen was 0x17. Consequence: from GARAGE the car keeps turning (turntable not reset) and the room/backdrop stay as in GARAGE; the car record is that of the current garage car.
- Native: reuse the GARAGE 3D layer unchanged; only the 2D overlay differs.

### 8.7 Native recipe for 0x2C (mapped onto the HOME / GARAGE kit)
1. backdrop: `kit_.walk(cx, 19500, ...)` as `GarageArt::backdrop` (below the 3D target); 3D = GARAGE car layer.
2. UI: `play_seq(19556, 0x1E5/0x1E6, k)` for the entry (33 / 29 frames), `walk(19556)`, highlight blink on child `row` of group 2 (parts 7..11) via seq 0 value on prop 15 (garage `kHlPart0` pattern, 5 children), header label `msg(0xB14 + row)` into box part 17 (32,249) with the Latin font 2, help text `msg(0xB19 + row)` at pen (24,394) with the kanji font 1, top info panel 19301 + help bar 19241 (as GARAGE; part 0 CLUT bank 2 trick).
3. Sub list (state 1): walk 19568 with `play_seq(0x216 / 0x217)`; rows `msg(0xDDD + i)` in the three 240x16 centred boxes; help `msg(0xDE0 + row)`.
4. Popups: 19306 generic dialog (OK-only); text from the listed message ids.
5. Input: LEFT/RIGHT move the row with wrap (oracle), OK = `cross`, CANCEL = `triangle` -> GARAGE (no fade).

## 9. Screen 0x2A TEST RUN (ctor FUN_0034D6E0, vtable 0x3E2FC0) (FACT where marked)
### 9.1 Resources (FACT, list at 0x3C5CE0; instance -> TOC)
Common set (0x0..0x9, 0x25..0x27, 0xF7, 0xF1..0xF6, 0x143, 0x4F) + **0xA8 = 19386, 0xAA = 19388** (both are GO PASS packages, home.md 4) + **0x17A = 19601, 0x17B = 19602, 0x17C = 19603, 0x17D = 19604, 0x17E = 19605, 0x17F = 19606** (new). Popup = instance **0x7 = 19307** (0x2C uses 0x6 = 19306). 0x2A does NOT load the GARAGE backdrop 19500 / 0x151 / 0x15F: it has its own backdrop pieces (19601 / 19603 groups 0..2).
Roles by the state-enter code (FUN_00351040, FACT) and the package dumps:
| inst | TOC | role | content (dump) |
|---|---|---|---|
| 0x17A | 19601 | backdrop of state 0 + background of the other states | group 0 (4 sprites 48x48), group 1 (two 0.5-alpha halves 320x128 / 320x256), root: group 0 at (0,272) alpha 0.2, sprite 464x160 alpha 0.6, group 1 at (0,192), a 640x160 strip (UV 0..40 tiled) alpha 0.8, one shape |
| 0x17B | 19602 | **state 0: the 4 course tiles** | root: title word 208x32 (24,120) alpha 0.5, group 0 bar at (0,160), group 1 = **4 icons 64x64** at (32 + 72 i, 200), group 2/3 = 4 highlight frames 80x80 (blink + second frame), text box p14 (32,169) 192x16 kind 0x11 = tile caption |
| 0x17C | 19603 | state 2 / 3 (course list backdrop: big picture 240x304 at (288,128), panels) | group 1 464x160 plate, group 2 two 0.5 halves, text boxes via groups 0..2 |
| 0x17D | 19604 | **states 4 / 5 (LONG / SHORT COURSE option page)**: 3 big option rows (344 wide, kind-3 text boxes, 96 px pitch), 4 variants of icon+panel groups (groups 4..19), two 640x390 groups of shapes (20..27: 3 rows each at (48, 88 / 184 / 280)) | cursor widget 3 items (0x1C / 0x1D / 0x1E) |
| 0x17E | 19605 | **state 1 / 7 (TEST COURSE: START POSITION + WEATHER)** | text boxes 0..3 (344x16), two rows at y 0 / 96 ... |
| 0x17F | 19606 | state 6 / 9 (GYMKHANA options) | same style as 19605 (34..41 / 54..58 objects) |
| 0xA8 / 0xAA | 19386 / 19388 | state 2 / 3 course-list pieces (GO PASS kit: list frame / header) | seqs 0x90 / 0x91 (70 / 20 frames), 0x92 / 0x93 (11), 0x96 / 0x97 / 0x98 (50 / 20 / 60) |
| 0x7 | 19307 | YES / NO popup | 2 option text boxes (kind 0x12, 128x16), message box 528x96, frame groups 560x208 |
(19604 / 19605 / 19606 detail beyond the group structure was not decoded; the text boxes are filled by FUN_002221F0 / FUN_00222150 calls listed below, so a native port should drive the packages by the same box indices.)

### 9.2 State machine (FACT: FUN_00351C30 = OK, FUN_003523A0 = update, CANCEL pops the `scr+0xBC` stack; entry state set by ctor from prev screen)
| state | meaning | draw function (jump table 0x3DE800) | enter motions (slot, seq, frames) |
|---|---|---|---|
| 0 | **4 course tiles** (`scr+0xC1` = tile 0..3, enable mask `scr+0x1EC = 0xF`, bit 2 cleared when no course bit is available in `sys+0x49C4` / `sys+0xD4E8` & mask) | FUN_00350720 | 19601 slots 0, 1 = 0x26A (40f), 0x26B (140f loop?); 19602 slots 0, 1 = 0x26C (29f), 0x26D (17f) |
| 1 | TEST COURSE (tile 0): START POSITION | FUN_0034F380 | 19605 slots 0, 1 = 0x272 (35), 0x273 (20); cursor 0x18 / 0x19 |
| 2, 3 | LONG / SHORT COURSE list (tile 1 / 2; 19 courses, cursor widget `scr+0x1F8` count 0x13) | FUN_00350220 | 19388 slots 0..2 = 0x96 (50), 0x97 (20), 0x98 (60); 19603 slots 0, 2 = 0x26E (60), 0x26F (140); 19386 slots 0, 1 = 0x90 (70), 0x91 (20); cursor seq 0x92 / 0x93 (11) |
| 4, 5 | LONG / SHORT option page (3 options `scr+0x1FD`) | FUN_0034F960 | 19604 slots 0, 1 = 0x270 (46), 0x271 (20) |
| 6 | GYMKHANA options (2 options `scr+0x22C`) | FUN_0034ED70 | 19606 slots 0, 1 = 0x274 (46), 0x275 (20) |
| 7, 8, 9 | popup "shift assist" over state 1 / 4-5 / 6 | draws of 1 / 4 / 6 + popup | FUN_0021D2C0(popup 0x7) |
Transitions on OK (FACT):
- state 0, tile `scr+0xC1`: 0 -> state 1; 1 -> state 2 (sub 1); 2 -> state 3 (sub 1); 3 -> state 6. Before: `scr+0x1F9..0x1FC = 0`.
- state 1 / 4 / 5 / 6 OK: `scr+0x23C = (sys+0x21D40 == 1)` (current shift assist), `scr+0x32C = FUN_0031CCD0(car field)`, -> state 7 / 8 / 9 (popup).
- state 2 OK -> state 4 with `scr+0x208 = 0xF`; state 3 OK -> state 5 with `scr+0x208 = 1` (course set flag for the descriptor).
- states 7 / 8 / 9 OK: course kind `scr+0x1F8` = 0x13 (state 7), by `FUN_0022A0C0` (8), 0x14 (state 9); `FUN_0034D250(scr)` then `FUN_0020B7D0(menu, 0x34, 1)` (40-frame fade to black then screen 0x34 -> race). **The handler does not read the popup option**: the YES/NO answer is not applied here (OPEN: where `sys+0x21D40` / the shift flag of the descriptor is set from the popup result; the cursor result words `scr+0xC4 / 0xC8 / 0xCC` come from FUN_0023CC30, so the answer is probably read by FUN_0034D250 or screen 0x34).
CANCEL (FUN_003523A0, pad 0x20): pops the stack: in state 0 -> `FUN_0020B7D0(menu, FUN_0031CEE0() = 0x2C, 1)` (40-frame fade) i.e. back to TUNE UP; otherwise the previous state (cursor widget FUN_0023D070 re-selected). LEFT/RIGHT/UP/DOWN dispatch is by the cursor widget per state (FUN_0023D830 items, `scr+0x1FD`, `+0x218`, `+0x22C` are the per-state option indices); the geometry says: state 0 horizontal (4 tiles in a row), states 4/5 vertical (3 rows 96 px apart), state 1 and 6 two vertical options (0x18 / 0x19 objects), state 2/3 vertical list of 19. Exact masks not read.

### 9.3 Texts (FACT decoded)
- State 0: box 0xE of 19602 = `msg(0xBBB + tile)`: 0 TEST COURSE, 1 LONG COURSE, 2 SHORT COURSE, 3 GYMKHANA; help `FUN_00227760(0xBBF + tile)` (Japanese); counter `FUN_002217C0(inst, 0x11, scr+0x1EC)` (= the mask word shown as number? GUESS: icon enable bits).
- State 1 / 7 (19605): label boxes `FUN_00222150(inst, 0, 4, 1000)` = **START POSITION** and `(inst, 2, 4, 999)` = **WEATHER**; values: box 1 = `msg(0xBC3 + scr+0x1FA)` = CLOCK WISE / ANTI CLOCK WISE; box 3 = weather word from the weather table (FINE 0x339, RAIN 0x33A, CLOUDY 0x33B, STORM 0x33C, SNOW 0x33D, SNOWSTORM 0x33E; chosen by course data `FUN_0022A200(course, 2 / 3)`); help `FUN_00227760(0xBC5 + sel)` (0xBC5..0xBC7 Japanese). In state 4 / 5 (19604) boxes 0, 2, 4 = 1000 START POSITION, 999 WEATHER, 0x3A5 TIME; values `msg(0x333 + scr+0x1FA)` (0x333 DOWNHILL / 0x334 HILLCLIMB: course direction), weather as above, `msg(0x33F + scr+0x1F9)` = DAYTIME / NIGHTTIME; help `0x3DE6F8[scr+0x1FD]` = 0x3C1 / 0x3C3 / 0x3C4. State 6 (19606): box 1 value, box 3 = `msg(0x33F + scr+0x1F9)`, help `0x3DE708[scr+0x22C]` = 0x3C3 / 0x3C4. State 2 / 3 help `FUN_00227760(0xE7E)`.
- Icon rows of 19605 / 19604 / 19606: `FUN_00222260 / 002222B0 / 002227C0` toggle the objects 0x1A.. / 0x32, 0x33 (state 1), 0x3B..0x3D (4/5), 0x30, 0x31 (6) = the selected option's icon / frame (objects are part indices of those packages).
- **Popup** (states 7 / 8 / 9): `FUN_0021CDA0(inst 7, default = 1 - scr+0x23C, msg 0x343)`. Options `0x2C7 = YES`, `0x2C8 = NO` (FUN_0021D2C0 defaults); the cursor starts on option index `default`: with shift assist currently OFF (`sys+0x21D40 != 1`) the default is index 1 = **NO** (matches the oracle), with it ON the default is YES. Message 0x343 is the Japanese "shift assist" question (codes 235 263 250 214 ... not decoded here). Draw: state 7 -> draw of state 1 + popup; 8 -> draw of 4 / 5; 9 -> draw of 6; FUN_00350940 polls the popup (FUN_0021C220) and `FUN_002216B0(popup, 0x24)`.

### 9.4 3D layer (FACT code, GUESS semantics)
`FUN_0020F690` for target 0x2A: `mgr+0x8D = 1` when the screen state (param_2) is 2, 3, 4, 5 or 8, else **2**. So states 0, 1, 6, 7, 9 keep the GARAGE car/room layer (kind 2, not rebuilt); states 2..5, 8 (LONG / SHORT course list, option page, and the shift-assist popup over them) switch to **kind 1** (object vtable 0x3E31E0, 0x80 bytes, built after `FUN_001D75D0()` says the resource load is idle; the kind-2 layer is torn down first: state 2 -> 3 -> 4 machine of FUN_0020F280). Those states also send `FUN_0020F230(2, 1)` to the layer. Kind 1 is the **preview film** of the chosen course (FUN_003142D0 / 00314740 / 00367250): `MOV\MV2\<course>_D.PSS` by day, `_N.PSS` by night (only the LONG courses have one), MPEG-2 288 x 400, 30 pictures per second, 840 pictures, no sound, repeated without a gap. Its left edge is x 353, its top line 0. Key 1 of FUN_0020F230 is the film number (FUN_0031A9B0 of the list index), key 0 day / night. The list always shows the day film; the option page follows its TIME row. Order: base of 19603 (part 15, draw layer 15), film, plates (layer 10); part 14 is a cover that fades out over counters 40..60 of 0x26E. The film is in the full-height stage, so the field copy filters it (7/32, 1/2, 9/32). A new course shows picture 0 at once and starts to run a little later; the delay is that of the disc and varies, native uses a FIT value. Native: `scenes/course_preview.h`; a thread reads and decodes, and in live runs a late picture moves the start of the film, so a slow disc never holds a frame (fixed-step runs wait for every picture). The day films of all 19 courses were compared with PCSX2_ref on their list page; the night film only on the option page of one course. BGM of 0x2A: chosen by FUN_0020C640, not in the 0x2A branch: the same states have their own sequenced song (0x47 by day, 0x48 by night; `native/docs/sound.md`), the others keep song 1 / 2.

### 9.5 Native recipe for 0x2A (TEST COURSE / direction + weather / popup) at the level a port needs
1. Entry from 0x2C row 4 (FACT: `scr+0xC1 = 0` for prev 0x2C; tile 0 selected). Backdrop 19601 (+ keep the GARAGE car); tiles 19602 with seq 0x26C / 0x26D, 4 icons at x = 32 + 72 i, y 200 (highlight group 2, blink child = tile), caption `msg(0xBBB + tile)` in box (32,169) kind 0x11; help `msg(0xBBF + tile)`.
2. OK on tile 0 -> state 1: 19605 with seq 0x272 / 0x273; texts START POSITION (msg 1000), WEATHER (999), values CLOCK WISE (0xBC3) / FINE (0x339); LEFT/RIGHT toggles `scr+0x1FA` (0 / 1 = CLOCK WISE / ANTI CLOCK WISE; GUESS: the cursor widget of state 1 is the 2-option list 0x18 / 0x19).
3. OK -> popup state 7: 19307, message 0x343 with the 2 option boxes YES / NO, cursor default NO when shift assist is off; OK on either -> black fade 40 frames (`mgr+0x4C = 0x28`) -> screen 0x34 (race).
4. CANCEL: popup -> state 1 -> state 0 -> screen 0x2C (fade 40).
5. States 2..5 and 8 (LONG / SHORT COURSE list, option page, popup) are implemented (2026-12-23), see race_courses.md. The film behind these pages is in 9.4, the page changes in 9.7. State 6 (GYMKHANA) is not implemented by the user's wish; its tile cannot be chosen.

## 10. Open questions blocking a faithful native version
1. Cursor-move animation length and blink phase for 19556 (FUN_00220E50 internals; FUN_00221590 arg meaning) and LEFT/RIGHT masks of the 0x2C cursor widget (FUN_0023D830 config in FUN_002F84A0); wrap 4 -> 0 is oracle-observed only.
2. Whether the 0x2C row-4 request `FUN_0020B7D0(menu, 0x2A, a2)` fades (a2 not printed) and whether the `0x1E7` exit sequence (17 f) plays before it.
3. Japanese help-bar strings (0xB19..0xB1D, 0xBBF..0xBC2, 0xBC5..0xBC7, 0x343, 0x3C1..0x3C4): codes known, glyphs need the kanji atlas; the native kit already renders them from the codes (garage_art.cpp help path), so nothing to author.
4. 19604 / 19605 / 19606 object-index map (which part is the icon / frame for each option) and the highlight alpha sequences of 19602 (tile cursor seq id): not decoded; read with `FUN_00221590(inst+0x4C, obj, ...)` objs 0x12 (state 0, 19602), 0x18 / 0x19 (19605), 0x1C..0x1E (19604).
5. Where the shift-assist YES/NO answer is stored/applied (FUN_0034D250 or screen 0x34), and the `FUN_0021D2C0 / 0021CDA0` option cursor result path; save safety of that write was not checked (section 1 rule: run save_check.sh).
6. (Answered: kind 1 is the preview film, 9.4.)
7. Message-text decoding of Latin bits only: kana/kanji messages not transcribed.

### 9.6 TEST RUN popup / fade / edge-frame findings (2026-12-12, all measured against build/native_ref/frames_tuneup)
- Popup (state 7) over state 1: popup first = press + 1 (F); the state-1 cursor frame (19605 parts 16+dir / 18) is OFF under the popup (the oracle shows the bare cell; before it the blink runs, no blink restart by the popup open); gold bar of the popup (19307 groups 8 / 9): hidden until popup first + 26, then blinks with period **31** (F; resets at oracle F3797, 3828, 3859), off again once OK is pressed (fade starts); question text (kind 0x22, 96-high box 35) is vertically centred: pen y = box y + (96 - 22) / 2 + 1 (R).
- Fade after the popup OK: 40 frames, A = floor(128 k / 40) from the press label (offsets of +-1.5 frames measured worse); the answer bar turns white at the press.
- State 0 exit 0x26D starts at press + 1 (F; 45 dB over F3411..3426); state 1 markers (groups 26.. / 28 and cursor frame) switch on as a hard step at first + 36 (F; the half-bright oracle F3465 is the field mix of the step).
- 19605 part map: parts 16..23 / 26..33 option frames (cursor / selection markers), 50 / 51 0.7 plates (hidden), 56 / 57 0.4 plates (by seq 0x272), pulse seq 0x1F on the cursor-row plate.
- Acceptance run: popup real text rects (question 147,178..493,208; YES 296,250..342,270; NO 296,282..342,302): F3108..4200 min 35.4 dB.

### 9.7 Page changes, row pulse and icon frames (2026-12-23, seen in PCSX2_ref)
- OK on a course list opens the option page at once; the exit sequences of the list (0x91 / 0x97) are not played.
- CANCEL plays the exit sequence of the page that closes: popup 0xB (24), option page 0x271 (20), state 1 0x273 (20). Texts, cursor, markers and the row pulse are off from the press. The next page begins after that sequence. Back on the course list only the map enters again (0x96); the names stand there at once.
- CANCEL on the list: arrows and place mark are off as soon as the fade begins.
- Row pulse (seq 0x1F): starts again when the cursor changes rows, stands still while the popup is up and goes on from there when it has closed. LEFT / RIGHT does not touch it.
- The CLUT bank of a sprite (property 23) is the interpolated value **truncated**, not rounded; the icon frames of the exit sequences show it.
- State 1: the labels START POSITION / WEATHER are navy, the values black.
