# Race start of the TEST RUN (screen 0x34) - static study

Scope: how KAIDO3 loads and draws the TEST COURSE after TEST RUN screen 0x2A (see tune_up.md sections 5, 6, 9). Goal: a native
"static start view" (course, player car at the start, HUD). Driving is out of scope.
Method: Ghidra (project copy `projects_race`), decompiles in `build/native_ref/re/race/*.log`, data read from `game/` with
`build/native_ref/re/race/ent.py`. No oracle run was made (existing oracle logs have no BUILD.DAT read trace for the race:
`tuneup_run2.err`, `course_explore*.err` contain no FILETRACE lines; only `garage_a1.err` and `home2.err` do).
FACT = address / data read from the ELF or from BUILD.DAT. GUESS = inferred.

**Headline: the course geometry package of the TEST COURSE was NOT found statically.** Everything the race loader
(FUN_00136db0) reads for kind 0x13 / 0x14 is small data; the visible circuit (stands, mountains, road) must come from a
different loader. Section 7 gives the cheapest way to settle it (one oracle read trace).

## 1. Race descriptor and what it selects (FACT)
Race work area: `*(0x4C9188) + DAT_003B1E84 * 0xFB0` (slot 0 in a test run). FUN_0034D250 (called from 0x2A) writes:

| race+ | value | source |
|---|---|---|
| 0x04 | course id `c` | FUN_0022A0C0(scr+0x1F8): scr 0x13 -> 7, 0x14 -> 8 (other codes 1..0x13 for the normal courses) |
| 0x05 | direction / reverse flag | scr+0x1FA (forced 1 when scr+0x1F8 == 0x14) |
| 0x06 | test-course variant | FUN_0034ED00(scr+0x1FB): tile 0..5 -> 0,3,1,2,4,5 |
| 0x07 | scr+0x1F9 | flag (weather / time, GUESS) |
| 0x08 / 0x0A | start-position pair | (9,0) / (0,9) / (1,0) / (0,1) from FUN_0022A2B0(c) and scr+0x1FA |
| 0x0C | 0x3FF if scr+0x1F8 == 0x13, else 0 | |
| 0xD80 | car count; cars at +0x20 + n*0x6B0 | FUN_002531D0 copies the car record from scr+0x240 |
| 0xED0 | 0xD8-byte "race condition" block (FUN_001B0D70 defaults: +1 = 6, +0x15 = 4, +0x18 = 1) | FUN_00253020 copies it |
| 0xED0 | type byte: **9 when FUN_0022A340(c) says test-course kind (c = 7 or 8), else 2** | |

FUN_00229FE0 maps the course id to a "kind": c 7 -> 0x13, c 8 -> 0x14. FUN_0022A340 = kind in {0x13, 0x14}; FUN_0022A2B0 returns 2 for those kinds
(1 for kinds 0x0B..0x12, else 0). Race state: DAT_003B1E94 = 1 set by FUN_0034D250; FUN_001B0870 sets DAT_003B1E80 = 1 (race requested). Frame task table at
0x3B2000 (24-byte entries {prio, 0, 0, -1, fn, 0}): prio 0xC -> FUN_001B2C00 (state 3 = racing update), 0xE -> FUN_001B2570, 0xB -> FUN_001B3780,
9 -> FUN_001B3D00, 6 -> FUN_001B3E40 (reads the course table 0x3B0A98).

## 2. Race init: FUN_001B5300 (FACT)
Per race slot it fills the race object `param_1`: +0x708/0x70A and +0x70C/0x70E = start-lane entries read from
`PTR_DAT_003B0A98[FUN_0022A3D0(race+4) * 4]`, `[(1 - race+5) * 0x10 + 4]` (resp. `+0xC`), index race+8 (resp. race+0xA) * 0x10; +0x714 = reverse flag
(for c == 7: race+5 == 0); +0x718 = FUN_001B1880() (object at uRam004c9700, reset by FUN_001B17E0); per car FUN_001B85C0 / FUN_0016F9A0;
for race type 7 or 8 it loads TOC 0x4B27 (19239, no callback) - not the test-run type (9). The big object builder is FUN_001B56A0 (no TOC reads).

FUN_0022A3D0(race+4..+7) = course-table index: for kinds 0x13/0x14 `c*8 + race+6`; kinds 0x0B..0x12 `c*8`; otherwise `c*8 + dir*4 + k`.
`0x3B0A98` has 16-byte entries {p0, p1, p2, p3}. For test kinds (indices 56..61 for c 7, 64..69 for c 8) p0 points to a block of four {count, ptr} records
(two directions x two lists); example idx 56: three u32 pairs per entry such as {0, 0x46, 0, -1}, {0, 0xE6, 1, -1}, {0, 0x13E, 1, -1}, {1, 0x258, 0, -1}
(values 70 / 230 / 318 / 600 look like distances along the course: start grid / checkpoints, GUESS). No camera or mesh data here.

