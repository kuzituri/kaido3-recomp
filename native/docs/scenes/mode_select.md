# Game-mode select screen (screen id 15) and Start on the title / opening

Status: DYNAMICALLY TRACED on the recompiled oracle (2026-12-04). FACT = measured in a trace log or read from the
named function; GUESS = inferred. All logs are in `build/native_ref/re/` (r1..r13, b_*, t_* `.err`; `py/` has the
parsers, `ms/` the Ghidra decompilations). Trace hooks used: see "Trace code" at the end.

## 0. Clocks and conventions (FACT)

* `V` = game vsync counter (`[FRAMEVSYNC] vsync=`). `P` = the vsync at which the game reads the scripted press
  (`[PADSCRIPT]`/`[PADREAD]`, with `PS2X_INPUT_SCRIPT_VSYNC=1` this is `seconds*60`; 132 s -> P = 7920). `C` = the vsync of
  the select-screen constructor FUN_0023EE80 (call logged at V = 8011 in the title run).
* GS trace labels (`GSTRACE vsync=`) are `V+1` (the draw issued in game vsync V is labelled V+1).
* Ref dump frame `F` (build/native_ref/frames_modesel) vs `V`: in the window P..C+100 `F = V - 9`
  (fade-out k=0 draw at V = 7920 shows up at F = 7911; select fade-in t=1 at V = 8011+1 shows up at F = 8002), +-1 frame
  presentation jitter. The "frame = vsync - 16" seen later in that run is a lag that appeared after the load, not a
  property of the game logic. Everything below is given in game vsync relative to P or C; add `F = V - 9`.
* Nominal press frame in the ref run 7904 (script time) corresponds to P = 7920, but the first fade draw appears at
  F = 7911 = nominal press + 7 for the reason above (all other numbers in this document are consistent with F = V - 9).
* Frame-rate: the oracle logic is 60 Hz; the motion player advances one step per vsync.

## 1. Timeline from the press to the static select screen (FACT unless marked)

Title run (`r1`, `r2`, `r4`, `r5`: Start at P = 7920) and opening run (`r12`: Start during 00_OP at P = 1200).
Both runs use the same scene object (see section 2), the times are P-relative vsync.

| Title run V | Opening run V | Rel. | ref frame F (title) | Event |
|---|---|---|---|---|
| 7920 | 1200 | P | 7911 | pad read; FUN_00328720 sets skip flag, scene state 1 -> 2, fade counter 0 (section 2); first black quad A=0 |
| 7921..7949 | 1201..1229 | P+1..P+29 | 7912..7940 | fade-out, alpha A(k) table in section 2 |
| 7950 | 1230 | P+30 | 7941 | A = 128, screen black; state 2 -> 3, "done" flag set |
| 7951..7963 | 1231..1261 | | | movie teardown: FUN_001A4730 (stop) sequence, takes 14 (title) / 32 (opening) vsync until the movie state reaches 0 |
| 7964 | 1262 | P+44 / P+62 | | FUN_00328720 calls FUN_0019FF80(1) ("next phase scene id 1", from 0x328AE8) |
| 7965..7986 | | | | phase manager FUN_0019FFD0 (byte 0x3B1B60 state 1->2->3->4) unloads the movie scene and starts phase scene 1; many one-shot calls (reads: TOC 3101-3139 at 7983-7985, message tables 19072-19075 at 7987, 19067-19069/19073 at 7994-7996) |
| 7987 | 1285 | C-24 | | FUN_0020A720 (screen manager init) -> FUN_00210BB0 returns the first screen id 0xF; manager +0x1C (requested) = 0xF |
| 7988 | 1286 | | | manager +0x18 (current) = 0xF, +0x34 state 4 -> 3 (loading) |
| 7994..8010 | | | | build.dat reads: TOC 19067-19069 (7994), 19297 motion bank (8003, 298 sectors), 19301-19739 small ones (8003-8010), 19298 (8008, 556 sectors), 19299/19300 (8010) |
| 8011 | 1309 | C = P+91 (title) / P+109 (opening) | 8002 (t=1) | FUN_0023EE80 constructs screen 15; manager state 3 -> 0 -> 1; sequences 1,2,3,4,7,12 started; input unlocked at C+62 |
| 8011..8030 | | C..C+19 | 8001..8021 | black fade-in overlay, A(t) = int(128*(1-t/20)) (table below); A = 0 from t = 19 |
| 8011..8071 | | C..C+60 | | seq 1 (60 frames) + seq 4 (37 frames) + seq 12 (37 frames): backdrop slides, icons pop in, labels fade in |
| 8072 | 1370 | C+61 | | seq 0 (blink) started on the cursor highlight; input unlocked at C+62 (V 8073) |

Reads after the press: chunk reads of the 1.1 GB TOC-3027 stream (LBN 1236761 ...) are unrelated to the screen (section 9).
`P -> C` is 91 vsync for the title and 109 for the opening, because the movie teardown (7951..7963 / 1231..1261) lasts
14 vs 32 vsync; `19FF80 -> C` is 47 in both runs (7964 -> 8011, 1262 -> 1309). Whether the teardown length is
deterministic (it depends on the movie stream state) was not tested; the ref frames agree (opening: select first
frame 1300 = 1309 - 9).

## 2. Start handler FUN_00328720 (movie scene update; FACT: decompiled + traced)

* Called every vsync from the main loop at 0x143238 (a0 = 0x7E9C30, scene object `piVar2` = *(a0+0x14) = 0x7E9C60 in these runs)
  for BOTH the opening (00_OP.PSS) and the title (01_TITLE.PSS) movie: the same code, the same object.
