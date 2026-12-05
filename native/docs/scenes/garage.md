# GARAGE screen (screen id 0x0A) - static study

Status: static reverse engineering only (Ghidra 12.1.4 headless, copy of the project; game ELF SLPM_660.22).
Marks: **FACT** = read from code/data, **GUESS** = inferred. Addresses are EE RAM / ELF virtual addresses.
Decoder: `native/tools/kaido_model.py`. Formats: `native/docs/FORMATS.md` section 10.

## 0. Summary
- FACT: screen 0x0A (constructor FUN_00273FF0, reached from HOME item 0) is a **2D 9-item menu**. It is not a 3D screen.
  The 3D room and the car are drawn by the **manager-level 3D layer** (mgr+0x88 object), which GARAGE only drives
  by messages. Kind 2 of that layer (0xA40-byte object, vtable 0x3E31B0) is shared by HOME, GARAGE and others and
  persists across them.
- FACT: menu items (message ids 983..991 + sub text 2827..2835): PLAYER'S CAR, TUNE UP, CONNECTION NET, STATE PLAYER,
  RIVAL INFO, SPONSOR INFO, PRIZE INFO, COURSE INFO, DOLL.
- FACT: the car shown comes from the save (section 4); its TOC entries follow from a model-id table.

## 1. Framework (shared with HOME, FACT)
- Ctor switch FUN_0020DCA0; resource list per screen at PTR_DAT_003C5EA0[id] (u16 UI-instance ids, 0xFFFE end);
  instance table 0x3C3BE0, 12 bytes each {toc, pics, blocks}.
- Vtable: +8 dtor, +0x10 build, +0x14 leave, +0x1C update, +0x20 redraw, +0x24 state-enter, +0x2C poll, +0x30 draw.
- Menu state machine FUN_0020B820; target request FUN_0020B7D0 starts the 40-frame fade (mgr+0x4C = 0x28).
- 3D layer: mgr+0x88 object, +0x8C state, +0x8D kind (0..7), +0x8E previous kind. FUN_0020F690 picks the kind per target
  screen, FUN_0020F280 allocates and runs the state machine, FUN_0020F230(cmd,arg) is the message entry, FUN_0020F0E0 the draw hook.

## 2. Resource list of screen 0x0A (FACT, list at 0x3C5350, 31 entries)
Instances -> TOC (UI packages, see ui_engine.md): 0x00:19301, 0x01:19302, 0x02:19303, 0x03:19304, 0x04:19305,
0x05:19739, 0x06:19306, 0x07:19307, 0x08:19580, 0x09:19614, 0x25:19425, 0x26:19426, 0x27:19484, 0xF7:19435,
0xF1:19429, 0xF2:19430, 0xF3:19431, 0xF4:19432, 0xF5:19433, 0xF6:19434, 0x143:19513, 0x123:19500, 0x124:19501,
0x151:19556, 0x0A:19324, 0x0E:19448 (220 pictures, the font/parts set), 0xEF:19427, 0xF0:19428, 0x4F:19555,
0x15F:19568, 0x19:19705.
GARAGE-specific (the screen's own overlay): 0x123 (19500) and 0x124 (19501); the rest is the common menu kit.

## 3. Static load timeline (FACT for the TOC ids read after selecting GARAGE; oracle trace build/native_ref/hr/garage_a1.err, GARAGE selected V 11880)
```
V11921: 19500 19501 | 19556 19324 19448 | 19427 | 19428 19555 | 19568 | 19705      2D UI packages of section 2
V11934: 2858  (room, night, TOC 0xB28+2)      then 18 19 20 (props + TIM2s), 2576 2579 (wheels), 2829 (shared car pkg of a car)
V11939-11942: 2829 2829 | 2479 (shared car pkg of model 437) | 2474 2475 (LOD0 / LOD1 of model 437)
V11948: 35  V11954: 21 (small TIM2)
```
GUESS: 2829 is the shared package of another car (model 0x17C-range row 2 formula) used as a preview, 2576/2579 are
wheel / tyre packages. Car 247 (the save's current car) -> model 437 -> TOC 2479 shared + LODs 2474..2478.
After V11954 only the 3098 stream (BGM/SE streaming, 120/136 sector reads per ~20 vsyncs) continues.

## 4. Car choice and load (FACT)
- Save current-car chain: sys+0x387C / 0x3880 / 0xE40 list -> car record +0x08 = car DB id (FORMATS 8b).
- Car DB: TOC 2870 = 264 records of 0x1C00 bytes (name at +0, floats follow), via FUN_00185C10(id); TOC 2869 table FUN_00185BE0.
- Model id = u16 table at 0x3C6C40 `[car id][flag]` (FUN_00314D30; for car 247 -> 437, 264 entries, ids 0..453).
- TOC ids from model id (FUN_00177E00): ids < 0x17C: `base = (id>>1)*11 + 0x2A`, row(id&1): even = shared +10, LODs +1,+3,+5,+7,+9;
  odd = shared +10, LODs +0,+2,+4,+6,+8. ids >= 0x17C: `base = (id-0x17C)*6 + 0x82A + 0x2A`, shared +5, LODs +0..+4.
  Rooms: TOC 0xB28 + env id (FUN_0017BD40), env 1 = 2857 (day), 2 = 2858 (night).
- Loader: FUN_001A06E0(tocIndex,...) loads one TOC entry from a RAM copy of BUILD.TOC; resource manager (vtable 0x3E0840,
  global 0x3F8530, 8 resource types), scene (vtable 0x3E08C0, global 0x3F8640); pools FUN_00323AF0 / 003235A0 / 00324330 (flag 0x10 = loaded);
  list records of 5 words via FUN_0017E670.

## 5. Model data (see FORMATS 10)
Car LOD packages: 44 meshes for LOD0 of an older model (TOC 1395: 763920 bytes, 9230 vertices in the body mesh, 19503 vertices total);
model 437: LOD0 TOC 2474 (537504 bytes, 11 meshes, 5917 body vertices), LOD1 2475 (4670), shared 2479 (21 meshes, 653 vertices).
Textures: raw block bank (512x512 PSMT8 body atlas, headlight / badge / grille tiles). Room TOC 2857/2858: one dome mesh
(1785 vertices, 38 batches, 256x256 PSMT8 TIM2). Decoding verified by rendering the body as a recognisable sedan.
Not decoded: sub-part header GS registers, strip breaks without flag slot (GUESS), skinned parts.

## 6. Camera, lights, turntable (phase 2)
FACT (static tables, game ELF): garage camera preset A at 0x3CAB00: eye (0, 1.65, 10), target (0, 0.53, 0), 33.0 (degrees, horizontal FOV);
preset B at 0x3CAB30: eye (0, 1.65, 10), target (0, 0.45, 0), 40.0 and 0x78. Copies at 0x3CA970 (eye, target, target). Light block
0x3CA9C0: ambient (0.53, 0.53, 0.53), light directions (-20,-100,-60), (30,-90,20), (0,0,10) (unnormalised), colours 0.5 (0x3CAA00).
Turntable angles +-1.5708 (pi/2) at 0x3CAB80..0x3CABB0 (FUN_003658D0 applies the rotation; per-frame spin speed not extracted: GUESS it is
in the 0x3CAB60 block, first float 2.0).
FACT (VU memory of the trace, snapshot 9, vsync 9080): qw 21..24 hold the projection: (1080.3,0,0,0), (0,985.775,0,0), (2048,2048,-63.06,1),
(0,0,32531.5,0). 1080.3 = 320 / tan(16.5 deg), i.e. horizontal FOV 33 deg for a 640 wide game area; 985.775 = 1080.3 * 0.9125 (GUESS: aspect
factor). Screen x = 2048 + 1080.3 * X / Z, y likewise (the GS 2048 offset), z' = -63.06 * Z + 32531.5 (row-vector convention, w' = Z).
qw 17..20 view matrix (translation row (-0.5267, 0.0586, 10.12): camera 10 units away), qw 41..44 object matrix, qw 9..12 light matrix.
Lights in VU memory: qw 5,6,7 light colours (0.5,0.5,0.5), qw 8 ambient (0.53,0.53,0.53,1), qw 9.. light direction (0.169,-0.309,0).
The final matrices are built by the microcode itself (7.2).

### 6.1 Placement check with the camera presets (no oracle)
Tool: `native/tools/garage_preview.py` (read-only; renders to `build/garage_scratch/preview_<cam>_<angle>.png`, 640x448). Method: car body
(TOC 2474 LOD0 + shared 2479) with the model matrix Ry(angle) * (p + (0,-0.1756,0)), view from preset A or B (eye (0,1.65,10), targets
(0,0.53,0) / (0,0.45,0)), projection fx 1080.3 / fy 985.775, screen centre (320, 223.5) (= XYOFFSET 1728 / 1824.5 read as 2048 - centre).
Approximations: triangles = `strips_to_tris` per batch (GUESS strip breaks) with triangles of an edge > 1.0 dropped (strip-join artifacts),
painter's sort, fixed Lambert from the disc normals. Wheels are NOT decoded: TOC 2576..2582 are centred on their own origin (tyre radius 0.21,
z +-0.07) and the corner placement is not in the disc. Preview uses TOC 2579 tyre meshes 0/1 at GUESSED corners (x +-1.4, y 0.21, z +-0.80).
Results (FACT for the body, GUESS for wheels): body disc bbox x -2.33..2.23 (length 4.56), y -0.02..1.19, z +-0.98. Preset A, angle 0
(`preview_A_0.png`): car side view, nose to screen left (long low slope), rear wing top right, upright, 502 px wide, centre about (329, 240),
bottom at y 309. Angle +-pi/2 (`preview_A_1.5708.png`, `preview_A_-1.5708.png`): end-on, upright, about 240 px wide. Preset B (`preview_B_0.png`,
`preview_B_1.5708.png`): about 8 px higher. Y convention: world +Y up on screen is upright; `--ydown` flips the car (wheels on top,
`preview_A_0_ydown.png`), so +Y up is the right choice. Mirror (`--mirror`, `preview_A_0_mirror.png`) puts the nose on the right; mesh alone
does not settle which is the true front, so the default (nose left, spoiler at the high end) is kept as the working guess. Square pixels
(`--fov-fy square`, fy = fx, `preview_A_0_square.png`) make the car 9 percent taller; not decided.
Against the 2D frame (`build/native_ref/garage_look/frame_11990.png`, blended in `build/garage_scratch/overlay_preview_A_0_on_11990.png`):
the car spans y 171..309 and covers the GARAGE title, the PLAYER'S CAR bar and the icon row. The free area above the title is only about
y 60..190. So with these presets as the only input the car would sit 80..110 px too low for the visible free area: either the 3D viewport /
offset differs from the assumed centre, or the 2D layer is translucent there. Not resolved without GS data (open).