## 3. TOC entries loaded by the race loader FUN_00136db0 (FACT)
(called with the race object; allocates via FUN_001003D0, loads with FUN_001A06E0(toc, buf, cb, ...)). Course id c = race+4, dir = race+5.

1. `toc = *(s32*)(0x394FB0 + c*8 + dir*4)`; -1 = none. Table: c0 3151/3150, c1 3147/3146, c2 3157/3156, c3 3173/3172, c4 3141/3140, c5 3143/3142, c6 3186/3185,
   **c7 -1/-1 (TEST COURSE kind 0x13)**, **c8 3145/3145 (kind 0x14)**, c9 3153/3152, c10 3180/3179, c11 3155/3154, c12 3163/3162, c13 3182/3181, c14 3167/3166,
   c15 3149/3148, c16 3184/3183, c17 3171/3170, c18 3169/3168, c19 3161/3160, c20 3177/3176. These TOCs are 3..120 KB of course LOGIC data (e.g. 3150: header
   u32 {0x34, 0x68, 0x903, 0, 0xAB, 0x64, 2}; 3145: {0xA, 0x16, 0x76, ...}); no `0IVX` model tags and no TIM2 inside (checked 3140, 3145, 3150, 3160, 3185, 3186).
   GUESS: road/section/AI line data, not renderable geometry.
2. Table `0x394840` (89 entries x 5 words {key, tocA, n1, n2, tocB}, terminated by key -2): key = race+0xEF0 (+0x20 of the condition block, default 0) unless
   race+0xEF8 == 7, then key -1. Test run: block defaults -> key 0 -> {19783, 5, 10, 19872}. Key -1 -> {19871, 4, 8, 19877}. Loaded with FUN_00205360 (tocA, size via
   FUN_001A07C0) plus tocB directly (largest of all tocB for the buffer). TOC 19783 = 86 KB, header 12 u32 {12, 0x344, 0x14200, 6, 6, 1, ...}, TIM2 at 0x350;
   19871 = 83 KB, same header with {5, 5}; 19872 = 1.3 KB, 19877 = 1.2 KB. Keys (0, 13, 15, 16, 33, 35, ...) look like car / vehicle ids, so GUESS: per-car decal / effect
   texture sets, not the course.
3. Fixed: TOC 0xC56 (3158, 1.9 KB) and 0xC66 (3174, 6.6 KB).
4. Mode packs (lVar9) keyed by race+0xEF8 / race kind: 0xC74 (when race+0xF04 == 3), else if kind == 0x10: 0xC73 (for modes 0xD, 7, 0xF, 0xE, 3, 4), else by race+0xEF8:
   0xD -> 0xC48, 7 -> 0xC5C, 0xF -> 0xC67, 0xE -> 0xC57, 3 -> 0xC6A, 4 -> 0xC5D. For the test run (mode 0) none applies (lVar9 = -1).

## 4. Common race packages (FACT)
- Effects / meters set, via FUN_002098E0 / FUN_00208050 / FUN_00207CC0 / FUN_001FFCA0: TOC 0x4A81 (19073), 0x4A82 (19074), 0x4A84 (19076), 0x4A86 (19078),
  0x4A87..0x4A90 (19079..19088, selected by race+0x1520 inside the object), table `0x3C3B80`: 19072, 19067, 19069, 19068, plus 0x4A7E (19070) and 0x4A7F (19071).
  These are in the 2D UI range (see ui_engine.md); they are the shared race effects / HUD atlases.
- HUD: FUN_001FA8D0 (TOC ids in the object at +0x14C, +0x164, +0x17C, +0x38C flag bits, +0x1520) and FUN_001FBA40 (size queries then loads from tables
  `0x3D6040..0x3D6400` of {toc, count, count2}: gauge / meter sets 19190..19296, 19198..19205, 19209..19218, 19219..19224, 19225..19248, 19269..19279, 19291..19296;
  selected by object bytes +0x138..+0x13E). For race type 9 (test run) it reads DAT_003D6130 (19293), 0x3D60E8 (19240), 0x3D60F4 (19225) plus meter sets
  (sizes asked in FUN_001FBA40 lines `+0x138 == 9`). Object manager FUN_00206040 / FUN_00205CD0 / FUN_00211B50.
- Sound banks (not needed for the image): FUN_001D3B60 -> FUN_001AB640(slot, 0xB38 / 0xB39 / 0xB42 / 0xB3B, 0xB7F / 0xB80 / 0xB89 / 0xB82). TOC 0xB38.. are small
  (0.4..3 KB, magic "IDMS"-like), 0xB7F.. large (25..530 KB) = sound bank header + body (GUESS).