* Per frame: `FUN_003285C0` (movie playback state machine; returns 1 when the movie is finished/skipped), then the
  pad: `(*vtbl[0x44])(pad view)` (update, FUN_0022A680) and `uVar3 = (*vtbl[0x20])(pad view)` (FUN_0022AEF0, OR of the
  pad slots). Condition: `(uVar3 & piVar2[0x74]) != 0 && piVar2[0x1C2 byte] != 2 && piVar2[0] == 0 && state != 3`.
  The mask `piVar2[0x74]` (0x7E9E30) was 0x01000182 for 00_OP and unchanged at the title (watch, `r4`).
* Accepted buttons (FACT, `b_*.err`, opening, press at 1200; title confirmed for cross in `r13`):
  Start, Cross and Circle trigger the skip (flag 0x7E9C60 = 1, state 0x7E9C68 = 2 in the same vsync P);
  Square, Triangle, Select, R1, Up do NOT. (Triggers on the very vsync of the press: no input delay.)
  Edge vs level at the title: the skip flag `piVar2[0]` blocks re-triggering, so a held button acts once. A button held
  from before the movie starts was not tested (open).
* On trigger: if state was 1 (playing): counter `piVar2[0x29]` = 0; if state was 0 (still in the initial fade-in): counter = 30 - counter (continues from the
  current alpha); if `piVar2[0x2B] == piVar2[0x73]` also the sound cue FUN_001D7510(id, 0x60, 0x3C) is played (not traced). state = 2.
* State 2 each vsync: `FUN_00328220(counter/30.0)`; counter++ ; when counter > 30: counter = 0, state = 3, done flag `piVar2[1]` = 1.
  State 3: `FUN_00328220(1.0)` every frame (black stays). State 0 (start of the movie): `FUN_00328220(1 - counter/30)`.