## 7. VU1 microcode (phase 2; image = 1802 instructions, hash 0x97de35690434486e, `native/tools/vu1_disasm.py`)
Method: the image was assembled from the trace's `micro_*.bin` (`vu1_disasm.py --assemble`) and disassembled; the disassembly was then
**replayed** (7.6) against the oracle trace, so statements marked FACT below are the ones the replay depends on.

### 7.1 Entry points and roles
| PC | Seen as | Role |
|---|---|---|
| 0x000 | MSCAL (313 x) | FACT setup per object: three 4x4 products via the sub at 0x2298 (see 7.2), loads vf01-08, vf09-12, vf16-19, vf27, vf31; E-bit, resume 0x110 |
| 0x110 | resume | B 0x0DA8: lit loop (colour = vertex colour x light) |
| 0x1C0 | MSCAL (697 x) | FACT "begin batch": reads flag word vi09 = VU mem 53.x, scales material colour (vf28 -> qw 218, qw 219), XGKICK of the A+D GS-state packet at qw 64 (tag 0x...0E00..., 3..9 registers: TEX0, ALPHA, ...), E-bit |
| 0x240 | resume (671 x) | FACT dispatcher on vi09 bits: 0x200 -> 0x35C8, 0x400 -> 0x16A8, (0x1002) -> 0x1CD8, 0x140 -> 0x14C0, 0x800 -> table by flags, else 0x330 |
| 0x330 / 0x458 | via 0x240 | FACT default loop: bbox test (0x2FF8), then per vertex transform + divide + clip + backface (7.3); output at VU qw TOP+206 |
| 0x6D0, 0xA48..0xAC8, 0xD88, 0xDA8, 0xE68, 0xFD0 | resume points (E-bit stops) | FACT variants of the same loop (colour source: V3-8 normal x light / V4-8 byte colour / S-8 flag; flag from the LSB of position Y in 0xE68) |
| 0x1188 -> 0x11A0, 0x14A8, 0x1690, 0x1970 | resume points | FACT other variants (0x1CB8 family has the normal / environment path) |
| 0x1CB8 -> 0x16A8 / 0x1CD8 / 0x1E10 | resume (2891 x, most common) | FACT lit + reflection: first XGKICK prim 0x3C (textured, lit), then an A+D packet (32 bytes), then prim 0x27C (alpha blend, context 2, reflection UV from the normal), then the A+D packet of qw 64 (160 bytes) |
| 0x2298 | BAL | FACT 4x4 matrix product `dest[j] = sum_i A[i] * B[j][i]` (row-vector convention) |
| 0x2360-0x2F20 | BAL from loops | FACT triangle clipper (used when the CLIP history is neither all-inside nor all-outside); 0x2E70 saves, 0x2F20 restores the registers |
| 0x2FF8 | BAL from the batch entries | FACT bounding-box cull: the 8 bbox corners of the batch header (qw TOP / TOP+1) are transformed with the clip matrix and tested with the FCOR plane patterns 0xFDF7DF.. |

### 7.2 Setup program (0x000..0x108) and VU data memory map (FACT unless marked)
| qw | content |
|---|---|
| 0 / 1 | (1,1,1,1) / (255,255,255,128) material scale |
| 5..8 | three light colours (0.5) and ambient (0.53,0.53,0.53,1) -> vf09..vf12 |
| 9..12 | light directions matrix (world); rotated to object space into qw 88..91 -> vf05..vf08 |
| 17..20, 21..24 | view matrix, projection (section 6) |
| 25..28, 29..31 | second camera-related matrix, GUESS shadow / env matrix |
| 32 | (-1, 1, 0, -255): vf31 = winding sign x/y, fog constant w (255) |
| 33..36 | clip scale (0.0005..), (-1.024,-1.024,1.00006,1) |
| 41..44 | object (model) matrix (EE writes 12 qw at 41..52) |
| 45..52 | clip matrices |
| 53 | x = flag word vi09 (program selector, see 7.1); 54 material colour (e.g. 1,1,1,0.8); 55, 56 (1,1,1,1); 59/60 GIF tag words |
| 64..73 | A+D packet of GS registers kicked by 0x1C0 |
| 84..87 | combined screen matrix = obj(41..44) x view(17..20) x proj(21..24) (BAL 0x2298 twice via qw 92..95); vf01..vf04 |
| 88..91 | light matrix; 92..95 scratch; 218/219 material; 224..236 save area of the clipper |
| TOP = 239 or 631 | vertex batch (double buffer): TOP bbox min (w = winding sign), TOP+1 bbox max (w = n | 0x8000), vertices from TOP+2, stride 4: pos / uv (ints, ITOF12) / normal / flag-or-colour |
| TOP+204 + 2 | output GIF packet (XGKICK source, e.g. qw 445 or 837) |

### 7.3 Main loop semantics (FACT, replay-verified, program 0x330/0x458 and variants)
Per vertex (software pipelined over 4 vertices):
1. `ACC = vf01*x + vf02*y + vf03*z + vf04` gives screen-space (X,Y,Z,W) (vf03 in the 0x458 listing); the same for the clip matrix vf16..19.
2. `Q = 1/W` (`DIV Q, vf00.w, W`), `xyz = XYZ*Q`, `FTOI4` -> 12.4 fixed X/Y and Z*16 (XYZ2.z). Fog: `F = min(255, 255*(W - vf31.z))` then
   `FTOI4`; F is stored in the XYZF2 w lane (x16); in GARAGE the matrix scale makes W huge so F = 255 (no fog).