## 5. What the loader does NOT show (honest limits)
- No loader tied to c = 7 / 8 loads a model package. All TOC loads reachable from FUN_001B5300, FUN_00136DB0, FUN_001FA8D0, FUN_001FBA40, FUN_002098E0 were read.
- A full scan of BUILD.TOC for `0IVX` (VU model chunk) packages: 40..3027 -> only cars (the 11-stride car table) and 2578..2581 / 2871; 3200..12000 and 12000..19882 -> cars
  (aero, wheels, bodies) only. Nothing course-shaped (a circuit-sized single package with a texture bank) was found by tag. Chunked packages with raw DMA streams and no tags
  exist (3194: 8 chunks 1.2 MB, 4332: 10 chunks, 3198, 16364: 8 chunks with 2 TIM2) but sit in the car ranges.
- Entries 16 (37 MB) and 17 (75 MB) are huge raw multi-picture TIM2 files (uncompressed); GUESS: a shared texture library (candidate for course textures), not proven.
- Therefore the TOC for the course visual, its format, the VU1 programs and the camera could not be pinned statically.

## 6. Oracle picture of the start (FACT, from build/native_ref/frames_course_explore5, 4 June sample every 15 frames)
Black until F4260; F4290: circuit visible with the car and the "START YOUR ENGINE" bubble with a dot-matrix digit; F4320 / F4350: orange dot-matrix digit "2" with the small
text "RUN" above it, then "RUN FOR" with "1" at F4410; HUD: top-left "SPECIAL / RIVAL CAR 322" label, speedometer and tachometer lower right ("N", 000 km/h), TIRE / BRAKE bars.
Camera is the chase camera behind the car (rear view of the yellow-green car on the start straight, grandstand right, mountains behind). This run is a rival-car test
course ("RIV322"), so the course is a real circuit; the 0x1F8 == 0x13 oval needs its own capture.

## 7. Next step to close the gap (needs an oracle run, not done here)
Run the oracle on the existing TEST RUN input script with the FILETRACE logging that produced `garage_a1.err` (sceCdRead lines: `lbn = 0x10009D + toc lbn`) from V ~4150 to ~4300
and map the LBNs to TOC ids with `build/native_ref/toc.csv`. The set read between the black fade and F4260 gives the course package(s), order and sizes; the first one larger
than ~300 KB is the course geometry candidate. Then read its container (FORMATS.md 10, kaido_model.py) and the VU1 programs from the oracle VU1 trace (garage method).

## 8. Suggested native order
1. Get the trace (section 7); fix the TOC list, then write the decoder for the course package.
2. Static view = chase camera only: first confirm the camera origin from the oracle (matrices at the first race frame), do not reverse FUN_001B3E40 first.
3. HUD with the existing UI engine (packages in section 4, 19190..19296 range); countdown digits are dot-matrix sprites, drive them with a frame counter.
4. Car at the start via the GARAGE car renderer (garage3d) with the model of the car in `scr+0x240`; start lane from `0x3B0A98` entries (race+8/+0xA index).

## 9. Course format (TEST COURSE, 2026-12-12 study; supersedes the "not found" headline above)
Tools: `native/tools/kaido_course.py` (section / chain / TIM2 decoder), `native/tools/course_render.py` (software renderer prototype).
FACT = decoded from BUILD.DAT or read from the ELF. GUESS = inferred.

### 9.1 Which TOC entries (FACT)
The oracle file trace of the TEST RUN start reads TOC 14188..14233 (46 entries, vsync 4140-4163). The ELF ties them together:
course table entries are 16 bytes at `0x3B0A90 + idx*16` = {p0, p1, p2, p3} (FUN_0013A3D0 passes them as `(&PTR_DAT_003b0a90)[idx*4]` ..
`003b0a9c`; the earlier section-2 reading used base 0x3B0A98 and is one pointer short). Test course c = 7 -> idx 56..61 (tile variant).
Entry idx 56 (variant 0, the oval start of the trace): p0 = 0x3A3448, p1 = 0x3A3540, p2 = 0x3A3510 (lane blocks), p3 = 0x3ADF40.
- `p0` (0x3A3448): {14187, 14188, 0, 0x46, ...} (14187 = 200 KB, not in the trace window; unknown).
- `p1` (0x3A3540), 15 words then a class record (stride 0x24, count at +0x2C = 1):
  `{14189, 14190, 0, 0x1C, 14191, 0x2F, 0x520, 0x5E, 6, 0x120, 0xC, 1, | class0: 14192, 14193, 14233, 0,0,0x20,0x60,0x40}`.
  0x2F = 47 = picture count of the first TIM2 of 14191. 14193..14233 = the 41 section entries (section number = TOC column w3, 0..40);
  FUN_00188EA0 / FUN_00188BA0 (object-list builder, FUN_001875C0 insert) walk it; FUN_00187B80 is the per-chunk load callback.
  Other courses use the same shape (next record 0x3A3690: 14234, 14235, ..., 14280 = the following course group).