* FUN_00328220(x) (FACT, GS trace `r9`): ONE full-screen black alpha quad (2 triangles, prim 4, tme=0, abe=1, ALPHA=0x44
  = Cd' = Cd*(1 - A/128)), vertices rgbaq (0,0,0,A), screen (-0.5,-0.25)-(639.5,239.75) in the 640x224 field buffer. `f12` values logged
  per vsync (`r11`): 0, 1/30, 2/30, ... 1.0 at P+30, then 1.0 forever. A is the GS vertex alpha after the float -> int
  conversion; measured table (GS vsync label V+1; k = V - P):

  | k | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | A | 0 | 4 | 9 | 13 | 17 | 21 | 26 | 30 | 34 | 38 | 43 | 47 | 51 | 55 | 60 | 64 |

  | k | 16 | 17 | 18 | 19 | 20 | 21 | 22 | 23 | 24 | 25 | 26 | 27 | 28 | 29 | 30 |
  |---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
  | A | 68 | 73 | 77 | 81 | 85 | 90 | 94 | 98 | 102 | 107 | 111 | 115 | 119 | 124 | 128 |

  = round(128*k/30). The curve is LINEAR (not smoothstep). Check against the ref frames (max pixel value 254 at F = 7911, 248
  at 7912, 238, 230, 222, 214, 204 ... 9 at 7940, 1 at 7941): matches 254*(1 - A/128) to within 2 levels.
* Black frames: ref F = 7941 .. 8001 are black (movie overlay A = 128 until the constructor, then the select overlay A = 128 at c = 0 = F 8001).
* After `lVar5 != 0` (movie finished): if `piVar2[0x71] == 0 || *piVar2 != 0` the handler calls `FUN_0019FF80((char)piVar2[0x70])`
  = "request phase scene id" (1 here) else it starts the next movie of the playlist. 0x4FEBD0.. holds the playlist
  descriptors. (FACT: code; the playlist content for 00_OP/01_TITLE: see opening_movie.md / title.md.)

## 3. Phase request and first screen id (FACT)

* FUN_0019FF80(id): `prev = cur; request flag = 1; cur = id` (globals 0x3F8758 / 0x3F8780 / 0x3F8740). The phase manager
  FUN_0019FFD0 (called through 0x1A008C each frame) runs the state byte 0x3B1B60: 0 = init (FUN_001A0410), 1 = run the
  scene's update list (FUN_001431F0), flag set -> 2, 2 = wait for the callback at 0x3F8788, 3 = FUN_001A0290 (finish),
  4 = done.
* FUN_0020A720 (screen-manager start, from the main loop via 0x143238 at V = 7987 / 1285): calls
  FUN_00210BB0 (initial screen chooser) and stores its return value both in the phase object and in the manager
  `*(*0x4FEB98 + 0x1C)` (requested screen) after resetting +0x18/+0x1C/+0x20 to -1 and +0x34 to 4.
  Observed writes (`WATCH`, `r1`, `r12`): manager 0xD6CA50: `+0x1C: -1 -> 0xF` at V = 7987 (title run) and V = 1285 (opening run); `+0x18` becomes 0xF the next vsync.
* FUN_00210BB0 returns a screen id from the flow byte `DAT_003B1E94`: 0 -> 0xF (game-mode select), 2 -> 0x1E (GUESS: HOME / continue case), 1 -> 0x35 (title movie screen, boot flow, also written at V = 179/180) or the result of
  FUN_00327FB0, 3 -> other (not traced). After the movie scene the byte is 0, so the target is 0xF in all traced runs
  (fresh memory card state of the run). Targets for the boot flow: first screen 0x35 at V = 179 (call from 0x36A5A0).
* The screen-manager request field is NOT written by the movie scene or by the pad code: Start only starts the fade,
  FUN_0019FF80 leaves the movie phase and the screen manager picks the id. (Answer to trace 1.)

## 4. Select screen (screen 15) objects and per-frame update (FACT)

* Constructor FUN_0023EE80 (called at C, from 0x20E21C), object 0xD6CBB0: instances (UI object `{id, count}` entries) 0x28, 0x29, 0x2A =
  UI packages TOC 19298, 19299, 19300 (instance memory 0x13E5AC0, 0x13E5D0C, third one similar; stride 0x24C). The
  per-frame update FUN_0023E070 -> FUN_0023EC80 (state redraw) -> FUN_0023E380 / FUN_0023E5C0, state FUN_0023E8B0 (polls
  the sequence slots with FUN_00222720 = "slot still running? then step it").
* The motion player is FUN_00201B90 (called via FUN_00222720 -> FUN_00201B90 for a polled slot): one call = one frame step. Per
  slot (stride 0x18 from instance+0xC4): +0xC4 frame counter, +0xCC loop flag, +0xD0 running, +0xD4 sequence pointer, +0xD8
  current key pointer. FUN_00202450(inst, slot, seqptr, loopflag) starts a sequence (seqptr = FUN_00205BD0(id) = motion bank
  TOC 19297 sequence `id`; the second FUN_00222850 argument is the slot, third the sequence id). FUN_001ED860(value in f12,
  inst, obj, prop) writes a property of object `obj` (cmd index of the package: sprite/group/shape, see kaido_ui.Package.part).
* NOTE: a started slot only advances if some code steps it. In the traced run only slots polled by FUN_0023E8B0 / FUN_0023E770 /
  FUN_00220E50-style callers advance: seq 7 (slot 1 of 0x29) and seq 3 (slot 0xD of 0x28) are started at C but produced no
  property writes until the cursor moves (seq 3) / never during the first 130 vsync (seq 7).

### 4.1 Sequences started at C (`r5`, `r6`, `r7`, CALLTRACE 202450 and WATCH of the slot pointers)

| V (C+t) | Call | Instance/slot | Sequence | Notes |
|---|---|---|---|---|
| 8011 (C) | FUN_00222850(0x28,0,1,0) from 0x23EB68 | 19298 slot 0 | seq 1, 60 frames, no loop | backdrop slide / fade |
| 8011 | FUN_00222850(0x28,1,2,1) from 0x23EB7C | 19298 slot 1 | seq 2, 149 frames, LOOP | shine sweep across 4 objects |
| 8011 | FUN_00220410 -> 202450(0x28,13,seq 3,0) from 0x220468 | 19298 slot 0xD | seq 3, 20 frames | art fade/slide; stepped only on a cursor move |
| 8011 | FUN_00222850(0x29,0,4,0) from 0x23EB90 | 19299 slot 0 | seq 4, 37 frames | 6 icons pop in + label fade |
| 8011 | FUN_00222850(0x29,1,7,0) from 0x23EBA4 | 19299 slot 1 | seq 7, 17 frames | pop-out (not stepped) |
| 8011 | FUN_00222850(0x29,2,0xC,0) from 0x23EBB8 | 19299 slot 2 | seq 12, 37 frames | group 21 (sub label) alpha 0 -> 1 |
| 8011 | FUN_002217C0(0x29, 0x16, 0x37) each vsync | 19299 | - | VS greyed: mask 0x37 (bit 3 clear), alpha 0.3 vs 1.0 (15-frame set) |
| 8072 (C+61) | FUN_00220E50 -> slot 15 write 0x14209D8 (seq 0) from 0x2211D0 | 19299 slot 15 | seq 0, 30 frames, LOOP | highlight blink (section 4.3) |

All sequence ids are motion bank (TOC 19297) indices. Bank layout (FUN_00205BD0): `u32 count (949); u32 offset[count+1]`; sequence `i` at
`bank + (count+1)*4 + offset[i]` = `{u32 0, u32 length_frames, u32 key_count, key[key_count]}`, key = 32 bytes
`{u32 obj, u32 prop, u32 type, u32 time, f32 value, f32 tan_in, f32 tan_out, u32 flag}`. Props seen: 2 = x, 3 = y, 7 = (y-like
offset of sprite 18), 12/13 = scale x/y, 15 = alpha, 23 = rotation (degrees-like, value 7.0 .. 0).

### 4.2 Interpolation (FACT: FUN_00201B90 + numeric fit on logged values)

* Frame counter c (0 on the start vsync, +1 per step). Keys of one `(obj, prop)` form a polyline sorted by time. A key with
  time 0 sets the value; a first key with time > 0 starts from the CURRENT property value.
* Between two keys `(t0,v0)` and `(t1,v1)` (type 1): cubic Bezier whose handles come from the key tangent words (0 for almost all keys; the exact handle formula in FUN_00201B90 also uses
  the current value and dt = (t1-t0)/300 and is not modelled) -> with zero tangents EXACTLY `v = v0 + (v1-v0)*u*u*(3-2u)`, `u = (c-t0)/(t1-t0)`
  (smoothstep). Verified on all of seq 1, 4 (scale, alpha), 7, 12, 0, 3: e.g. 28 samples of obj 9 alpha match the formula to 1e-3.
  Keys with tangent words (the rotation pop, obj 14..19 prop 23: 0 -> 7 over 7 frames, tan_out = +pi/4 / tan_in = -pi/4) deviate from smoothstep by <= 0.013 over the 0..7 range (0.2 %), so
  smoothstep is an acceptable model (measured: 0.383/1.379/2.744/4.232/5.600/6.604/7 vs smoothstep 0.388/1.388/2.755/4.245/5.612/6.612/7).
* type 0 = linear in the observed segment (obj 13 prop 23 of seq 2: 17/72 per frame exact), type 2 = hold (not seen here).
* Value at c = t1 is exactly v1; a key pair with consecutive times (80:664, 81:-24) is a one-frame jump.
* End of sequence: when c reaches the header length the slot stops (running = 0); with loop flag 1 the counter is reset to 0 on the
  vsync after the last step, so the period is `length + 1` (seq 0: 31, seq 2: 150).

### 4.3 Key data of the sequences used (obj = cmd index in the instance's package)

Per-frame values (c = 0..) are reproduced by section 4.2 from these keys (all type 1 unless noted):

```
seq 0: length 30 frames, 2 keys
  obj 0 prop 15 type 1: 0:1 30:0.3
seq 1: length 60 frames, 27 keys
  obj 9 prop 15 type 1: 0:0 30:0 60:1
  obj 10 prop 3 type 1: 0:352 30:288
  obj 10 prop 15 type 1: 0:0 30:1
  obj 11 prop 2 type 1: 0:-384 40:0
  obj 13 prop 15 type 1: 0:0 30:0 60:0.2
  obj 14 prop 3 type 1: 0:448 20:448 40:128
  obj 15 prop 13 type 1: 0:0 20:28 40:8
  obj 16 prop 15 type 1: 0:0 30:0.5
  obj 17 prop 15 type 1: 0:0 30:0 31:1
  obj 18 prop 15 type 1: 0:0 40:0 50:1
  obj 19 prop 15 type 1: 0:0
seq 2: length 149 frames, 25 keys
  obj 3 prop 2 type 1: 0:-24 35:-24 80:664 81:-24
  obj 2 prop 2 type 1: 0:-24 20:-24 50:664 51:-24
  obj 1 prop 2 type 1: 0:-24 10:-24 35:664 36:-24 60:-24 90:664 91:-24
  obj 0 prop 2 type 1: 0:-24 40:664 41:-24 110:-24 140:664
  obj 13 prop 23 type 0: 0:0 72:17 76:17 77:0 149:17 tangents=[0/0.231865,-0.231865/0,0/-1.51204,1.51204/0.231865,-0.231865/0]
seq 3: length 20 frames, 5 keys
  obj 18 prop 15 type 1: 0:1 5:1 20:0
  obj 18 prop 7 type 1: 0:448 20:0
seq 4: length 37 frames, 54 keys
  obj 22 prop 15 type 1: 0:0 20:0 37:1
  obj 19 prop 12 type 1: 0:0 20:0 30:1
  obj 19 prop 13 type 1: 0:0 20:0 30:1
  obj 19 prop 23 type 1: 0:0 30:0 37:7 tangents=[0/0,0/0.785398,-0.785398/0]
  obj 18 prop 12 type 1: 0:0 16:0 26:1
  obj 18 prop 13 type 1: 0:0 16:0 26:1
  obj 18 prop 23 type 1: 0:0 26:0 33:7 tangents=[0/0,0/0.785398,-0.785398/0]
  obj 17 prop 12 type 1: 0:0 12:0 22:1
  obj 17 prop 13 type 1: 0:0 12:0 22:1
  obj 17 prop 23 type 1: 0:0 22:0 29:7 tangents=[0/0,0/0.785398,-0.785398/0]
  obj 16 prop 12 type 1: 0:0 8:0 18:1
  obj 16 prop 13 type 1: 0:0 8:0 18:1
  obj 16 prop 23 type 1: 0:0 18:0 25:7 tangents=[0/0,0/0.785398,-0.785398/0]
  obj 15 prop 12 type 1: 0:0 4:0 14:1
  obj 15 prop 13 type 1: 0:0 4:0 14:1
  obj 15 prop 23 type 1: 0:0 14:0 21:7 tangents=[0/0,0/0.785398,-0.785398/0]
  obj 14 prop 12 type 1: 0:0 10:1
  obj 14 prop 13 type 1: 0:0 10:1
  obj 14 prop 23 type 1: 10:0 17:7 tangents=[0/0.71883,-0.71883/0]
seq 5: length 18 frames, 10 keys
  obj 29 prop 15 type 1: 0:0 14:1
  obj 26 prop 12 type 1: 0:0 8:0 18:1
  obj 25 prop 12 type 1: 0:0 4:0 14:1
  obj 24 prop 12 type 1: 0:0 10:1
seq 6: length 14 frames, 10 keys
  obj 29 prop 15 type 1: 0:1 14:0
  obj 26 prop 12 type 1: 0:1 10:0
  obj 25 prop 12 type 1: 0:1 2:1 12:0
  obj 24 prop 12 type 1: 0:1 4:1 14:0
seq 7: length 17 frames, 38 keys
  obj 22 prop 15 type 1: 0:1 10:0
  obj 19 prop 12 type 1: 7:1 17:0
  obj 19 prop 13 type 1: 7:1 17:0
  obj 19 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
  obj 18 prop 12 type 1: 7:1 17:0
  obj 18 prop 13 type 1: 7:1 17:0
  obj 18 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
  obj 17 prop 12 type 1: 7:1 17:0
  obj 17 prop 13 type 1: 7:1 17:0
  obj 17 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
  obj 16 prop 12 type 1: 7:1 17:0
  obj 16 prop 13 type 1: 7:1 17:0
  obj 16 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
  obj 15 prop 12 type 1: 7:1 17:0
  obj 15 prop 13 type 1: 7:1 17:0
  obj 15 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
  obj 14 prop 12 type 1: 7:1 17:0
  obj 14 prop 13 type 1: 7:1 17:0
  obj 14 prop 23 type 1: 0:7 7:0 tangents=[0/-0.785398,0.785398/0]
seq 12: length 37 frames, 2 keys
  obj 21 prop 15 type 1: 0:0 37:1
```

Objects of 19298 (backdrop package, from `kaido_ui.Package.part`): 0..3 sprites 48x48 alpha 0.2 (x streaks; seq 2 sweeps their x from -24 to 664, four staggered passes
over 150 frames), 8 sprite 384x72 (x = 832, off-screen), 9 group 48x104 at (0,312), 10 group 640x144 at (0,288) (alpha 0 -> 1 and y 352 -> 288 over 30 frames), 11 group 1024x200 at (0,224)
(x -384 -> 0 over 40 frames), 13 sprite 240x224 alpha 0.2 (rotating decoration: seq 2 prop 23, 0 -> 17 over 72 frames), 14 sprite 240x304 (y 448 -> 128 over c = 20..40),
15 sprite 80x16 (sy 0 -> 28 -> 8), 16 sprite 344x256 (alpha -> 0.5), 17 shape (alpha 0 -> 1 jump at c = 30/31), 18 and 19 sprites 304x448 at (488,224) = the car artwork (textures 12/13;
obj 18 alpha 0 -> 1 over c = 40..50).
Objects of 19299 (icon package): 8 sprite 80x80 (highlight frame of icon 0, alpha 1.0 base), 9.. further highlight frames (GUESS: obj `8 + icon`, seen: obj 9 pulses after the move to icon 1), 14..19 sprites 80x80 at x = 32 + 72*i, y = 32 (the six icons; scale x/y 12/13 and rotation 23 driven by seq 4),
21 group 320x32 at (0,224) (sub label), 22 group 424x64 at (46,264) (name label, text message `0xA1D + cursor`).

### 4.4 Fill-in at C (derived from the key data, verified against `r5` 1ED860 logs)

| c (V - C) | ref F | What happens |
|---|---|---|
| 0 | 8001 | black overlay A = 128; objects 10/11/14/15/16 start moving |
| 0..40 | 8001..8041 | seq 1: panel 10 (y 352 -> 288, alpha 0 -> 1 over 30), band 11 (x -384 -> 0 over 40), sprite 14 rises c 20..40, sprite 15 (scale), sprite 16 alpha 0 -> 0.5 |
| 0..10, 4..14, 8..18, 12..22, 16..26, 20..30 | 8001..8031 | seq 4: icon i (obj 14+i) scale x/y 0 -> 1 (smoothstep, 10 frames) starting at c = 0,4,8,12,16,20 for i = 0..5 (obj 14 starts at c=0, ends 10; obj 19 from 20 to 30); then rotation pop 0 -> 7 over 7 frames starting when the scale ends |
| 0..37 | | seq 12 group 21 alpha 0 -> 1; seq 4 group 22 (name label) alpha 0 at c <= 20, -> 1 at c = 37 |
| 30..60 | 8031..8061 | seq 1: obj 9 alpha 0 -> 1, obj 13 -> 0.2; obj 17 alpha jumps to 1 at c = 31; obj 18 (car) alpha 0 -> 1 over c = 40..50; obj 19 alpha is written 1.0 at c = 61 (source not identified) |
| 19 | 8020 | overlay finished (A = 0 from c = 19) |
| 60..61 | 8061/8062 | seq 1 ends (c = 60); input lock released at c = 62; blink starts at c = 61 |

Ref cross-check (mean/max of `frames_modesel`): F = 8002 mean 1.4 max 12 (A = 121 over a black frame -> 255*(1 - 121/128) ~ 14), linear rise to max 231 at 8019
(A = 12 at c = 18 -> 231) and 255 at 8020 (c = 19): matches A(c) = int(128*(20 - c)/20).

### 4.5 Select fade-in overlay (answer to trace 4, second part; FACT)

* GS draw (r10): prim 6 (sprite), tme = 0, abe = 1, ALPHA = 0x44 (Cd*(1 - A/128)), RGBAQ (0,0,0,A), issued after all other draws of the frame.
  The brightness variable is the screen manager word `*(0x4FEB98) + 0x48` (= 0xD6CA98): set to 0x14 (20) at V = 7987 (screen start), decrements 1 per vsync
  from V = 8011 (0x13 at 8011, 0x12 at 8012 ... 0 at 8030; WATCH `r14`). Measured A per GS vsync label: 8012:128, 8013:121, 8014:115, 8015:108, 8016:102, 8017:96,
  8018:89, 8019:83, 8020:76, 8021:70, 8022:64, 8023:57, 8024:51, 8025:44, 8026:38, 8027:32, 8028:25, 8029:19, 8030:12, 8031:0 =
  `int(128 * (20 - c) / 20)` for c = 0..18, 0 afterwards (the c = 19 value 6 is not drawn). The overlay is LINEAR.
* The function that draws this overlay was not identified (GUESS: the transition/fade helper under FUN_0020A4F0 / FUN_0020CBD0, which owns +0x48; the movie scene's
  FUN_00328220 is NOT used here: it is not called after V = 7963).

### 4.6 Input lock and the pad command words (answer to trace 2; FACT)

* FUN_00218920 is NOT the command-word source: logged 437 calls, always `a0 = 0, a1 = 0x7E8, a2 = 1` with v0 = 1 (a pad-slot status query); its value never changed with a press.
* The menu command words are the global array `P = *(0x4FEBB8)` = 0xCDD5D0 read by FUN_0023E070: `P[0]` input enable (1 normally; set to 0 at V = 8011 = C and back to 1 at V = 8073 = C+62,
  i.e. the select screen ignores the pad for 62 vsync after the constructor), `P[1]` = player-1 command, `P[2]` = player-2 command,
  `P[5]`, `P[6]` = 0x187FFF accept masks. Idle value of `P[1]` is 0x100000 (0x80000 = pad not connected, `P[2]` alternates 0x80000/0x100000 every vsync: second pad absent).
* `P[1]` for a Right press at V = 8520: 0x00000008 at V = 8520 only; back to 0x100000 at V = 8521 (hold was 9 vsync). So the command is a ONE-VSYNC pulse at the press
  (edge-triggered); no auto-repeat inside 9 vsync (repeat delay 20 vsync from the pad code, GUESS). Command bits: 1 UP, 2 DOWN, 4 LEFT, 8 RIGHT, 0x10 OK, 0x20 CANCEL (decoded in FUN_0023E070:
  `uVar9 == 0x10` -> FUN_0023DD80, `0x20` -> back).
* Title/opening skip does not use these words (section 2): it OR-s the pad slots through FUN_0022AEF0 and tests the 0x01000182 mask.

## 5. Cursor move (right press at V = P_m; `r5`: P_m = 8520, 8700, 8880, 9060; FACT)

| c (V - P_m) | Event |
|---|---|
| 0 | `P[1] = 8` (one vsync); FUN_0023D940 is called from 0x216430 (inside the FUN_00216370 range, right handler) and FUN_00220330 -> 202450 starts seq 3 in slot 0xD of 19298; cursor byte at obj+0xCD changes (watch 0xD6CC7C: 0x00 -> 0x01 -> 0x02 -> 0x04 -> 0x05 for icons 0,1,2,4,5) in the same vsync |
| 0 | highlight blink restarts on the new icon: `(obj 9, prop 15)` = 1.0 at c = 0 (seq 0 re-armed on the frame object of the new icon, slot 15 of 19299), then 1 -> 0.3 over 30 frames, loop period 31 |
| 0..5 | seq 3 holds: car image obj 18 alpha 1.0, y prop (7) 448 -> 0 (smoothstep over 20 frames: 448, 444.7, 435.4, 420.8, 401.4, 378.0, 351.2, ...) |
| 6..20 | obj 18 alpha smoothstep 1 -> 0 (0.987 at c = 6, 0.55 at c = 12, 0.049 at c = 18, 0 at c = 20) = the visible change `first change +6 frames`; reaches 0 at c = 20 |
| 20..25 | end of seq 3 (length 20); the ref "settled ~+25" includes the presentation lag (ref F = V - 9) and an artwork swap that was not traced (open) |

VS (icon 3) is skipped because only icons whose bit is set in the enable mask 0x37 (FUN_002217C0 arg, 110111b) are reachable (right x3 from icon 0 lands on icon 4; right x4 on icon 5). Cursor byte history in the traced runs:
`t_4`: 0 -> 1 (8100), 2 (8130), 4 (8160), 5 (8190).

## 6. Cursor -> target (answer to trace 5; FACT, runs `t_0` .. `t_4`, cross at V = 8340, second cross at 8490)

FUN_0023DD80 (confirm, OK = Cross/Circle word 0x10) with the menu state `FUN_0020C0B0` = 0 (icon row) / 1 (sub menu). Calls to FUN_0020B7D0(menu, target, 1) logged:

| Cursor (icon) | Press | FUN_0020B7D0 target | Manager +0x1C written | Evidence |
|---|---|---|---|---|
| 0 CONQUEST MODE | cross #1 | none: state 0 -> 1 (sub menu opens) | - | `t_0`: no call at 8340 |
| 0, sub-cursor 0 | cross #2 | 0x0D (13) (0x0C if the byte at `FUN_00313B20(0)+0xD14` is 0, from the decompiled code) | V = 8530 (call at 8490: +40) | `t_0`, `from=0x23DEDC` |
| 1 | cross | 0x1E (30) | V = 8380 (call 8340: +40) | `t_1`, `from=0x23DDF4` |
| 2 | cross #1 | sub menu (state 1) | - | `t_2` |
| 2, sub-cursor 0 | cross #2 | 0x21 (33) | V = 8530 | `t_2`, `from=0x23DEEC` |
| 3 (VS BATTLE, disabled/skipped) | - | 0x2F (47) (static: only reachable with the enable bit) | - | not reachable single-pad; FUN_0023DD80 case 3 |
| 4 | cross | 0x23 (35) | V = 8380 | `t_3`, `from=0x23DE24` |
| 5 | cross | 0x16 (22) | V = 8380 | `t_4`, `from=0x23DE38` |
| any (state 0) | cancel | n/a (handled by the history stack, FUN_0023E070 `0x20`) | | not traced |

The manager request `+0x1C` changes exactly 40 vsync after the FUN_0020B7D0 call (the select screen's own exit fade, GUESS: 40-frame transition counter); the
select screen keeps rendering during these 40 frames (not traced). Target id meaning: 0x1E = HOME (scene-names memory: "old garage"), 0x0D/0x0C = CONQUEST sub-flow (GUESS), 0x21, 0x23, 0x16: not identified.

## 7. Blink (answer to trace 7; FACT)

* Sequence 0 (motion bank 19297, `{obj 0 prop 15: 0:1.0, 30:0.3}`, length 30, loop) started on slot 15 of instance 19299 by FUN_00220E50 (return 0x2211D8, write seen by WATCH at V = 8072 = C+61) on the highlight frame object of the cursor icon
  (obj 8 for icon 0: `r5` shows `(8,15)` written from c = 61: 1.0, 0.998, 0.991, 0.98, 0.966, ... 0.3 at c = 91, then 1.0 at c = 92 ...).
* Alpha(c) = 1 - 0.7 * smoothstep(c/30) for c = 0..30 (measured: c=21: 0.451, c=22: 0.423, c=30: 0.3); at c = 31 the loop restarts at 1.0, so the period is 31 frames. The oracle's
  "22 on / 9 off" is a threshold effect of this curve (alpha >= ~0.44 for c = 0..21 = 22 frames, below for c = 22..30 = 9 frames; GUESS on the threshold, the 22/9 split itself is measured in the ref frames),
  not two discrete states. After a cursor move seq 0 is restarted at c = 0 (alpha 1.0 at once).
* The first blink starts at C+61 -> ref F = 8062 (matches "highlight appears 8062").

## 8. Source of the Start "request" and what the Start handler does NOT do (answers to trace 1)

* `+0x1C` of the screen manager (0xD6CA6C) is written only by FUN_0020A720 (V = 7987 / 1285: 0xF) and by the select screen's FUN_0020B7D0 path (targets above) and by boot code (0x35 at V = 179/180
  from 0x36A5A0, value 1 at V = 32 from 0x1A0084 chain). Nothing writes it during the fade-out (7920..7986).
* Title press (`r1/r4`), opening press (`r12`) and cross on the title (`r13`) go through the SAME path: skip flag at P, fade, FUN_0019FF80(1) at P+44 (title) / P+62 (opening), screen request 0xF at P+67 / P+85, constructor at P+91 / P+109.

## 9. LBN 1237017 (answer to trace 6; FACT for what, GUESS for why)

* `trace_lbn = 1048733 + toc_lbn` (0x10009D). 1236761 = 1048733 + 188028 = the start of TOC entry 3027 (record lbn 188028, a ~1.1 GB stream area), 1237017 = +256 sectors.
* The reads are consecutive chunks of that one entry: 1236761 (256 sectors, V = 8015), 1237017 (136, V = 8232), 1237153 (120, V = 8537), 1237273 (136, V = 8806), 1237409 (120, V = 9110): lengths
  alternate 136/120 sectors, destination alternates 0x654BC0 / 0x698BC0 (double buffer), spacing ~270..300 vsync; requester `ra = 0x14A164` (sync-load path, CD thread). They do NOT correlate with cursor moves
  (moves at 8520/8700/8880/9060, reads at 8232/8537/8806/9110) and are not graphics (no GS upload follows). Conclusion: a streamed audio data feed (BGM for the select screen; GUESS on "BGM", FACT on "periodic double-buffered sequential stream of TOC 3027").
* The car artwork per cursor is NOT loaded from the disc: the only reads between V = 8100 and 9150 are these stream chunks (`r5.err`), none right after a cursor move.

## 10. Static facts kept from the earlier analysis

* UI instance table at 0x3C3BE0, 12 bytes per entry `{toc, n_pics, vram_blocks}`: instance 40 = TOC 19298 (18 pics, 55 VRAM blocks), 41 = 19299 (10, 29), 42 = 19300 (5, 34); motion bank TOC 19297 (949 sequences);
  message tables id < 709 -> 19074, else 19075[id-709]; list for screen 15 `PTR_DAT_003C5EA0[15]`, loaded by FUN_0020D400 / FUN_0020D720 at C-23 (V = 7988).
* Label text: message `0xA1D + cursor` (global 2589-2594), drawn through FUN_002221F0(inst, group 0x14, id); cursor 0 = "CONQUEST MODE".
* Cursor stepping: enable mask walk FUN_001E8E60 (wraps), result struct from FUN_00216270 (left) / FUN_00216370 (right); Up/Down do nothing on the icon row.
* Greying: FUN_002217C0(inst, 0x16, 0x37): bits clear -> alpha 0.3 (0x3E99999A), set -> 1.0, set with FUN_001EDF90 (immediate property write, "15" is the property id 0xF = alpha, not a duration).
  So the VS icon is simply alpha 0.3, no 15-frame tween (earlier GUESS corrected: the second argument of FUN_001EDF90 is the property index).
* Pad slot tracker bits: libpad2 is HLE (0x1AF7F0); `[PADREAD]` masks seen: Start 0x0008, Right 0x0020, Cross 0x4000, Circle 0x2000 (active high in the log).

## 11. Open questions

1. Which function draws the 20-frame black fade-in overlay (owner of manager+0x48); the 40-frame exit delay between FUN_0020B7D0 and the +0x1C write.
2. The car artwork swap after a cursor move: which sequence/clut change brings in the new image after seq 3 fades obj 18 out (obj 19? clut bank?). Only seq 3 was traced.
3. Whether the movie teardown length (14 title / 32 opening vsync) is deterministic or stream-dependent; whether a button held before the title starts triggers the skip (edge vs level).
4. Behaviour of the sub menu (state 1) of CONQUEST and icon 2 (items and the 0x0C/0x0D choice), cancel/back navigation, VS icon (0x2F) with a second pad.
5. Exact semantics of the key tangent words (<= 0.013 error with smoothstep over the traced keys) and of keys with time > 0 as first key (starts from the current value).
6. The movie-scene sound cue FUN_001D7510 on skip and the select-screen BGM start.

## 12. Trace code added (all env-gated, zero cost when unset)

`PS2Recomp/ps2xRuntime/src/lib/ps2_runtime.cpp` (single file, 124 added lines, before/inside `PS2Runtime::dispatchGuestBranch`, lines ~1620-1800):
* `PS2X_TRACE_CALLS="218920r,1ED860,..."`: `[CALLTRACE] vsync fn from a0..a3 ra sp f12` on entry of those guest functions (hex; trailing `r` also `[CALLRET] v0 v1`).
* `PS2X_TRACE_WATCH="4FEB98,*4FEB98+1C,..."`: word addresses polled at every guest call, `[WATCH] vsync addr old new next_call from ra hist` on change (`*A+O` = word at (word at A) + O).
* `PS2X_TRACE_ALLCALLS=from:to`: `[C] vsync target source` for every guest call in the vsync window (use with care: ~650 lines per vsync).
Existing traces used: `PS2X_TRACE_FRAME_VSYNC`, `PS2X_TRACE_FILES`, `PS2X_TRACE_GS(+_FROM/_TO)`, `PS2X_INPUT_SCRIPT(_VSYNC)`, `PS2X_EXIT_AFTER_VSYNC`. Helper runner `build/native_ref/re/run.sh`.


## Prototype notes (native/tools/compose_modesel.py, not validated)

Frames: oracle `build/native_ref/frames_opskip`. Blink: 31-frame period; the highlight alpha ramps down over
~29 frames after a step (corner R-B value 92 -> 18), steps at 1361, 1392, 1423, 1454, 1485. Static candidates:
ON 1393 (highlight fully orange, car/bar/logo static), OFF 1420 (tan, all regions static).

Facts used by the prototype:
* Packages drawn in order 19298 (backdrop, logo sprite 12 uses its texture size 224x128 at (24,48), car pictures 12/13),
  19299 (bar group 0, icon row group 1 with VS alpha 0.3, highlight box group 2 = pic 0 CLUT bank 0, frame group 3 = pic 1
  8 CLUT banks; the non-cursor frames use bank 7, the dark outline/shadow), 19241 (help bar bitmaps: GENKI footer
  p3, "SELECT SHORT CUT MENU" p0, "OK" p1, "CANCEL" p2; 19303 is identical).
* 19300 (popup lists, bars and text rows at (80,272)) is NOT drawn in the static screen (it would add orange bars).
* Label: message 1880 ("CONQUEST MODE", codes = font cell index) laid out with the width table TOC 19073
  (advance = u16[1+code]; total 168 px = oracle width). Text box 19299 root part 20 at (48,233), 256x16.
* Padded picture rows: stride = img_size / h (8-byte padding, e.g. 88x16 PSMT4 = 48 bytes/row). Applied in
  kaido_ui_scene.picture_tex with a fallback to the old stride when img_size is not a multiple of h.

Measured (frame 1393, ON; full frame without x=639):
* PSNR 21.8 dB overall; background 29.2, bar+label 13.1, icons 22.1, car 23.4, help bar 14.8. Frame 1420 (OFF) 21.7.
* Known wrong: label glyphs (oracle is a bold ~15 px face, font 19068/19069/19070 do not match its shape; the
  glyph colour is bank 0 black; placement fitted to dy=-2); help bar "CANCEL" bitmap (88x16) decodes as garbage
  (stride or palette issue not yet solved); the bottom band below y=404 is light grey in the oracle (disabled help
  row) and dark in the render; the blink ramp is not modelled (the render is a binary on/off of the highlight box);
  car/icon edges show small systematic differences (filtering or texel alignment not checked against the GS model).
* Load-screen regression: compose_load2.py --frames 100 130 gives min 56.99 / mean 57.63 after the stride change
  (same numbers as before the change). Only 19654 pic 7 is padded in the load-screen packages and it now falls back
  to the old stride; no HEAD-vs-patched PSNR run was done.
* The 35 dB target is NOT reached. Open: bold label face, help bar bitmap decode, bottom band, blink alpha ramp,
  and the exact GS filter/texel alignment of the 1:1 sprites.

## 13. Frame map and field model (measured 2026-12-04, run `modesel_run.stderr.log` + fit on `frames_modesel`)

* Present index F -> vsync at present (`[FRAMEVSYNC]`, this run): F 7904 -> V 7920, 7911 -> 7927, 7941 -> 7957,
  8001 -> 8015, 8002 -> 8017, 8062 -> 8078, 8520 -> 8536, 9944 -> 9960 (V = F + 16 at the presents).
  Presents were doubled / dropped at F 7977, 7983, 7986, 7999, 8002, 8004 (gaps of 2 vsync). The present-time vsync is
  NOT the vsync of the content shown: the content is fitted below.
* Fade-out content (fit of frame F against `frames_title` at the same index; no oracle pixel values are used in the
  model): the presented frame shows black-quad step k = F - 7910 (A(k) = round(128 k / 30)). That is game vsync
  P + k with P = 7920 at F = 7910. Frames F 7902..7910 equal `frames_title` exactly (A = 0). 7941..8000 are black.
* INTERLACE: the frame is two fields. Rows of parity F & 1 carry step k, rows of the other parity carry step k - 1.
  Fit per parity: even-row and odd-row sets each reach 50-51 dB with their own alpha (e.g. F 7915: even A = 17,
  odd A = 21), while a single alpha for all rows caps at 36-39 dB. With the field model the fade-out window is:
  7904..8000 min 50.72 dB, mean 79.79 dB (99 dB on the black frames). Blend rule: (dst * (128 - A) + 64) >> 7
  (round-half-up); the floor / GS-subtract variants are 0.5-1 dB worse.
* Consequence: the 21.8 dB static prototype renders into a single full-height frame and has no field model. The
  static frame of the oracle is built from two 640x224 field buffers (fbp 210 = even rows, fbp 140 = odd rows; the
  same as compose_load.compose_frame). Any static-window comparison must apply the field split.
* `compose_modesel.py --range A B` now reproduces the fade-out window (see code, `transition_frame`).


## 14. GS trace of the select screen and replay status (2026-12-04)

* Trace: `build/native_ref/trace_gs_modesel/run2` (GS draws + texture dumps + host upload dump, vsync 7918..8610, same
  input script as the reference run; exit reached normally). 137,503 host->local transfers (405 MB), 124,002 draws.
* The static frame is drawn into two 640x224 field buffers (fbp 210 = even rows, fbp 140 = odd rows). Draws with
  scissor 0..447 into fbp 0 are the 32-pixel CLEAR strips (tme 0, rgba 0, uv 2816,512).
* From 8086 on, about 150 transfers per vsync write into the CLUT area (dbp 10656, CT32 8x2 blocks) and into the
  PSMT8/PSMT4 texture areas (10720, 10752): the select screen rewrites its palettes every vsync. This is the mechanism
  to model for the blink / highlight and for part of the icon animation (not yet analysed).
* Texture identification by matching the first 64 bytes of each host upload chunk against the disc TOC entries:
  - big static uploads (dbp 12576 152x224 CT32, 10912 240x304, 11680 344x256 PSMT4, 10784 256x200, 11168 384x72):
    TOC 19298 (backdrop, car art, logo);
  - 80x80 PSMT8 icon uploads (dbp 10688/10720): TOC 19299;
  - help-bar chunks (dbp 10688 88x16, 10688 32x8 PSMT8/CT16): TOC 19241 / 19302 / 19303 (the 19303 copy is identical).
  Many 16x16 CT32 chunks (dbp 10656..10732) match several TOC entries (common pattern); not resolved.
* Replay (`native/tools/compose_modesel.py` is NOT the replay; the replay script is scratch only): traced draws
  through the GS model of compose_load.py, host uploads applied in order, textures overlaid from the first-use dumps.
  Result: fade-out frames 7920..8000 mean 74-75 dB (shift 10..12), but the static frames 8052..8500 only 15.8 dB mean
  (min 13.7). So the replay has a defect for the static draws (candidates: first-use dump overlay order, CLUT latch
  handling of cld 4/5 with per-draw TEX0, field pairing). Not resolved; the static prototype (21.7 dB) is still better.
* Status: 35 dB NOT reached for the static, fade-in, blink or cursor windows. Fade-out window (7904..8000) reaches
  min 50.7 dB with the field model in compose_modesel.py `--range`.