3. ST = `(ITOF12(uv)) * Q` with z = Q (RGBAQ Q = same). Colour = `ITOF0(bytes) * material` (vf26 or vf23 = qw 218 x 1/255 x qw 54), FTOI0, clamped by `MINI vf28` (255).
4. `CLIP xyz, w` on the three last vertices (3 x 6 bits history); `FCAND 0x3FFFF` = any of the last three outside a plane.
5. Backface: `OPMULA/OPMSUB` cross product of the screen-space edges, `z * vf31.y` (winding sign from the batch header, flipped each
   vertex: `MULbc.y vf31, vf31, vf31.x`), sign flag read with `FMAND vi, 0x20` (MAC sign of z).
6. ADC bit (0x8000 in XYZF2.w; vi13 = 0x8000 built from `IADDIU 0x7FFF + 1`) is OR-ed in when: the strip-start flag is set (LSB of the Y
   position bits in 0xE68, or the flag byte vi12 & 1), or the clip history is non-zero, or the triangle is backfacing. Triangles that need
   clipping go through the clipper (0x2360+) which rebuilds the packet.
7. GIF packet: tag (NLOOP = n, EOP, PRE with PRIM, NREG = 3: ST, RGBAQ, XYZF2) written as `ISWR.x`/`SQI.yzw`, then 3 qw per vertex.
8. Double buffering: `XTOP vi04` at every resume; EE UNPACKs the next batch into the other TOPS half while the program runs; one E-bit stop per batch.
Integer-ALU quirk (FACT, needed for exact results): a branch that reads an integer register written by the previous instruction
(IADDIU, IADD/ISUB/IAND/IOR, IADDI, LQI/SQI/LQD/SQD pointer, MTIR) reads the OLD value. FMAND/FCAND/ILW results are seen immediately.
Flag pipeline: MAC and CLIP flags become visible 4 cycles after the FMAC op; Q 7 cycles after DIV.

### 7.4 Which program draws what (FACT; phase 3 trace build/native_ref/vu_garage2, V 9120..9121, `PS2X_TRACE_VU_RUNMEM`)
Every vertex batch with a bbox header in the window (399 distinct, 3841 runs, both vsyncs) belongs to the car: the car body packages (TOC 2474 = LOD0, 2475 = LOD1,
2479 = shared, 2180/2181/2185 carry identical batch headers to 2474/2475/2479, 262..265 also), the wheel/tyre packages 2576..2582 / 2780 / 2829. 396 of 399 batches have a disc
header match; the other 3 (4, 8, 4 vertices, bbox within +-0.17 of the origin) have no TOC match and are never kicked (runs 0x240/vi09 2128 without XGKICK). There is NO room,
dome or terrain batch (all 2857/2858 batch headers absent; no exact bytes of 2857/2858 in unpack.bin or runmem.bin). Note TOC 2857 mesh 0 is a **sky dome**, not a room.

Program variants by (start PC, vi09). vi09 is the flag word the dispatcher at 0x240 tests; start PC 0x110/0x1C0/0x000 are the setup/begin phases, kicks come from the others.
| start PC | vi09 (dec/hex) | GIF prim | what (TOC/mesh seen) |
|---|---|---|---|
| 0x240 -> 0xD88 | 17 / 0x11 | 0x2C | car mesh 12 (TOC 2474/2180), shared 2479 mesh 6 (small part at x -2.09..-1.52); untextured Gouraud |
| 0x240 -> 0x6D0 | 18 / 0x12 | 0x2C | shared 2479 mesh 6 (16 runs), same part, other shading |
| 0x240 -> 0x6D0 | 80 / 0x50 | 0x3C | car mesh 8 (121 vertices, bbox y 0.49..1.09; GUESS window glass), textured |
| 0x110, 0x1188 | 2049 / 0x801 | 0x2C | car mesh 12 (401 vertices, bbox y 0.51..1.14; role GUESS); 262/263 mesh 0 at 0x240 (no kick) |
| 0x110, 0xFD0 | 2064 / 0x810 | 0x2C | wheel mesh 0 (2582 / 2780, the 4 wheels), untextured |
| 0x110, 0xFD0 | 2065 / 0x811 | 0x2C | wheel mesh 0, tyre 2579 sub-meshes, car mesh 0 sub-part (2180/2181) |
| 0x110 | 2067 / 0x813 | 0x6C | car mesh 0 and mesh 15 (539 vertices, bbox x -2.08..-1.66, y 0.73..1.08; GUESS bonnet or front glass), alpha, untextured |
| 0x110 | 2075 / 0x81B | 0x6C | shared 2479 mesh 0 (61 vertices, y 0.019..0.022, a flat quad at ground level, GUESS the shadow), alpha |
| 0x110, 0xFD0 | 2128 / 0x850 | 0x3C | wheel mesh 0 (2582 sub-parts), tyres 2578/2579 (871 vertices), 2576 meshes 56/57; textured |
| 0x1CB8 (+0x240) | 3088 / 0xC10 | 0x2C or 0x6C then 0x27C | lit untextured pass + reflection: wheels (2582/0 and /1), car mesh 0 and mesh 11 (0x2C), mesh 11/13 (0x6C); 262/263 mesh 13 |
| 0x1CB8 (+0x240) | 3152 / 0xC50 | 0x3C then 0x27C | lit textured pass + reflection: car body mesh 0 (2180/2474, 2181/2475) and mesh 14, tyres 2579 |
The reflection pass (prim 0x27C, context 2, alpha blend) always follows its lit packet in the same run (1810 runs of 0x1CB8 plus 0x240 3088/3152). GS side: the 3D draws are
the contiguous range of triangle draws 70..17484 of the vsync, into frame buffer 0 (`fbp=0`, `zbp=140`): 14528 (512x512 PSMT8, body atlas), 8960 (256x256 PSM32, reflection
map, abe), 15744/15808/15648/13504 (128x128 tyre/glass/lamp textures). Draws 0..69 and 17485..17768 are 2D sprites (z clear strips, HOME art, bloom chain in `fbp=280`
draws 48..69 and 7919..7960, final composite of the 3D target as a texture `tbp0=0` 1024x512 PSM32 in 32-wide strips, `alpha=0x40000000a8`, then UI). So the "room" visible
behind the car is NOT 3D here: it is the 2D art drawn into the 3D target before the car (draws 40..47: 2 quads, textures tbp 10688 and 11200 = 512x256 PSMT8 + CLUT) and the bloom
composite. Where the car drawing and the dark HOME gradient overlap in the final frame (frames_garage 11983+ shows only the 2D HOME/GARAGE menu) the 3D layer is blended
under the menu; the 3D car itself is not visible in those frames (not explained: could be the 3D target composite with `fix` alpha, or the car drawn before the viewer is shown).
Prim types seen: 0x2C (Gouraud tristrip, fog), 0x3C (+TME), 0x6C (+ABE), 0x27C (TME, ABE, ctxt 2).

### 7.5 EATAN question (audit, answered)
FACT: the image contains no EATAN/EATANxy/EATANxz instruction. The only EFU ops are `ERLENG P, vf11` (0x3730) + `WAITP` + `MFP` (a lit variant).
The oracle's "eatan=266" counter (ps2_vu1_core.cpp:1677) tests the lower word's low bits without checking the opcode, so FCOR immediates and
`LQ` words with offset bits 0xFC are counted as EATAN: false positives (8 such words in the image: 0x630, 0xCE8, 0x2028, 0x2388, 0x23D8, ...).
The wrong EATAN implementation therefore does not affect GARAGE.