Content of each entry (all NRV2E-packed, decoded with `kaido_extract.read_entry`):
| TOC | size | content (FACT unless GUESS) |
|---|---|---|
| 14188 | 464 | tag "HIDE" at +0x20, float quads (x,y,z,1); small bbox/hide list (GUESS: visibility boxes) |
| 14189 | 255108 | course line data: header {1, 8, 0xC, 0x5800CD}, nine 0xFFFFFFFF, float pairs (x,z), offset table {0xD38, 0x16F74, 0x1AA80, 0x1C0EC, 0x3B9B8, 0x3E478}, u16 tables (AI / lane / checkpoint GUESS) |
| 14190 | 65852 | header {3, 0, 0xC, 0x18, 0x5A14, 0xC0E0, ...}; u16/float tables (GUESS: collision / road surface) |
| 14191 | 631008 | texture package, count 8, offsets 0x40 / 0x4B1D0 / 0x91D60 / 0x96D30 / 0x98B60 / 0x9A090 / 0x9A0B0 / 0x9A0D0; chunk 0 = TIM2 file (47 pictures), chunk 1 = TIM2 file (6 pictures: 4x 256x256 PSMT8 sky, 256x64 + 64x64 mountains), chunks 2/3 = {count 3, offsets 0x30..} small sub-packages (not decoded) |
| 14192 | 236688 | sponsor logo bank: count 4, offsets 0x30 / 0x50 / 0x368E0 / 0x368F0; chunk 1 = TIM2 file (32 pictures, 128x32..256x64 PSMT4) |
| 14193..14233 | 36..130 KB | 41 geometry sections (below) |
(14234..14280 are the next course group, same shapes; 14234 is byte-identical in size to 14189.)

### 9.2 TIM2 banks (FACT)
Standard TIM2 files, **format byte 1 = 128-byte aligned**: first picture header at file +0x80 (not +0x10), each following picture at the next 0x80
boundary. Picture header: `+0 total, +4 clut_size, +8 img_size, +0xC u16 hdr_size (0x80), +0xE u16 clut_colours, +0x11 mips, +0x12 clut_type, +0x13 image_type,
+0x14 u16 w, h, +0x18 TEX0`. **clut_size includes padding** (0x80 for 16 colours, 0x300 for 256); entry size comes from clut_type (1 = 16 bit, 2 = 24 bit RGB,
3 = 32 bit RGBA, alpha 0x80 = opaque); the TEX0.PSM field is not reliable, use image_type (4 = PSMT4 low nibble first, 5 = PSMT8, CSM1 unswizzle for 256
colours). Image at +hdr_size, CLUT = last clut_size bytes of the block (`kaido_extract.decode_tim2_picture` is wrong for these: it takes bytes/colour from clut_size).
14191 chunk 0 (index 0..46): logos (0 ALPINE, 1 ASL, 3 DAIHATSU, 17 HONDA, 22 MAZDA, 35 TOYOTA ...), 2 sand/dirt tiles, 6 building facade, 10/11/12 grass,
13/14 grass strips, 15/16 guard rail, 18 hedge, 24 / 36 tree foliage, 25 / 45 / 46 asphalt, 28..33 sun / lens-flare sprites, 38 checker, 39..44 pit buildings, 42 lap board;
chunk 1 (index 47..52): 47..50 sky (256x256), 51 / 52 mountains.  14192 chunk 1 = 32 car-parts sponsor logos (BLITZ, BRIDE, ...).

### 9.3 Section entry layout (FACT)
```
+0x00 u32 N                      number of objects
+0x10 + 16*k   (type u32, kind u32, ee_addr u32, 0)   k = 0..N-1   object descriptor
                  kind 0xB (most) or 1 (type 0x24 objects: tree billboards, 46 vertices); ee_addr = load address in the EE arena (0xAB0000..0xD1F000) - the
                  game relocates each object to its own address; the file stores them back to back in descriptor order
+0x10 + 16*N                      object 0 header: {nvert, nbatch, total_qwc_incl_tags, 0}   (16 bytes)
   +0x10  2 qwords bbox (min xyz,1.0 / max xyz,1.0)                              (32 bytes)
   +0x30  DMA chain: nbatch CNT tags (ID 1, QWC up to 0x40) then one end tag (ID 6, QWC 0) = 16 bytes; object 1 header follows.
```
Verified on all 41 sections: N equals the number of chains found by the walker and the header counts equal the decoded vertex / batch counts.
Each CNT packet = one VU1 batch, identical to the car batch of FORMATS 10.3:
`STCYCL(CL=2,WL=2)  UNPACK V4-32 x2 @0x8000 (bbox qwords, w of the 2nd = vertex count | 0x8000)  STCYCL(4,1)  UNPACK V3-32 xN @0x8002 (position)
 UNPACK V2-16 xN @0x8003 (u,v s16/4096, tiles beyond 1.0)  UNPACK V4-8 xN @0x8005 (RGBA vertex colour, 0x80 = 1.0)  MSCNT`, <= 50 vertices per batch.
