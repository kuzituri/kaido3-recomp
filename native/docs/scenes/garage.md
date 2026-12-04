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