### 7.6 Acceptance: the replay (native/tools/match_vu.py replay, FACT)
A Python VU1 interpreter was run on the trace from the first MSCAL 0 of the window (V 9080) over 5590 runs (about 112 s): every XGKICK packet has
the same length as the oracle's (0 length mismatches), RGBA is identical for all 356 000 vertices, XY and Z agree within 1 unit (1/16 pixel), ST
within 4e-7 relative (the 6.7e-2 entries are tiny values near zero). 681 of 681 state packets (0x1C0) are byte exact; 6566 of 10960 textured packets
are byte exact; the rest differ only in the last bit of float results and in ADC bits of zero-area triangles (all adc_diff entries except 60 at 0x110 are
cross product = 0 in the oracle's own coordinates). So the microcode semantics above reproduce the oracle's GS vertices **given the oracle's own (garbage) matrices**: XY/Z agreement here is on clamped, degenerate values and does NOT validate placement (audit 7/7.1; meaningful subset in 7.8). RGBA and ST agreement is real (those inputs are sane).
Details of the interpreter: in-order, FMAC results truncated toward zero, DIV rounded to nearest, 4-cycle MAC flag latency, no VF stalls modelled
(timing of VF/LQ latency made no difference).

### 7.7 Native prototype (native/tools/match_vu.py proto and objects)
`objects`: of 399 distinct vertex batches in the trace, 334 are disc vertices plus a constant offset, 3 identical, 59 moved by the EE (wheels, class
`transformed`), 3 have no disc header match. Offsets: car body (TOC 2474 LOD0: 182 batches, 2475 LOD1: 130, shared 2479: 6) Y = -0.1756; wheel part 2582 Z = -0.0635.
`proto` (plain float transform of disc vertices + offset with the replay's vf01..vf04): car body mesh 0 of TOC 2474 (690 batches, 5712 checked vertices; degenerate-input agreement, see 7.8) and
2475 (546 batches, 4380 vertices), shared mesh 2479/6 (1651 vertices): max |dXY| = 1 unit (1/16 px), max |dZ| = 1. Remaining: (a) ST is not compared by `proto` (its UV
reader only handles V2-16; ST was verified bit-close by `replay`), (b) meshes with 0 checked vertices are drawn by the 2-pass lit programs whose first packet has
a different vertex count or only ADC vertices in the window, (c) wheel mesh 2582/0: phase 3 result below.

Phase 3 (`proto --start-snap 0 --matrix kick` on vu_garage2, vf01..vf04 captured at each XGKICK inside the replay): car body 2474/0 (460 batches, 3808 vertices) and
2475/0 (406, 3204): max dXY 1, dZ 1; shared 2479/6 (32 batches, 1048 vertices): dXY 15 (plain run-start matrices give 1; see below); **wheel 2582/0 (448 batches, 10880 vertices):
max dXY 0, dZ 0 **on saturated/degenerate output only (7.8: 0 meaningful wheel vertices)**, for every vertex except the 112 hub-axis vertices (x = y = 0, z = -0.0867 + offset), which the VU projects to a fixed screen position
(13240, 17117 in 1/16 px) instead of the plain projection (dXY 5550 if they are included)**. The earlier 5550 was the matrix capture, as suspected. Findings about matrices:
- `RUNSTART vf01..vf04` of the oracle are the register file at run start and equal VU data qw 84..87, but that screen matrix is valid at run start only in about 40 % of the car runs at 0x1CB8 (244 of 604)
  and in none of the 448 wheel runs: the program rebuilds vf01..04 inside the run (bbox cull at 0x2FF8 clobbers vf01..04 and reloads them from qw 84..87; the 0x2E70/0x2F20 pair saves and
  restores vf21..26/vf17..19 in qw 224..236). The usable matrix is the one at the XGKICK / vertex loop, so `--matrix kick` (replay) is the reference. `--runstart --matrix mat` still
  gives dXY <= 1 for car body and 2479/6, and 0 for 2474/12.
- Wheel vertices in the batches: most are disc + (0, 0, -0.0635) (class same+offset); 23 distinct 2582 batches (59 over all wheel packages) are `transformed`: not affine
  (least-squares fit error 0.02..0.04 m): the EE rewrites the vertices per car (tyre radius about +7 % in mesh 0 sub-part 0, z std 0.0025, xy per vertex 0.01..0.03). The EE
  tyre-size code is not decoded; native must either port it or take the per-car tyre parameters from the car record (open).

Room proto (task 3): not possible, there is no room batch in the trace (7.4). The sky dome TOC 2857/2858 mesh 0 (1785 vertices) was never uploaded in V 9120..9121; the
car-only draw range is the entire 3D content of the window.

### 7.8 Meaningful-vertex check and preset triangulation (phase 4; tool `native/tools/garage_phase4.py`, FACT unless marked)
Context: audit 7/7.1 shows the EE-built object matrix (VU qw 41..52) is garbage in the oracle, so the oracle's XY/Z of car vertices are clamped values.
**Meaningful** = not ADC, screen XY inside 0..640 x 0..448 (GS x/16-1728, y/16-1824.5), not at the 0/0xFFFF XY clamp, Z < 16777000.

(1) Oracle comparison of 7.7 (replay, oracle memory, vf01..04 at the XGKICK), drawn (non-ADC) vertices:
| mesh | drawn | on screen | XY clamp | Z saturated | meaningful |
|---|---|---|---|---|---|
| 2474/0 | 7020 | 0 | 4360 | 360 | 0 |
| 2475/0 | 6098 | 0 | 3812 | 344 | 0 |
| 2479/6 | 520 | 0 | 0 | 0 | 0 |
| 2582/0 | 6544 | 0 | 0 | 6544 | 0 |
(other car meshes: 0 meaningful as well.) The earlier "dXY 0..1, dZ 1" agreement therefore holds on a **zero-size meaningful subset**: it shows that the microcode
semantic equals a plain float transform for the given (garbage) matrix, including saturation/clamp, and nothing about where the car stands. For wheels the vf01..04 at the kick
are about 0 (448 of 448 batches), so the agreement is trivially X = 0. No oracle vertex validates placement.

(2) Real microcode on sane inputs: replay of the traced batches with, before every MSCAL, qw 17..24 = camera A view (eye (0,1.65,10), target (0,0.53,0), view-Y down) and the
projection of section 6, qw 41..44 = object, qw 45..52 = clip matrix (object x view x frustum projection; the original's exact scaling is unknown, GUESS); the setup program
0x000 then builds qw 84..87 itself. Object = identity because the traced batch positions already contain the EE offset (-0.1756 Y), which equals garage_preview's
rotY(0) + translate(0,-0.1756,0) on disc data. Compared: XYZ/ST of the microcode's own XGKICK packets against `proto`'s plain float transform with object x view x projection
computed independently, over meaningful vertices (all on screen):
| mesh | drawn | meaningful | distinct XYZ | max dXY (1/16 px) | max dZ | max ST rel. err |
|---|---|---|---|---|---|---|
| 2474/0 | 7084 | 6716 | 1012 | 1 | 1 | 1.5e-7 |
| 2475/0 | 5960 | 5656 | 748 | 1 | 1 | 1.5e-7 |
| 2479/6 | 520 | 520 | 78 | 0 | 0 | 0 |
| 2474/8, 11, 13, 14, 15 and 2475/11, 13, 14, 15 | 224..1128 each | all | 41..193 | <= 1 | <= 1 | <= 1.6e-7 |
Result: on sane inputs the real microcode equals the plain float model within 1 unit XY, 1 unit Z, ST 1.6e-7 (the claim native may rely on). The non-meaningful vertices (368 in
2474/0, 304 in 2475/0, and mesh 2474/12 entirely) come from batches whose vf01..04 at the kick are about 0 (28 + 24 + 4 batches): those runs do not reload the matrix (vf
persist from a previous run, stale); the same effect exists in the oracle and native must not copy it.
Wheels (2582/0; also mode B with translate(1.4, 0.21, 0.8) as a one-corner guess): not testable this way. In all 448 wheel batches vf01..04 stay about 0 even with sane qw 17..52
and the setup program run, so the wheel draws take their transform from a source I did not locate (probably a separate EE upload, also broken in the oracle). 0 meaningful vertices.
Run: `python -I native/tools/garage_phase4.py orig|A|B` (needs the traces and `build/garage_scratch/vu1.bin`; writes nothing).

## 8. 2D overlay
Menu kit via ui_engine.md (same UI engine as HOME): instances of section 2, 9 items, shared state machine FUN_0020B820.
While the 3D layer loads, GUESS: only instances 0x123/0x124 are shown until FUN_00366D10 reports ready.

## 9. Native port notes
1. Implement the 2D menu first (reuse HOME code); 3D can be a placeholder.
2. 3D: do not emulate VIF/VU1. Decode packages once (FORMATS 10), build vertex/index buffers, transform in an HLSL vertex shader with the matrices of
   section 6/7.2 (object x view x projection, row-vector convention in the original), STQ perspective texturing, colour = vertex colour x material,
   Lambert with 3 lights + ambient on lit programs, reflection pass 0x27C second. Details: `native/docs/DESIGN.md section 19`.
3. Strip to list with the ADC rule of 7.3 (strip-start flag, clip history, backface) or simply draw triangle strips with the GPU culling.
4. Car id -> TOC ids via section 4 (kaido_model.car_toc_ids / car_model_id). Apply the EE offsets (car Y -0.1756) as part of the model matrix.
5. Acceptance in stages: `match_vu.py objects` (object space), `proto` (screen XY/Z/ST per mesh), then masked PSNR (audit section 3).
6. Milestone order: car body flat -> textures -> wheels -> lighting/reflection -> turntable spin -> 2D backdrop/bloom composite (the room is 2D art here, see 7.4) (DESIGN.md section 19 section 7).

## 10. Open questions and trace requests
- Room/dome: absent from V 9078..9083 and V 9120..9121; the visible backdrop is 2D art (7.4). If a 3D dome or room exists it must be in another GARAGE state (after choosing the
  car icon in the menu, or at a later V); request: GS draw census (`PS2X_TRACE_GS`, no VU trace) per vsync while the user moves through GARAGE, looking for a new texture base or a new run of
  prim-4 draws, then a VU trace of that window. Also unexplained: why the 3D car is not visible in frames_garage 11983+ (same GS state as vsync 9120).
- Origin of the Y offset -0.1756 (car) and Z -0.0635 (wheel part) and of the tyre vertex rewrite (`transformed` class): EE code; request a DMA source map (audit hook 4.8).
- Hub-axis wheel vertex (x = y = 0): fixed oracle output (13240, 17117); cause not found (program variant or clipper path).
- 3 batches (4, 8, 4 vertices near the origin) with no disc header match and no kick: source unknown.
- Exact meaning of the vi09 bits: table 7.4 gives the observed program per value; bit-by-bit decoding is not done.
- Sub-part header GS registers (TEX0/ALPHA/ZBUF) and the A+D packet at qw 64: decode from the trace XGKICK 160-byte packets (not done).
- Turntable speed and the car selection of the `0x3CAB60` block.
- What GARAGE shows while loading (still GUESS: 0x123/0x124 overlay only).
- TOC ids 18, 19, 20, 21, 35: 19/20/21/35 are not 0IVX model packages (not decodable by kaido_model.py); 18 is a 7-mesh model with no match in the window; 2576..2582 wheel/tyre; 2829 = same data as 2582/2780.

## 11. Menu logic (static, 2026-12-06)

Status: STATIC only (Ghidra 12.1.4 on a private copy of the project, `C:\Users\kuzit\tools\ghidra-ee\projects_gmenu`; nothing was run). FACT = read from code (function addresses given), GUESS = inferred.
Sources (not committed): `build/native_ref/re/garage_menu/` (`garage_ctor_g1.c` = FUN_00273FF0, `garage_update_g2.c` = vtable functions + FUN_002735F0, `garage_redraw_cancel_ok_g3.c` = FUN_00273790 / 273370 / 273470, `d1.c`, dumps `k1..k5.log`; further decompiles in `build/native_ref/re/garage/g4..g8.c` (3D layer) and `home_cur/w*.c` (framework)).
Save probe (read-only, `build/native_ref/save_snapshot/mc0`): `sys+0xCDC = 0xF`, `sys+0xD14 = 1`, `sys+0x387C = -1`, `sys+0xCD4 = 7`.
`mgr` = `*(0x4FEB98)`, `scr` = screen object, `menu = scr + 4` (menu fields: +0x0C state, +0x1C in-anim busy, +0x20 out-anim/redraw busy, +0x28 target, +0x2C requested state), `P = *(0x4FEBB8)`, `sys = FUN_00313B20(0)`.

### 11.1 Vtable and handlers (Q1, FACT: dump of 0x3E2440)
GARAGE screen vtable **0x3E2440** (base class 0x3E1F50 for the default slots):
| slot | function | role |
|---|---|---|
| +0x08 | FUN_00273F70 | dtor |
| +0x0C | FUN_0020EEA0 | (default) |
| +0x10 | FUN_00273EC0 | build: creates the 31 UI instances of the resource list 0x3C5350 into `scr+0xD0..` (count `scr+0x1E8`) |
| +0x14 | FUN_0020C030 | leave hook = default no-op (GARAGE does nothing when it is left) |
| +0x18 | FUN_00273E80 | instance count rewind |
| +0x1C | **FUN_002735F0** | per-vsync update: `FUN_0020B820(menu)`, pad -> cursor widget, cues, CANCEL / OK dispatch |
| +0x20 | FUN_00273E30 | redraw dispatcher: `if (menu state == 0) FUN_00273790(scr)` |
| +0x24 | FUN_00273C70 | state-enter hook (starts the entry sequences, 3D car load) |
| +0x28 | FUN_0020C080 | default no-op |
| +0x2C | FUN_00273BC0 | poll: `FUN_00222720(inst 0x124, slot 0)` = entry animation still running (state 0 only) |
| +0x30 | FUN_00273AC0 | draw/out-anim hook: if target in {0x2C, 0x19, 0x05}: step slot 1 of inst 0x124 (`FUN_00222720(inst, 1)`); always `FUN_00220CE0(highlight, 0)` (hide highlight) |
| +0x34 | FUN_0020C060 | default |
The screen has ONE menu state (0): nothing in GARAGE requests another state (`FUN_0020C0C0` is only called with the current state / the history state, which is 0). So all GARAGE logic is "state 0".
Cursor widget: `FUN_00217D30` = **the same icon-row widget as HOME, vtable 0x3E1030**, `{mask by value (+0xC), pointer to the cursor byte (+0x10)}`: +0x0C UP = FUN_0023D7C0 (no-op), +0x10 DOWN = FUN_0023D7A0 (no-op), **+0x14 LEFT = FUN_00217AF0 (step -1)**, **+0x18 RIGHT = FUN_00217BF0 (step +1)**, +0x1C OK / +0x20 CANCEL = no-op widget slots (OK / CANCEL are handled in FUN_002735F0). Stepping = `FUN_001ED560(mask, cur, step)` (same as home.md 10.3: repeat `cur += step`, 0 -> 31 and 31 -> 0 wrap, until bit `cur` of the mask is set; result byte 0 moved, 1 moved with wrap, 2 blocked). Widget list `scr+0x38` has ONE page (`FUN_0023D240(list, 1)`).

### 11.2 The 9 items, mask, cursor behaviour (Q2, Q8, FACT)
Cursor byte `scr+0xC1`, enable mask `scr+0x1EC` (= `puVar[0x7B]`), set by the constructor:
```
mask = 0x1FF;                                   // 9 items
if (popcount(sys[0xCDC] & 0xF) == 0) mask &= ~0x100;   // item 8 (DOLL) disabled; condition = u32 at sys+0xCDC bits 0..3 all clear
FUN_00244880(&widget, &scr->cursor, mask);      // snaps the initial cursor to the next set bit (step 0, wraps 31 -> 0)
```
Oracle save: `sys+0xCDC = 0xF` -> mask 0x1FF, all 9 items enabled. (Meaning of the 4 flag bits not identified; GUESS: "doll acquired" flags.)
| idx | item | label msg (0x3D9F20[idx] = 983 + idx) | help msg (`0xB0B + idx` = 2827 + idx) | OK -> `FUN_0020B7D0(menu, target, a2)` | fade-out |
|---|---|---|---|---|---|
| 0 | PLAYER'S CAR | 983 (0x3D7) | 2827 (0xB0B) | **0x19**, a2 = 0 | none (exit animation, 11.5) |
| 1 | TUNE UP | 984 (0x3D8) | 2828 | **0x2C**, a2 = 0 | none |
| 2 | CONNECTION NET | 985 (0x3D9) | 2829 | **0x03**, a2 = 1 | 40 frames |
| 3 | STATE PLAYER | 986 (0x3DA) | 2830 | **0x29**, a2 = 1 | 40 frames |
| 4 | RIVAL INFO | 987 (0x3DB) | 2831 | **0x24**, a2 = 1 | 40 frames |
| 5 | SPONSOR INFO | 988 (0x3DC) | 2832 | **0x28**, a2 = 1 | 40 frames |
| 6 | PRIZE INFO | 989 (0x3DD) | 2833 | **0x1B**, a2 = 1 | 40 frames |
| 7 | COURSE INFO | 990 (0x3DE) | 2834 | **0x04**, a2 = 1 | 40 frames |
| 8 | DOLL | 991 (0x3DF) | 2835 | **0x05**, a2 = 0 | none |
(Item names from section 0; the label and help message ids are the code values; names were not re-decoded here.) `FUN_0020B7D0(menu, t, a2)`: `mgr+0x60 = (mgr+0x58 == 1)`, `menu+0x28 = t`, `if (a2 == 1) mgr+0x4C = 0x28`.
Movement (FACT by the vtable, same code as HOME 10.3):
- RIGHT: cursor -> next set bit, **wraps 8 -> 0** (7 -> 0 when DOLL is disabled). LEFT: previous set bit, **wraps 0 -> 8** (0 -> 7 when disabled). Result byte 1 on a wrap. No item is skipped when the mask is 0x1FF; a disabled DOLL is skipped both ways. A move is "blocked" (result 2) only for a single-bit mask: never.
- **UP and DOWN do nothing** (no cursor change, no cue, no redraw difference): the menu is ONE row of 9 items. FACT: both slots are the no-op widget methods.
- Unlike HOME, GARAGE does not re-snap a cursor that sits on a cleared bit every frame (only the ctor does, `FUN_00244880`); the mask never changes after the ctor.
- Initial cursor (**Q8: remembered by origin, not always 0**): ctor reads `mgr+0x20` (the previous screen id) -> `scr+0xC1`:
  | prev screen | 0x19 | 0x2C | 0x03 | 0x29 | 0x24 | 0x28 | 0x1B | 0x04 | 0x05 | anything else (HOME 0x0D, 0x0C, ...) |
  |---|---|---|---|---|---|---|---|---|---|---|
  | cursor | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | **0** |
  i.e. returning from item k's target puts the cursor back on item k (inverse of the OK table). From HOME the cursor is 0 (PLAYER'S CAR). If the previous screen was 0x05 and DOLL is disabled the cursor snaps 8 -> 0.
- `scr+0x1F0` (apply-camera enable, 11.9) = 1 for prev in {0x04, 0x1B, 0x28, 0x24, 0x03} and for "anything else" (incl. HOME); 0 for prev in {0x05, 0x29, 0x2C, 0x19}. From HOME: 1.

### 11.3 Per-vsync update FUN_002735F0 (FACT)
```
FUN_0020B820(menu);                                   // framework: sets P[0] (input enable), fade / animation gating
cmd = (P[5] & P[1]) == 0 ? 0x100000 : (P[1] == 0x80000 ? 0x80000 : (P[0] == 1 ? P[1] : 0x100000));
res = FUN_0023CC30(widgets, cmd)  -> scr+0xC4 flag, scr+0xCC result byte   // dispatch table 0x3C68A8: 1 UP 2 DOWN 4 LEFT 8 RIGHT 0x10 OK 0x20 CANCEL
if (flag != 0) { result 2 -> cue(4); result 1 -> cue(3); result 0 -> cue(3); }    // move cue n = 3 (cue id 7), wrap too
if (cmd == 0x20) cue(2);  else if (cmd == 0x10) cue(0);                            // cue ids 6 / 5 (home.md 10.5)
if (cmd == 0x20) FUN_00273370(scr) /*CANCEL*/;  else if (cmd == 0x10) FUN_00273470(scr) /*OK*/;
```
Cue helper `FUN_0020CFD0(n)`: 0 -> cue 5, 2 -> cue 6, 3 -> cue 7, 4 -> cue 8 (home.md 10.5). Cue ids are the only sound facts: GARAGE plays **n = 3 for every cursor move (including the wrap)**, n = 0 on OK, n = 2 on CANCEL (also when the press is ignored by the state: the cue is played before the handler), no cue for UP / DOWN or when input is locked.

### 11.4 Input lock and timing (Q3, FACT by code; the exact frame is a rule-based GUESS, no GARAGE input trace exists)
`FUN_0020B820` writes `P[0] = 1` each call and clears it when `menu+0x1C == 1` (in-animation), `menu+0x20 == 1`, `mgr+0x48 != 0` (fade-in) or `mgr+0x4C != 0` (fade-out); additionally for 3D kind 2 it clears `P[0]` when `mgr+0x8C != 2` (3D layer not running; the layer is already running when coming from HOME, kind 2 -> kind 2, so no wait).
- Menu ctor `FUN_0020C100` sets `menu+0x1C = 1`. The state-enter hook FUN_00273C70 (first update) starts sequence 386 (0x182) on slot 0 and 387 (0x183) on slot 1 of instance 0x124 (`FUN_00222850(inst, slot, seq, 0)`), and the poll FUN_00273BC0 steps slot 0 once per update until the sequence is over.
- **Sequence 386 (entry animation) has length 35** (TOC 19297 motion bank). By the established rule (home.md 8.x: HOME seq 55 of 60 frames -> unlock at enter + 61; select seq 1 of 60 -> C + 61/62) **label + highlight blink appear at U = state-enter + 35 and input is accepted from U + 1 = state-enter + 36** (GUESS, calibrated on HOME: 60-frame seq 55, unlock at enter + 61). Reason (FACT by code order): `FUN_0020B820` computes `P[0]` from the OLD `menu+0x1C` and only afterwards runs the +0x2C poll that clears it; the redraw (which starts the blink and writes the label) runs after the update in the same vsync and already sees the cleared flag. So the first vsync U where the poll returns 0 has visuals but `P[0] = 0`. In the `garage_a1` trace the state-enter (221590 from 0x273DE4) ran at V 11933 (= V0 + 53), so the predicted visuals are at V 11968 (V0 + 88) and the predicted first accepted press is at **V 11969 = V0 + 89** (also requires the 20-frame fade-in `mgr+0x48 = 0x14` armed at V0 + 39 to be over: it is). Request: PS2X_TRACE_WATCH `0xCDD5D0` (P[0]) to confirm.
- **No lock after a cursor move** (nothing in the move path writes `P[0]` or a busy flag): any number of moves per vsync sequence is accepted, no animation to wait for (GARAGE has no art cross-fade).
- OK / CANCEL arm the fade-out (`mgr+0x4C = 0x28`) or the out-animation and then `P[0] = 0` from the next update on, so a second press is dead.

### 11.5 What one move starts (Q4, FACT: FUN_00273790, called every vsync in state 0)
All of it is done in the SAME vsync as the press (the redraw runs after the update); there is no transition on the text.
```
FUN_00273790(scr):   // n = scr->cursor (0xC1)
  if (FUN_0020B750(menu)==0 && FUN_0020B730(menu)==0)          // no fade-in, no in-anim, no fade-out/out-anim
      FUN_00220E50(inst0x124+0x4C, n, 4);                      // highlight: hide old child, show child n, blink slot restarted with counter 0 and STEPPED in the same call -> alpha 1.0 at the move vsync, period 31 (home.md 10.4 item 3)
  if (FUN_0020B6D0(menu) /*idle*/ || (FUN_0020B730(menu) && target not in {0x2C,0x19,0x05}))
      FUN_002221F0(inst0x124, 0x1D, 0x3D7 + n);                // label text = message 983 + n (every vsync)
  FUN_002217C0(inst0x124, 0x20, scr->mask);                    // item greying: children of group 0x20: bit set -> alpha 1.0, bit clear -> 0.3 (every vsync)
  FUN_002224D0(inst0x123, -1, 0); FUN_002224D0(inst0x124, -1, 0);   // clear a text-clip / palette binding
  // ---- 3D layer messages (11.9) ----
  FUN_0020F230(1, car_record); FUN_0020F230(2, sys[0xD14]!=0); FUN_0020F230(3,0); FUN_0020F230(4,0); FUN_0020F230(9..0xF, 0);
  if (scr->flag1F0 && FUN_0020F020()) FUN_0020F230(5, 1);
  FUN_0020F0E0();                                               // 3D draw hook (turntable step, 11.9)
  FUN_00222AF0(buf,0,0x30e); FUN_00227760(0xB0B + n);          // help bar text = message 2827 + n (every vsync)
  FUN_00227C50();                                               // common header (day / money panel, as HOME)
```
- Blink restart per move: FACT (same call as HOME). Blink only runs once the in-animation is over, so the highlight first appears at c = 35 (one vsync before input is accepted); before that the highlight children are hidden (`FUN_00221590` hides all children of the object-id-0x21 list at enter; the child count is not read, probably 9). Highlight sprite geometry: instance 0x124 (TOC 19501) groups: group 2 = 9 highlight frames (592x80), group 3 = 9 item icons (576x64, motion objects 20..28), group 1 = 9 parts 568x56 (labels), group 0 = 2 parts 304x32 (title): the role mapping of these TOC groups is a GUESS from sizes and from the motion-object ids; `FUN_00220E50` selects child n.
- Label (`0x3D7 + n`) is only written while the menu is idle: **not during the 35-frame entry animation** (`menu+0x1C == 1`); help text is written from the first redraw on.
- **Nothing 3D or art is item-dependent**: no cursor-derived argument reaches the 3D layer (FACT: the call list above has constant arguments except the car record and the day flag). No art cross-fade (that is HOME only).
- Entry animation seq 386 (35 frames; data for the port, `MotionBank.seq(386)`): items 0..8 are objects 20..28; item i scales (props 12 and 13) 0 -> 1 smoothstep from t_i to t_i + 10 with t = [0, 2, 4, 8, 10, 12, 14, 16, 18], prop 23 goes 0 -> 7 from t_i + 10 to t_i + 17 (obj 20: 10..17, 21: 12..19, 22: 14..21, 23: 18..25, 24: 20..27, 25: 22..29, 26: 24..31, 27: 26..33, 28: 28..35); obj 30 alpha 0 -> 0.6 (0..20), obj 31 alpha 0 -> 1 (0..20), obj 32 alpha 0 (0..28) -> 1 (35). Exit animation seq 387 (length 17, slot 1, played only for targets 0x2C / 0x19 / 0x05): scale holds 1 until 7 then -> 0 at 17, prop 23: 7 -> 0 over 0..7 (all 9 objects together).

### 11.6 CANCEL (Q5, FACT: FUN_00273370; disassembly at 0x273370..0x27346F)
```
cue(2)                                        // before the handler (11.3)
if (history_depth(scr+0xBC) != 0) pop {state, 0} else {state = menu.state (0), 0};   // depth is > 0 only after an OK that did not leave
if (menu.state == 0) {                        // always true in GARAGE
    if (sys[0xD14] == 1) FUN_0020B7D0(menu, 0x0D, a2 = 1);     // a2 = 1 is the constant `li a2,1` at 0x2733E0 -> 40-frame fade-out
    else if (sys[0xD14] == 0) FUN_0020B7D0(menu, 0x0C, a2 = 1);
}
FUN_0020C0C0(menu, state, 0); FUN_0023D070(widgets, state);
```
- **Target = HOME 0x0D** when `sys+0xD14 == 1` (oracle save: 1), the day screen 0x0C when 0. Works from ANY item (the cursor is irrelevant), needs only `P[0] == 1` (after the 11.4 unlock). **40-frame fade-out** (A(k) = floor(128 k / 40), as home.md 10.7). `sys+0xD14` is not written by GARAGE.
- 3D layer: target 0x0D maps (`FUN_0020F690`, kind table in g4.c) to kind 2, the same as 0x0A, so **the layer is NOT torn down or rebuilt** (kind unchanged, state stays 2). Target 0x0A itself also selects kind 2 and sets BGM request `mgr+0xAC = 0x19` (shared with 0x19, 0x2C, 0x10); 0x0D sets `mgr+0xAC = -1`. No message is sent to the 3D layer on CANCEL.
- **HOME rebuilt: cursor = 0 (GARAGE) regardless of the GARAGE item**: HOME's constructor picks the cursor from `mgr+0x20` = previous screen = 0x0A -> `scr+0xCD/0xCE = 0` (home.md 4.2 table, row 0x0A -> 0). FACT by code (not traced in a CANCEL run). **So a script that presses OK on HOME after the HOME unlock (enter + 61) after a GARAGE CANCEL always selects GARAGE again** (item 0, target 0x0A), provided HOME comes up in state 0 without a popup (home.md 8.x: true for this save on the select -> HOME path; GARAGE changes no save field, so GUESS-consistent), the HOME mask `0xF7` bit 0 (always) and `sys+0xD14 == 1` (else the target is 0x0C, a different screen with its own flow: avoid). Teardown + load + constructor time N after the fade-out is not measured for 0x0A -> 0x0D (HOME from select: 9 vsync; to 0x0A: 12): GUESS 9..12.

### 11.7 OK per item (Q6, FACT: FUN_00273470)
```
if (menu.state == 0) switch (cursor) { 0: B7D0(menu,0x19,0) 1: B7D0(menu,0x2C,0) 2: B7D0(menu,0x03,1) 3: B7D0(menu,0x29,1) 4: B7D0(menu,0x24,1) 5: B7D0(menu,0x28,1) 6: B7D0(menu,0x1B,1) 7: B7D0(menu,0x04,1) 8: B7D0(menu,0x05,0) }
FUN_0020C0C0(menu, state, 0); FUN_0023D070(widgets, state); history[depth++] = {state, 0};   // state stays 0
```
- **GARAGE itself writes NO save data on any item** and opens no sub-dialog: the only writes are the menu target word, `mgr+0x4C` (fade), `mgr+0x60`, the local history stack and the cue. No item changes the menu state (no YES/NO popup in GARAGE). There is no leave hook (+0x14 = FUN_0020C030, disassembled: `jr ra`) and the destructor FUN_00273F70 only calls FUN_0020C0F0 (`jr ra`, disassembled) and frees the object: no save writes. The other default slots (+0x0C FUN_0020EEA0, +0x28 FUN_0020C080, +0x34 FUN_0020C060, +0x38 FUN_0023EDF0) are `jr ra` stubs too. What the target screens (0x19, 0x2C, 0x03, 0x29, 0x24, 0x28, 0x1B, 0x04, 0x05) do on their own (e.g. TUNE UP 0x2C, DOLL 0x05, CONNECTION NET 0x03) is NOT analysed here: do not press OK in a script on items 0..8 without a separate check of the target (item 0 PLAYER'S CAR 0x19 is the likeliest harmless view, GUESS).
- a2 = 0 items (0, 1, 8) have no 40-frame black fade: the screen plays the exit animation (seq 387, length 17, slot 1 of inst 0x124, stepped by FUN_00273AC0 for targets 0x2C / 0x19 / 0x05 only) while the highlight is hidden, then switches (menu busy flag `menu+0x20` clears when the slot ends; GUESS for the exact switch frame). The label stops updating once the out-animation starts (11.5 condition).

### 11.8 State variables and state machine (Q7)
Screen object (FACT, ctor FUN_00273FF0): `+0x00` vtable 0x3E2440; `+0x04..` menu (`+0x10` state, `+0x20` in-anim busy = 1 at ctor, `+0x24` out-anim/redraw busy, `+0x2C` target, `+0x30` requested state); `+0x38` widget list (1 page); `+0x3C + 8k` history entries {state, 0}, `+0xBC` history depth; `+0xC0` byte 0; **`+0xC1` cursor byte (0..8)**; `+0xC4 / +0xC8 / +0xCC` widget result {flag, pad, result byte}; `+0xD0 + 4i` instance pointers (`+0x1E8` count; ids 0x123 and 0x124 found by search); **`+0x1EC` enable mask (0x1FF / 0xFF)**; `+0x1F0` apply-camera flag (11.2).
States: only 0. Timeline (c = vsyncs since the state-enter hook E, trace E = V 11933):
| c | event |
|---|---|
| E | `FUN_00273C70`: if prev screen in {0x0C, 0x0D}: `FUN_0020F230(0, car_record)` (load room + car); entry seq 386 (slot 0) and 387 (slot 1) started on inst 0x124; group-0x21 highlight list initialised with the cursor, all children of the highlight list hidden (object id 0x21 of the instance; child count from `FUN_002016F0`, probably 9) |
| E .. E+34 | poll steps seq 386 once per update (c = 0..); `P[0] = 0`; label not written, highlight hidden; help text and the 3D messages run every vsync; fade-in `mgr+0x48` (20 frames, 1 per vsync, home.md 10.7: measured ramp F 11923..11942) |
| E+35 (= U) | last poll step (c = 35) returns 0: in-anim flag clears; the redraw of this vsync writes label `983 + n`, shows the highlight and starts the blink (alpha 1.0, period 31); `P[0]` is still 0 |
| E+36 | **input accepted** (`P[0] = 1`) |
| later | LEFT / RIGHT move (11.2, 11.5); CANCEL (11.6) or OK (11.7) -> fade-out 40 (or exit anim 17) -> `mgr+0x1C` target switch 40 vsync after the press |
- Fade-in length on entry: **20 frames** (`mgr+0x48 = 0x14` is armed when the previous screen's fade-out counter reaches 0; decrement site not located in the decompiles, measured by frames in home.md 10.7).
- Initial cursor: 11.2.

### 11.9 The 3D layer while in GARAGE (Q9)
3D layer = manager object at `mgr+0x88` (kind 2, vtable 0x3E31B0, 0xA40 bytes; see section 1). Message entry `FUN_0020F230(cmd, arg)` = `(*(vtable + 8))(obj, cmd, arg)` only if `mgr+0x8C == 2` (running). Handler FUN_00366520 jump table 0x3DEEC0 (disassembly in `garage/s1.s`, `s3.s`), **cmd table (FACT)**:
| cmd | effect |
|---|---|
| 0 / 1 | `FUN_00365CA0(obj, car_record 0xD8 bytes, a2 = (cmd == 0))`: 0 = load (full), 1 = update: reload only if the description differs from the loaded one. Car record = `sys+0x3880` when `sys+0x387C == -1`, else the record `sys+0xE48 + 0xD8 * idx` found through the garage list chain (`sys+0x387C` = list position, `sys+0xE40` = list head; same chain as section 4). A changed car sets `s1`, which also zeroes the turntable angle (below) |
| 2 | environment: `obj+0x74` = table 0x3CAAC0 `[arg]` = (env id arg+1, 0.5, 1.0 -> `obj+0xC0 / +0xC4`); arg 0 = day (env 1, TOC 2857), arg 1 = night (env 2, TOC 2858). GARAGE sends `arg = (sys[0xD14] != 0)` every vsync; a change sets `s1` (room reload). Oracle save D14 = 1 -> night (TOC 2858: matches the trace) |
| 3 | `obj+0x6C` = camera preset index (0 = A at 0x3CAB00, 1 = B at 0x3CAB30) |
| 4 | `obj+0x70` = turntable/camera row index (row = 0x3CAB60 + 0x20 * idx) |
| 5 | apply camera: preset `obj+0x6C` (eye/target/fov, sections 6 / 7) and row `obj+0x70` via `FUN_003674B0` (`obj+0x54 = row[3]`, `obj+0x58 = row[7]`, `obj+0x40/0x44/0x50 = row[4..6]`); sets s0, which **zeroes the turntable angle** (`obj+0x9AC = 0`) |
| 6, 7, 9..0xF | clear/set bits 0, 1, 2..8 of `obj+0x64` (arg 0 = clear); GARAGE sends arg 0 for 9..0xF (clears bits 2..8) every vsync |
| 8 | manual camera nudge (+-1.2 degree = 0.020944 rad steps on `obj+0x40/0x44` (the code uses `a0 = obj+0x20` and `0x20(a0)/0x24(a0)`), clamp 0..pi/8): **not sent by GARAGE** |
Rows 1 and 2 (0x3CAB80 / 0x3CABA0) have `row[3] = 0`: they do NOT spin; their +-pi/2 are fixed angles in `row[1]` / `row[5]` used by other screens (this corrects the section 6 guess about the 0x3CAB60 block: the spin speed is `row[3]` of row 0 = 2.0).
**GARAGE sends: cmd 3 = 0 and cmd 4 = 0 every vsync, never 8, never a preset B.** Therefore (FACT): camera preset **A** (0x3CAB00: eye (0, 1.65, 10), target (0, 0.53, 0), 33 degrees), turntable row 0 (0x3CAB60: `row[3] = 2.0`, others 0, `row[7] = 1.0`); **no camera move between A and B in GARAGE** (B is for other screens), nothing item-dependent. Cmd 5 is sent once when the layer becomes ready again after a load: `FUN_0020F020`: if `mgr+0x90 == 0` and the layer is not ready -> `mgr+0x90 = 1`; if `mgr+0x90 == 1` and ready -> `mgr+0x90 = 0`, returns `mgr+0x18 != 0x31`; only when `scr+0x1F0 != 0` (from HOME: yes). Ready = room and car resources loaded (`FUN_00366D10(obj, 2)`). So after the car/room load completes the angle is reset to 0 once.
**Turntable (FACT: FUN_003658D0, called once per 3D update FUN_00366960 = vtable +0x24, reached from `FUN_0020F0E0` -> `FUN_003675C0`, which GARAGE's redraw calls once per vsync):**
```
if (obj[0x54] != 0) {                       // 2.0 from row 0
    angle = obj_car[0x8DC /*obj+0x9AC*/] - obj[0x54] * 0.017453292 * 0.25;   // -0.0087266 rad = -0.5 degree per call
    if (angle < -pi) angle += 2*pi;
    store; rotate the car matrix by angle (FUN_00141870(angle, m, m), Y axis: GUESS)
}
```
= 720 calls per revolution (12 s at one call per vsync), rotation in the NEGATIVE angle direction, speed constant (constant 2.0 = `0x3CAB60 + 12`), independent of the cursor. Initial angle 0 (the 0x9E0 byte state is cleared by FUN_00367000; reset to 0 by any `s1` / cmd 5). One 3D update per GARAGE redraw is FACT by code: the only callers of `FUN_0020F0E0` reachable here are GARAGE's FUN_00273790 (once) and the helper FUN_0020EEC0 (cmd 0/1 car-model switch helper used by other screens, not by GARAGE); the manager's own per-frame hook calls only `FUN_00367550` (cleanup, vtable +0x20), not the draw. So the step is 0.5 degree per vsync assuming one update per vsync (HOME doc 10.1); a trace of `obj+0x9AC` (= layer + 0xD0 + 0x8DC) over 10 vsync would confirm.
BGM: target 0x0A requests `mgr+0xAC = 0x19` (`FUN_0020AD10(mgr+0x94, 1)`; meaning of 0x19 not identified).

### 11.10 Summary for the native port
```
ctor(prev): cursor = MAP[prev] (11.2, HOME -> 0); mask = 0x1FF minus bit 8 if (sys[0xCDC] & 0xF) == 0; E = state-enter vsync
c = vsync - E:  c < 36: locked; c == 35: label 983 + cursor, highlight shown + blink (alpha 1.0); c >= 36: input accepted; help 2827 + cursor from c = 0
input (c >= 36, no fade-out): LEFT/RIGHT step with wrap over mask (cue 3, label/help = new item, blink reset); UP/DOWN nothing; OK -> 11.7 (cue 0); CANCEL -> HOME 0x0D (D14 == 1) with 40-frame fade (cue 2), from any item
HOME after CANCEL: cursor 0 = GARAGE; OK there re-enters GARAGE (cursor 0 again)
3D: preset A, spin 0.5 deg/update (angle -= 0.0087266, wrap at -pi), restart at 0 when the car / room finishes loading; night room if D14 != 0
```
### 11.11 Open points / trace requests
- Exact unlock frame (visuals E + 35, input E + 36 by the HOME calibration) and highlight / label first-draw frame: a GARAGE run with `PS2X_TRACE_WATCH` on `0xCDD5D0` (P[0]) and `PS2X_TRACE_CALLS=220E50,2221F0,20F230` for V 11930..11975.
- Turntable angle word (layer + 0x9AC) over time and its reset on cmd 5 (confirmation only).
- Exit animation / switch frame of items 0, 1, 8 (a2 = 0), and the targets' own saves (not analysed, see 11.7). CANCEL timing N (0x0A -> 0x0D teardown + load).
- Meaning of `sys+0xCDC` bits 0..3; `FUN_00222AF0(buf, 0, 0x30e)` (text builder, message 0x30E) and `FUN_00227C50` (header: day / money panel) were not read in detail.