Strips: the colour **alpha byte** is the strip flag - 0xFF = ADC (vertex starts / continues a strip without kicking), 0xFE = kick; quads are `FF FF FE FE`. A triangle
ends at every 0xFE vertex; winding alternates with the number of kicks since the last 0xFF (needed for back-face culling). 2 batches in the sample sections have no V2-16
slot (untextured, vertex colour only). No GS state (TEX0, ALPHA) is in the chain: texture and blend come from outside (see 9.5).
Size: 112,551 vertices in the 41 sections (about 2,700 per section; 827 mesh batches in the three sections checked).
Coordinates: metres, **Y up**, section 0 (TOC 14193) starts near z = +65..175 and the sections run in +Z: 14194 z 166..290, ... 14233 z -21..97 (the loop closes back to
section 0). The start / finish straight is the one at x = -250..-234 (road, type 0x13 at y = 0). A top view of all vertices (`kaido_course.py --top`) shows the whole
circuit (a Fuji-like track with grandstand; the 41 sections are the complete lap, not an oval - the TEST COURSE oval is one portion of it).

### 9.4 Object types (partly GUESS)
`type` in the descriptor (0..0x4A) recurs in every section with the same role: 0x13 flat road surface (y 0), 0x2 / 0x3 / 0xA / 0xC ground / grass / sand,
0x12 long strips (1388 vertices in section 0), 0x22 tyre wall (y 0.5..38 along the stand), 0x23 high signs, 0x24 (kind 1) billboard trees, 0x18 / 0x19 embankment + kerb
at the section start, 0x25..0x2C pit-wall panels in the last section (y 3.0..4.3 / 6.4..8.7, 5-10 m wide). Test of the hypothesis "type = texture index into
[14191 chunk 0 (47) + chunk 1 (6) + 14192 (32)]": plausible for 0x22 (34 tyre wall texture 128x128), 0x23 (35 TOYOTA), 0x24 (36 foliage), 0x26 (38 checker), but the road
(type 0x13 = texture 19 'RACING BATTLE' sign) and the pit panels (aspect 4:1 versus textures 37..44) contradict it. **The type -> texture / material table is not
found** (GUESS: a per-class table in the ELF indexed by type; FUN_00187B80 / FUN_00188EA0 build `u16 type, u16 section, toc` lists but no texture table was read).

### 9.5 Draw path (GUESS from the format, not traced)
The chain is a VIF1 DMA chain of the same shape as the car sub-parts (FORMATS 10.3, `STCYCL / UNPACK / MSCNT`), so it is almost certainly fed to a lit VU1 program of the
garage family (ADC from the alpha-byte strip flag, vertex colour in slot +5). The EE relocates each object to the `ee_addr` of its descriptor, so a DMA1 trace shows the
object address as the chain source. Not checked: which VU1 microprogram (start PC) runs, whether lighting is applied, GS state (TEX0 / ALPHA / CLAMP) per object.

### 9.6 Prototype and what it shows (FACT = what the images show)
`python -I native/tools/course_render.py OUT.png --cam X Y Z YAW PITCH FOCAL_PX --sections 14222-14233,14193-14195 [--ref ORACLE.ppm] [--cull 0|1|-1] [--notex]`
(numpy z-buffer rasteriser, perspective-correct UV, vertex colour x texel x 2, two-sided; strips by 9.3; textures by the 9.4 guess `type -> index`).
- `build/native_ref/re/race/top.png`: top view of all 112,551 vertices = the whole circuit (decode is sound: the road is continuous across all 41 sections).
- `build/native_ref/re/race/tex_14191.png`, `tex_14192.png`: contact sheets of all decoded textures (47 + 6 + 32 pictures, 9.2).
- `build/native_ref/re/race/overlay_fit3.png`: oracle frame 4590 | render | 50% blend. The grandstand (shape, roof, tiers), the pit wall and billboards on the left,
  the overhead gantry and the road direction line up; textures of road / pit lane are wrong (9.4), the near-left concrete wall of the oracle is not visible in the render.
- Back-face culling: with the strip parity rule `cull=-1` drops the road (its winding is opposite to the walls): either culling is off for the road or the parity rule
  differs; the prototype draws two-sided.

### 9.7 Camera status
Static reading of the camera (FUN_001B3E40 etc.) was not done. A numerical fit of an OpenGL-style camera (Y up, yaw 0 looks along -Z, +X right) maximising the correlation of
edge maps (vertex-colour render vs oracle frame 4590, car / HUD masked, 160x112) gave **x = -220.5, y = 2.1, z = 84, yaw -1.5 deg, pitch -6.5 deg, focal 520 px (for 640x448)**,
edge NCC 0.35 (an earlier optimum at x = -231.5 on the pit lane scored 0.34 and is visibly wrong; the fit has local optima, so treat the result as +-5 m / +-3 deg).
The race travels along -Z here (grandstand on the right is at x = -197..-164, the track at x = -257..-234), i.e. the reverse of the section order, camera behind the car.
Next: confirm the fit with textures fixed, then replace it by the real matrix (9.8).

### 9.8 Trace to write down (not run)
1. Type -> texture: for race frame V ~4590 log every VIF1 DMA chain whose source address equals a descriptor `ee_addr` (0xAB0000..0xD1F000) together with the last GS TEX0_1 /
   TEX1_1 / ALPHA_1 / CLAMP_1 / TEST_1 values written before it (GIF packet) and the TEX0 TBP0 of the matching texture upload (the uploads of 14191 / 14192 pictures
   happen once at load, V ~4140-4170, see `PS2X_TRACE_*` GS upload log of garage_a1). Output: (ee_addr, tbp0, psm, tw, th, alpha mode) per object -> the table type -> picture.
2. Camera: at the first course MSCNT of that frame dump VU1 data memory qwords 0..0x40 (the matrix / light block of the garage program, see garage.md 7.4) and the VU1
   program start PC; plus with PS2X_TRACE_MEMF on the function that builds the view matrix (find it with KaidoRefs on FUN_001B3E40's callees; GUESS: reads the car matrix at race+0x20+n*0x6B0)
   the 4x4 float matrix (64 bytes at the matrix argument) and the car position / yaw (race object +0x20.. first 0x40 bytes).
3. Load order check: 14187 (p0 of the course table, 200 KB) is not in the trace window; log its read time to learn what it is.


## 10. Trace results (oracle run race1, 2026-12-12, vsync 4590)
Run: `run2.sh race1 <script of 9.8 header> 4596` with `PS2X_TRACE_VU=1 FROM=4590 TO=4590 MEMSNAP=4 RUNMEM=1 FILE/DIR=build/native_ref/trace_race`, `PS2X_TRACE_GS=1 FROM=TO=4590 DUMPTEX=.../gs_tex`,
`PS2X_TRACE_DMASRC=1`, `PS2X_DUMP_RDRAM_VSYNC=4589,4590` (32 MB each, `trace_race/ram`). SAVE_OK before and after. No PS2Recomp code added (existing env vars only).
The frame dump started at F4580 (FROM was too late for V4590: the oracle frame used for comparison is `frame_04580.ppm`, same static scene) .
Offline tools (read the logs / RAM dump / game files at run time, nothing stored): `native/tools/race_trace_walk.py` (walks the traced VIF1 chain in the RDRAM dump, matches each batch to the file object by position payload),
`native/tools/race_tex_match.py` (GS VRAM texture dumps -> TIM2 picture of 14191 / 14192 by index data), results in `build/native_ref/re/race/{walk,texmatch,traced}.json`.

### 10.1 Draw path (FACT)
- One VU1 code image (hash 0x97de35690434486e, same as GARAGE, 8 MPG chunks, 0x3850 bytes). Course batches run at **start PC 0x008C0** (2005 runs, MSCNT resume with TOPS double buffer 239/631);
  other PCs in the frame: 0x00A30, 0x00D88 (more course / sky), 0x001C0 / 0x00240 / 0x00190 / 0x001A8 / 0x00000 (car), 0x00AB0, 0x014A8, 0x01CB8 (HUD / mirror / shadow, not analysed).
- Output GIF packet per batch: PRE prim 0x03C (TRISTRIP, IIP, TME, FGE), NREG 3 = ST, RGBAQ, XYZF2; ADC bit from the alpha byte (9.3).
- **Colour: out_rgb = in_byte x 0.499 (fit, rms 1.5 over 79k vertices)**, i.e. byte/2 into GS MODULATE (x tex / 128): no per-vertex lighting on course batches at this point.
- Per-object GS state is NOT in the object chain. The game sends before every object a **21-qword UNPACK V4-32 to VU1 address 0x35** (flg 0): matrix qwords then a GIF tag (NLOOP 9, A+D) with
  FRAME_1, TEX1_1, TEX0_1 (psm 19, CLD=1 = CLUT load), TEX0_1 (psm 20 / the real format), TEXA, TEST_1, CLAMP_1, ALPHA_1, FOGCOL. The VU program copies it to the GIF stream. Chain: `next` tag (id 2, qwc 22) -> `call` (id 5) -> object chain (id 1 ..) -> `ret` (id 6);
  the object chain sits at runtime addresses 0xF0xxxx..0xF7xxxx (copy of the file data; descriptor ee_addr is only the file-side relocation base).
- GS state of all visible course objects: ALPHA_1 = 0x0A / 0x18, no ABE (no blending); TEST 0x50000 (ZTE, zgeqal) or **0x5040D (ATE, ATST=GREATER, AREF 0x40: cut-out textures: signs, billboards, trees)**;
  TEX1 0x1A61 (LCM, MMAG linear / MMIN linear); CLAMP per object (REPEAT 0x7ff / region clamp variants); FOG on (FGE=1, fogcol 255,255,255).
- Texture slots (tbp0) are shared and **reused within one frame** (VRAM dump taken at first use): tbp0 -> picture is not unique over the frame. Mapping used: 297+ objects of sections 14193..14199 and 14224..14233
  (the loop wraps at the start line) got a picture from the first-use dump. Types 0x4 / 0x5 (tbp 10688) and 0x22 (tbp 12096, 14192 sponsor logo slot) are ambiguous.
- Type -> state is mostly a function of type (the objects of one type use the same picture): table of the majority state per descriptor type (count = objects with the majority / all matched objects of that type):

| type | picture | TEX0 size | CLAMP_1 | ALPHA_1 | alpha test | n |
|---|---|---|---|---|---|---|
| 0x0 | 14191:44 | 64x128 | 0x1003f0003ff | 0x18 | none | 14/14 |
| 0x1 | 14191:10 | 128x128 | 0x1fc000007fb | 0x18 | none | 36/36 |
| 0x2 | 14191:25 | 128x256 | 0xff0007ff | 0x18 | none | 15/15 |
| 0x3 | 14191:8 | 64x128 | 0x1000f0003ff | 0x18 | none | 15/15 |
| 0x4 | 14191:0 | 128x128 | 0x1800f0007ff | 0xa | ATE>0x40 | 15/15 |
| 0x5 | 14191:0 | 128x128 | 0x1c00f0007ff | 0xa | ATE>0x40 | 14/14 |
| 0x6 | 14191:44 | 128x64 | 0x3f0007ff | 0xa | ATE>0x40 | 3/3 |
| 0x7 | 14191:42 | 128x64 | 0x3f1003ff | 0xa | ATE>0x40 | 3/3 |
| 0x8 | 14191:45 | 128x128 | 0x7f0007ff | 0xa | none | 16/16 |
| 0x9 | 14191:45 | 128x128 | 0x7f0007ff | 0xa | none | 4/6 |
| 0xA | 14191:16 | 64x64 | 0xfc000fc20a | 0xa | ATE>0x40 | 4/6 |
| 0xB | 14191:16 | 32x64 | 0x3f0001ff | 0xa | none | 3/5 |
| 0xC | 14191:15 | 128x64 | 0x3f0007ff | 0xa | none | 15/15 |
| 0xD | 14191:15 | 128x64 | 0x3f0007ff | 0xa | none | 7/9 |
| 0xE | 14191:15 | 128x64 | 0x3f0007ff | 0xa | none | 1/1 |
| 0x10 | 14191:2 | 128x128 | 0x7f0007ff | 0xa | none | 5/5 |
| 0x11 | 14191:26 | 128x64 | 0xfc201003fb | 0xa | ATE>0x40 | 3/3 |
| 0x12 | 14191:26 | 128x64 | 0xfc201003fb | 0xa | ATE>0x40 | 2/4 |
| 0x13 | 14191:42 | 128x128 | 0x1003f1003ff | 0xa | none | 11/13 |
| 0x16 | 14192:28 | 128x128 | 0x7f0007ff | 0xa | ATE>0x40 | 4/4 |
| 0x17 | 14191:42 | 64x128 | 0x7f0003ff | 0xa | ATE>0x40 | 1/1 |
| 0x18 | 14191:42 | 64x128 | 0x7f0003ff | 0xa | ATE>0x40 | 6/6 |
| 0x19 | 14191:39 | 256x128 | 0x7f000fff | 0xa | ATE>0x40 | 6/6 |
| 0x1A | 14191:39 | 256x128 | 0x7f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x1C | 14191:15 | 128x128 | 0x1001f0007ff | 0xa | ATE>0x40 | 1/1 |
| 0x1D | 14191:15 | 128x128 | 0x1001f0007ff | 0xa | ATE>0x40 | 3/3 |
| 0x1E | 14192:28 | 128x32 | 0x1f0007ff | 0xa | ATE>0x40 | 2/2 |
| 0x1F | 14191:1 | 256x256 | 0x2003f000fff | 0xa | ATE>0x40 | 2/2 |
| 0x20 | 14191:27 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x21 | 14191:1 | 256x256 | 0x2003f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x22 | 14191:12 | 128x128 | 0x7f0007ff | 0xa | none | 24/38 |
| 0x23 | 14191:18 | 128x128 | 0x1fc000007fb | 0xa | ATE>0x40 | 23/23 |
| 0x24 | 14191:0 | 128x128 | 0x17c200007fb | 0xa | ATE>0x40 | 16/16 |
| 0x25 | 14191:1 | 256x256 | 0x3003f000fff | 0xa | ATE>0x40 | 3/3 |
| 0x26 | 14191:0 | 128x32 | 0x1f0007ff | 0xa | ATE>0x40 | 1/1 |
| 0x27 | 14191:1 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x28 | 14191:1 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 2/2 |
| 0x29 | 14191:27 | 256x128 | 0x1003f000fff | 0xa | ATE>0x40 | 3/3 |
| 0x2A | 14192:28 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x2B | 14191:26 | 128x32 | 0x1f0007ff | 0xa | ATE>0x40 | 1/1 |
| 0x2C | 14191:1 | 256x128 | 0x1003f000fff | 0xa | ATE>0x40 | 2/3 |
| 0x30 | 14191:1 | 256x128 | 0x1003f000fff | 0xa | ATE>0x40 | 1/1 |
| 0x46 | 14192:28 | 256x64 | 0xfc003fc00a | 0xa | ATE>0x40 | 1/1 |
| 0x47 | 14192:28 | 128x64 | 0xfc001fc00a | 0xa | ATE>0x40 | 1/1 |
| 0x48 | 14192:28 | 256x32 | 0x7d107c003fc00a | 0xa | ATE>0x40 | 1/1 |
| 0x49 | 14192:28 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 2/3 |
| 0x4A | 14192:28 | 256x64 | 0x3f000fff | 0xa | ATE>0x40 | 2/2 |

(type 0x13, previously guessed as texture 19, is 14191:42 / 14191:26 in the dump; 0x2 = asphalt 14191:25, 0x3 = 14191:8, 0xC = 14191:15 guard rail, 0x23 = 14191:18 hedge; 14191 chunk 1 sky pictures are drawn by other batches, not analysed.)

### 10.2 Camera (FACT, VU1 data memory of the course runs)
- Matrix registers at every course run start: VF01..VF04 = qwords 84..87 (rows; `clip = [x y z 1] x M`):
  `VF01 = (412.302246, -193.568923, 2.44389629, -0.0973904952)`, `VF02 = (-219.421768, -777.11975, 2.68853664, -0.107139535)`,
  `VF03 = (-2086.6333, -1966.61096, 24.8293647, -0.989462614)`, `VF04 = (361285.062, 219406.765, 29757.0097, 109.809532)`.
  GS x = X/W, y = Y/W directly in pixels with the 2048 offset baked in (verified on 6 vertices to 0.01 px: out 2073.75 vs pred 2073.7499); screen = (X/W - 1728, Y/W - 1824.5) for XYOFFSET (27648, 29192).
- Decomposition (qw 21..24): focal fx = 614.7, fy = 560.9 px, centre 2048,2048; qw 92..94 = view rotation (columns), qw 95 = view translation (221.884, -9.775, 109.810, 1).
  View rotation rows `(0.99519, 0.01049, -0.09739) / (0, -0.99424, -0.10714) / (-0.09795, 0.10662, -0.98946)`: **camera world position (-210.02, 2.05, 131.43), forward (-0.0974, -0.1071, -0.9895)**
  (yaw -5.6 deg about +Y from -Z, pitch 6.15 deg down), world Y up, +X right. The earlier fit (x -220.5, z 84, yaw -1.5) was 47 m off in z.
- **Not the main camera**: the first VU1 runs of the vsync (V4590 start of the trace) use a second matrix (vf set f = 31.85 px, depth row (0.0977, -0.0605, 0.9934, -103.56)): the 128x128 rear-view mirror / small view, drawn into FBP 280 (fbw 2, scissor 127).
  The 4590 frame has 16938 GS draws into FBP 0 (main view), 4940 into FBP 280 (128x128), 54 into FBP 140.
- Car: its batches run at PC 0x1C0 / 0x240 / 0x190 / 0x1A8 with the same VF01..04 as the course (the car object matrix is folded into per-part qw 25..28 / 96..108, which vary per part). The car world matrix was
  not isolated in this run (needs the EE side: PS2X_TRACE_MEMF on the race car update, not done).

### 10.3 Prototype with traced state
`python -I native/tools/course_render.py OUT.png --sections 14193-14233 --traced build/native_ref/re/race/traced.json --ref build/native_ref/re/race/oracle_f4580.ppm`
(traced.json = {mvp, objtex "toc:object" -> picture index (+1000 when TEST.ATE)}; objects not in the traced chain are not drawn; near-plane clip; vertex colour byte/2).
Overlay `build/native_ref/re/race/overlay_traced.png` (oracle | render | blend): wall, billboards, grandstand, gantry, kerbs and road line up to a few pixels.
Measured vs oracle F4580 outside the car / HUD / text mask: **PSNR 16.3 dB, ground rows 20.0 dB, edge NCC 0.42** (earlier fit: NCC 0.35). Missing: sky + mountains (separate batches / sky pictures 47..52),
fog (FGE with fogcol 255), motion-blur-like filtering of the oracle road, mean brightness +11 vs oracle (ours 105.7, ref 94.0).

### 10.4 Next steps for the native renderer
1. Take the sky / mountain batches (PCs 0x00A30 / 0x00D88 and the 0x0000 runs) and add the fog (FGE: the program writes the fog byte in XYZF2).
2. Replace the first-use texture dump by an ordered upload log (DMASRC image + BITBLTBUF per chain order) to resolve the shared slots (types 0x4 / 0x5 / 0x22).
3. Isolate the car world matrix (EE) and draw the car with `garage3d`; build the visible-object list from the per-object bbox (a frustum test), as the game does.
4. Then port to SDL_GPU: static course geometry per section, one draw per object with the (picture, clamp, ATE) state of 10.1.
