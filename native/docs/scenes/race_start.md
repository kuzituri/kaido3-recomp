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


## 11. Sky, mountains, hills, fog, brightness, blur (prototype study, 2026-12-12, same trace as 10)
FACT = read from the V4590 VU1 / GS trace or the game files at run time; "fit" = least squares on trace vertices; GUESS marked. Scratch tools (not tracked): `build/native_ref/re/race/{runs,r2..r7,tr2,grid2,ablate,ev}.py`.

### 11.1 Where the sky / mountain / hill data is (FACT)
TOC 14191 chunk 2 (file offset 0x91D60, 20432 bytes) and chunk 3 (0x96D30, 7728 bytes) are small packages `{count 3, offsets 0x30, ...}`; the last sub-entry holds
object chains in exactly the section format of 9.3 (find_chains / decode_chain work unchanged). The position payloads of the traced runs were found byte for byte there.
| chunk / chain | verts | bbox (metres) | what | traced draw state |
|---|---|---|---|---|
| c2 chains 0..3 | 90 (2 batches) | ring walls, x/z in -4230..4230, y 170..590 | four sky quarter walls (one per sky picture); chains 2 and 3 are in view | PSMT8 256x256 (tbp 12096), no ATE, CLAMP region (0x3fc00000ffb), F = 255 |
| c2 chain 4 | 63 (2 batches) | +-1534, y -73..277 | mountain ring, picture 14191:51 (256x64) | ATE>0x40 (0x5040d), PSMT8 256x64 |
| c2 chain 5 | 408 (12 batches) | +-2400, y -386..943 | not drawn in this frame (no matching run; GUESS: cloud / second dome) | - |
| c3 chain 0 | 324 (7 batches) | x -843..943, y 0..376, z -1088..903 | **hill / distant forest mass**, picture 14191:24 (128x128 PSMT4 foliage, exact index match with the VRAM dump) | ATE>0x40, drawn WITH the course matrix (world space) |
Matching sky picture per chain: the 4 sky walls use 14191:47..50 (256x256). Picked by PSNR against the oracle sky pixels: chain 2 = 48 (or 49: 17.4 vs 17.5 dB, indistinguishable), chain 3 = 47 (clearly best). GUESS for chains 0, 1 (off screen); the ordered upload log would settle it.
- Draw program: **PC 0x8C0 (same program as the course objects)**, 9 runs (6 sky, 3 mountain) at the start of the frame (run indices 310..326, before the course runs).
- **Sky and mountain matrix**: the same VF01..VF03 as the course but **VF04 = (0, 0, 32502.252, 0)** (translation row zero; qw 87 = (0,0,32502.25,0), qw 95 = (0,0,0,1)): the objects are centred on the camera, i.e. use the view rotation and focal projection only (window offset 2048 is in rows 1..3). The z term 32502 puts them at the far end of the depth range (GS Z about 0xF1), they are drawn first and everything overwrites them. Hills (c3) use the normal matrix (qw 87 = (361285, 219407, 31238, 109.81)).
- The unmatched "0x00A30 / 0x00D88 / 0x00000" runs are NOT sky: **0xA30 = same V4-32 pos / V2-16 uv / V4-8 colour layout as 0x8C0, 237 runs of ordinary section objects (types 0xC, 0xA, 0x9, 0xB, 0x16, 0x11 ...)**; same colour rule (byte x 0.500, slope 0.5002), F >= 247 (near objects). **0xD88 = car sub-parts** (V3-32 pos near x -205, V2-16 uv, V3-8 signed normal at slot 5; lit); **0x0000** = 85 runs of the setup program (UNPACK 5 + 12 + 24 + 12 qwords to 0..0x35, 111 cycles, no GIF output, next run 0x110 -> 0x1C0) = car matrix / light setup. So the sky does not come from those PCs.

### 11.2 Fog (FACT + fit)
- GIF stream regs ST, RGBA, XYZF2: the F byte is `(word3 >> 4) & 0xFF` of the packed XYZF2 qword; sky F = 255 (no fog), course F = 255 up to view depth w ~ 780 then falls: F = 252..234 at w 807..866, 195 at w 940, 182 at w 1090 (min seen 181). FOGCOL_1 = 0xE6D8C0 (R 192, G 216, B 230) in every per-object block. FGE = 1 on all course draws.
- **Fit** over 10 476 vertices with 0 < F < 255: F = 433.35 - 0.2288 * w, mean error 2.5, **max error 62: F is not a pure function of w** (spread of 20 inside one 60-wide w bin; adding distance / height reduces the mean error only to 1.6-2.2). Constants in VU memory (qw 96..99: (4.383, -1.229, 399.9, 399.9), (82.2, 83.8, 84.8, 127.8), (1.115, 0.878, 1, 0), (33.26, 34.2, 505.6, 0)) were not decoded: the exact F expression needs the 0x8C0 program disassembly (native/tools/vu1_disasm.py). Visible effect is small: only vertices beyond ~780 m are fogged (<= 29 %).
- Prototype: `F = clamp(433.35 - 0.2288 w, 0, 255)`, `C = C * F/255 + FOGCOL * (1 - F/255)`.

### 11.3 Brightness (FACT)
The +11 mean level of 10.3 was the missing sky: the prototype filled the background with a guessed (150, 175, 210); the oracle sky is darker (about 90, 130, 165). With the sky objects drawn the mean is ref 94.1 / render 96.8. Course colours are right: road regions match to 1 % (ratio ref/render 0.99..1.01 on far and mid road); `out = byte x 0.499` modulate holds. Remaining local colour errors (grass blue channel, wall) are texture-palette issues, see 11.5.

### 11.4 Blur of the road (FACT)
The oracle road is smooth because the GS samples **bilinear** (TEX1 0x...1A61: MMAG = MMIN = linear, LCM = 1, no mip levels); the prototype used nearest. Bilinear alone moves ground rows 19.04 -> 19.93 dB. The GARAGE-style display field filter adds a little: a symmetric vertical (1/4, 1/2, 1/4) blur of the render gives +1.4 dB (21.5), the field-parity versions (7/32,1/2,9/32 | 15/32,1/2,1/32) +1.1 dB: the oracle frame F4580 is a displayed (filtered) frame, so a native version compared at 35 dB must go through the same display filter or compare deinterlace-aware. No motion blur is involved.

### 11.5 Prototype result and what blocks 35 dB
Command: `python -I native/tools/course_render.py OUT.png --sections 14193-14233 --traced build/native_ref/re/race/traced2.json --ref build/native_ref/re/race/oracle_f4580.ppm --sky --fog`
(`traced2.json` = traced.json with the object -> picture map rebuilt with the CLUT-aware key (tbp0, psm, cbp, csa) of each object's own TEX0: 22 of 297 objects changed; scratch, regenerate with tr2.py.)
Mask (640x448, boxes excluded): text (10,10,285,62), car (200,222,428,402), HUD gauges (440,245,625,425). Ground = rows >= 180.
| step | masked PSNR | ground | sky rows |
|---|---|---|---|
| 10.3 prototype (nearest, flat sky colour) | 16.35 | 19.04 | 14.75 |
| + bilinear, sky ring, mountains, hills, fog | 20.14 | 19.93 | 20.35 |
| + CLUT-aware picture map (traced2) | **20.38** | 19.95 | 20.84 |
| (+ vertical 1/4,1/2,1/4 display blur, not in the tool) | about 21.5 | | |
Overlay: `build/native_ref/re/race/overlay_sky_fog.png` (oracle | render | blend). Geometry, horizon, sky, hills, grandstand, wall, gantry all line up; remaining error:
1. **Textures of shared slots** (largest): ablating objects by picture shows picture 0 (46 objects, types 0x4 / 0x5 / 0x24 ...) and picture 26 (8 objects) each cost 0.6 dB: the render draws a blue / white banner texture where the oracle shows hedge / kerb / pit wall. The same tbp (10688, 10944) is uploaded with several CLUT variants (csa 0, 11, 13, 14; cbp 10656 / 10660) and the picture map ignores which palette the draw uses; the oracle colours differ (grass blue channel +20 in the render, pit wall stripes). Needs: the GS-side CLUT (the `*_clut.bin` dumps are CT32 block order; my decode of csa windows did not reproduce the TIM2 palettes, address layout not solved) or the ordered upload log.
2. Fine detail of ATE foliage / hedge, texture mip-less minification aliasing versus GS, field filter (1.4 dB), fog fit error.
3. The car, HUD and text (masked) are not drawn (car = 0x1C0 / 0x240 / 0xD88 programs, garage3d).


## 12. Code rules for the per-object GS block and the start camera (2026-12-12, static study + RDRAM dump of race1 V4590 as answer key)
FACT = read in the ELF / disc data, or reproduced against the dump. GUESS is marked. Trace data was used only to check.

### 12.1 Type -> GS state: the type table is on the disc (14192), not in the ELF
- The 21-qword UNPACK to VU1 0x35 is built by `FUN_00198310(stage, n)` (UNPACK `0x6C150035`, GIF tag NLOOP 9 A+D `0x1000000000008009`/`0xE`). Callers: `FUN_00199F50` (draw
  of a model sub-part, calls `FUN_00199700` for the matrix qwords and `FUN_00199B50` for the A+D list: FRAME 0x4C, TEX0 6 x2 (second CLD), TEX1 0x14, TEXA 0x3B = 0x8000000000,
  TEST 0x47, CLAMP 8, ALPHA 0x42, FOGCOL 0x3D) and `FUN_0019C840` (HUD / effect objects, other header layout, not the course). The course objects use the **model sub-part path**
  (FORMATS 10.8.1: 0xA0-byte sub-part header; list walkers `FUN_003685F0 / 003689B0 / 00368E10 / 0036B770`, stage test `FUN_0019A4B0`). Texture entry of a header = `FUN_001AC680(bank = hdr+0x45, block = u16 hdr+0x46)` = `table[bank*8+4] + block*0x70` (iRam004C3950).
- **The course descriptor's `type` indexes a table of 0x4B sub-part headers (stride 0xA0).** At run time it sits at RDRAM 0xD31570 (the class table `{count 0x4B ..}` at 0xD310B0 points to it).
  **Its source is TOC 14192 (the sponsor-logo package, 236688 B) at file offset 0x36DB0 (= 0x36D70 + 0x40; 75 headers, ends 0x39C90).** Compared with the dump, all 75 headers are byte-identical except:
  +0x08 = 0x40000000 (run-time flag set by the loader, 75/75), ALPHA (+0x50 and the second record +0x80) 0x0A -> 0x18 and +0x80 0x98 -> 0x18 for the 4 headers with flag 0x01000000 (types 0..3),
  TEST (+0x60) 0x5080D -> 0x5040D (AREF 0x80 -> 0x40) for the 63 headers that have 0x5080D. (These three patches are the load fix-up `FUN_001A2D60`/`FUN_001A26B0` of FORMATS 10.8; the exact code was not read - GUESS for the rule form, FACT for the resulting values.)
- Header fields used (FACT, same as FORMATS 10.8.1): +0x00 flags (0x5B/0x53/0x4B/0x13, 0x01000000 = ground alpha), **+0x45 bank (0 = 14191 chunk 0 TIM2, 3 = 14192 chunk 1 TIM2, 32 pictures), +0x46 u16 block = TIM2 picture index**,
  +0x50 ALPHA_1, **+0x58 CLAMP_1 (full 64-bit value stored on the disc: no formula needed)**, +0x60 TEST_1. TEX1 = texture-entry word (0x1A61 LCM, MMAG linear), TEXA 0x8000000000, FRAME = scene FRAME reg, FOGCOL = scene fog (0xFFFFFF), TEX0 psm/size/CLUT from the TIM2 picture (TBP0 / CBP are run-time VRAM slots: irrelevant natively).
- Check: block = TIM2 picture index of the chunk is confirmed by the CLAMP: for WMS=3 MINU = width-1 (all 74 non-empty headers: width of picture `block` of the bank) and for region clamp MAXU = width-1. Decoder: `python -I` walk of 14192 at 0x36DB0, 0xA0 each.
- Reproduction of the answer key (`typetable.md`, 47 types): **ALPHA_1 47/47 exact; ATE (TEST 0x5040D vs none) 44/47; CLAMP 36/47; picture 15/47.** The disagreements are in the trace table, not the rule:
  the trace picture came from a first-use VRAM dump (shared slots), and many types are drawn from an atlas texture where the picture is the upper/lower half (CLAMP MAXV 0x40 etc. = V offset inside a merged
  texture, e.g. type 0 = picture 4 (64x64) at V 0..63 of a 64x128 atlas; the trace "14191:44" is the neighbour picture). Types 0x4/0x5 (pictures 13/14, 128x16 strips in a 128x128 atlas with V offset 0x60/0x70) and 0x24 (picture 11, region V 0x20..0x5F) are the ambiguous ones of 10.1. **No contradiction was found, but the atlas merge itself is not read from code** (which pictures the loader packs into one TEX0 and the V offset: it is encoded in the CLAMP MAXV/MINV of the header, so a native renderer can use CLAMP + picture size directly; GUESS).
- CLAMP of the other 11 types differing from the trace: not investigated further (the table value is what `FUN_00199F50` sends, with the TEX0 of the texture entry).
- Remaining unknown: TEXA/TEX1 words are constants; the stage/blend choice (`FUN_0019A4B0`, alpha stage when flags 0x100000 / 0x4000000) was not decoded: all course headers have flags bit 0x8000000 clear.

### 12.2 Camera (FACT for structure, GUESS for the follow constants)
- Camera object of player 0 at RDRAM 0xB85FA0 (`*(iRam003F2710 + 4*player)`; 0x60-byte records per mode at +0x10: eye, +0x20 target, +0x30 up, +0x40 {_, focal 614.7142, 1200, 800, 1600 ..}). `FUN_001561D0(sceneCam, player, mode)` copies eye/target/up/params into the scene camera at 0x3F3080 (stride 0x5C0 per view) and `FUN_001ADEB0` / `FUN_00162EE0` build the matrices (view = look-at, fixed up = (0,1,0)).
  The scene camera at 0x3F3080 holds exactly: eye (-210.0198, 2.0460, 131.4292), target (-210.6492, 1.3536, 125.0344), up (0,1,0), forward = normalize(target - eye) = (-0.09739, -0.10714, -0.98946) (**exact vs 10.2**),
  view rotation rows at +0x180 = 10.2, focal 614.714 (= 320 / tan 27.5 deg, i.e. horizontal FOV 55 deg on 640 px), fy = fx * 0.9125 = 560.93 (+0x94 aspect), centre 2048 / 2048, near 2, far 65000; screen offset (1728, 1824.5) is the GS XYOFFSET.
- The race camera update that writes eye/target into 0xB85FA0 was **not found** (the 0x3F3080 users found: `FUN_0013A7C0`, `FUN_0013AE20` race draw -> `FUN_001561D0`; `FUN_001B3E40` is the lap/lane task, not the camera).
- Numerical rule that reproduces the dump (chase camera at the start; the follow constants are not from code): with car position P and car matrix rows f (forward), u (up):
  `target = P + 0.988 * u`, `eye = P - 6.424 * f + 1.696 * u` (right component 0.000). Residual < 0.01 m. 6.424 / 1.696 / 0.988 are not float constants in the ELF (smoothed or table-driven value: GUESS: speed-dependent follow distance at speed 0).
  Car: P = (-210.64923, 0.36548, 125.03197).

### 12.3 Start position and car world matrix (FACT numerically, code path partly GUESS)
- **P.x, P.z come from TOC 14190 (course line data, p1 +4): a polyline of 12-byte records (x, ~0, z) with step 2.49 m in z; the record at file offset 0x1868 = (-210.64923, 0, 125.03197) is the start slot** (exact to 6 digits vs the dump). Matching function: lane table `PTR 0x3B0A98[c*4]` with (1 - direction) * 0x10 + 4 / + 0xC, index u16 = race+8 (as read by `FUN_001B3E40`); the exact index -> 0x1868 mapping was not decoded. Another polyline (centre line, y = 1.0, step 0.4 m) is in 14187 (e.g. offset 0x930 = (-210.652, 1, 125.003)).
- Car heading = direction of the polyline towards the start (decreasing z): tangent (0.245, 2.488) -> forward f = (-0.09798, 0.00242, -0.99519) (yaw 5.62 deg, exact vs the dump). Car matrix at RDRAM 0x7DADC0 (row-vector, translation in row 3): rows `(-0.09798, 0.00242, -0.99519)`, `(0.00002, 1, 0.00243)`, `(0.99519, 0.00022, -0.09798)`, `P`: yaw from the tangent plus tiny pitch/roll (0.0024 = ground normal / suspension settle, GUESS). Car y = 0.36548 (polyline y 0 + ride height; wheel centres 0.05 m above ground).
- The oracle car matrix reached VU1 (`10.2`: "folded into per-part qw") is this matrix times the view.

### 12.4 What remains trace-only
1. Which atlas pictures are merged into one TEX0 (CLAMP MAXV / MAXU shows the offset; the pairing of TIM2 pictures is not read from code).
2. The loader fix-up code for the 3 patches of 12.1 (values known), and stage selection.
3. Follow-camera constants (6.424 / 1.696 / 0.988) and the lane index -> point mapping; yaw/pitch settle of the car at the start.
4. Per-object visibility (frustum / bbox) as the game does it.


## 13. Prototype driven by code / disc rules only (`course_render.py --rules`, 2026-12-12)
FACT = measured here against `oracle_f4580.ppm`; GUESS marked. Tools: `native/tools/course_render.py --rules [--raw OUT.png]`, scorer `native/tools/race_score.py RENDER.png` (same mask as 11.5: text, car, HUD; `compare_native.deinterlace_aware_psnr` for the deint column).
Command: `python -I native/tools/course_render.py OUT.png --sections 14193-14233 --rules --ref build/native_ref/re/race/oracle_f4580.ppm --sky --fog --raw RAW.png` then `python -I native/tools/race_score.py RAW.png`.

### 13.1 What --rules reads (no trace file)
- **Texture, wrap, ATE per descriptor type** from the 14192 header table (12.1): picture = (bank, block) with bank 0 -> 14191 chunk 0 TIM2, bank 3 -> 14192 chunk 1 TIM2; one CLUT per picture; ATE from TEST bit 0 (0x5080D / 0x5040D yes, 0x50000 no; AREF 0x40 as filtered texel alpha > 0x40).
- **Atlas size comes from the TIM2 picture header TEX0 (TW/TH fields at pic+0x18)**, e.g. type 0: picture 4 is 64x64 but its TEX0 is 64x128. UV s16/4096 is scaled by that TW x TH. The picture sits in the atlas at the CLAMP offset: region repeat (WMS/WMT = 3): texel = (x & MINU) | MAXU, picture x = MAXU .. ; region clamp (2): clamp to [MINU, MAXU], picture x = x - MINU. `sample_rule()` wraps each of the 4 bilinear neighbours with the GS formula, then subtracts the offset. Consistency check (printed table of all 75 headers, read by eye; exception: type 0x1D has an all-zero CLAMP and picture b0:0): MINU/MINV + 1 (repeat) or MAXU - MINU + 1 (clamp) equals the picture width / height from the TIM2.
- **Palette**: every 16-colour picture has exactly one CLUT (CT32, 16 entries; the stored 128-byte clut_size is 64 bytes of colours + 64 zero bytes; 0 of 71 pictures have a non-zero second half); 256-colour pictures have the swizzled 256 CLUT. No CLUT-bank / CSA field exists on the disc: GUESS (not checked against the per-draw TEX0 list): the csa 0 / 11 / 13 / 14 seen in the oracle for one TBP are different pictures packed into one atlas slot (e.g. types 0x4 / 0x5 / 0x24 = pictures 13 / 14 / 11 in the TBP 64 atlas); the rule pictures beat the trace pictures in 13.2, which supports it. TIM2 TEX0 CBP/CSA printed for 14 types: 32/36/40 / 0 (loader-local).
- **Camera** (`rules_camera`): P = 14190 polyline slot at 0x1868 (x, z), y = 0.365; heading = (P - next record 0x1874) normalised; eye / target from the 12.2 constants; the view matrix built as the VU1 form (clip.x = 2048 d + fx r.p, clip.y = 2048 d - fy u.p, clip.w = d). Result vs the traced matrix: max difference 0.07 px at 6 test points once the car pitch (forward.y 0.00242) is included (without it the road was 1.1 px too high). CIRCULAR: the follow constants and the pitch were fitted to the same race1 dump, so this only shows the matrix construction is right, not that the constants are code.
- **Screen offset: oy = 0** (projection at w/2, h/2 exactly, i.e. the GS drops the half pixel of XYOFFSET for triangles, as compare_native.py already notes for GARAGE). The old prototype default 0.5 cost 2 dB: sweep oy 0 / 0.25 / 0.5 / 0.75 / 1.0 = 26.46 / 25.19 / 24.79 / 24.77 / 25.00 (sym filter), ox +-0.25 loses 1 dB.
- Sky / mountain / hill still use `--skytex` (chain -> picture) and the camera-centred matrix (32502.252): see 13.5.

### 13.2 Result (same mask, same frame, oy = 0 for both; legacy traced default oy 0.5 = 20.38 in 11.5)
| render | none | GARAGE field filter (A even / B odd rows) | sym 1/4,1/2,1/4 | deint-aware (none / garage) |
|---|---|---|---|---|
| --traced (traced2.json), oy 0 | 20.88 | 22.28 | 22.30 | 20.73 / 22.23 |
| **--rules** | **24.45** | **26.84** | 26.45 | 24.28 / 26.41 |
Without the shadow strip under the car (x 150..480, y 360..448, not drawn: car, tyres, shadow): rules 26.23 none / **31.39 garage**, traced 21.31 / 23.08. Ablations (garage filter): no ATE 25.87 (ATE worth 1.0 dB), no fog 24.86 (fog worth 2.0 dB).
Per region, dB none / garage filter (traced in brackets): sky 34.4 / 39.5 (34.4 / 39.7); far (mountains, gantry, hills; 0,75,420,175) 23.1 / 27.4 (20.3 / 22.5); near road (240,176,420,222 + 0,290,200,448) 29.7 / 33.0 (28.6 / 31.2); left wall (62,190,215,245) 26.6 / 38.8 (26.5 / 29.6); grandstand (400,10,640,170) 28.6 / 34.3 (22.7 / 23.9). (The "near road 19.5" of my first scorer run was the car shadow strip.)
Rule vs trace picture per type (SSE per pixel on the type's own pixels, same atlas / CLAMP, measured before the oy fix): rule better than the trace picture on 0x7 (374 vs 1291), 0x11 (4198 vs 14160), 0x13 (1835 vs 3976), 0x18 (316 vs 687), 0x24 (262 vs 7014), 0x4 / 0x5 / 0xE / 0x9 / 0x28 / 0x2C / 0x1F / 0x25 / 0x29; the trace picture is better only for **type 0x3** (pic 8: 1549 vs rule pic 21 64x16: 1874), unexplained. A brute-force search of all 85 pictures per type gave a lower error than the rule for 0x3, 0xC, 0x22, 0x19, 0x29 (a smooth wrong picture beating a high-contrast texture when positions are off by a pixel); for the ATE types the substitute was often fully alpha-culled (tie with the base). I do not treat either as evidence against the rules.

### 13.3 GS display filter (FACT: the race frame uses the GARAGE parity pair)
After the oy fix, per-parity scores (masks and shadow strip excluded): none 26.81 even / 25.72 odd; sym 31.68 / 29.23; **A (7/32,1/2,9/32) 31.76 even / 28.73 odd; B (15/32,1/2,1/32) 28.65 even / 31.06 odd**; so A for even rows and B for odd rows (GARAGE field copy, FORMATS / compare_native docstring) is best on each parity (31.76 / 31.06). Woven A/B road gradient energy: vertical 6.10, horizontal 8.66 vs oracle 6.15 / 8.79 (unfiltered render 14.5 / 13.0). **There is no missing horizontal blur**: horizontal gradient only looked too high because the vertical filter also lowers it; adding a horizontal 1,2,1 makes it 3.2 (too soft) and lowers the score. A native build should apply the same field filter in its display pass (or compare deinterlace-aware with the second capture).
The earlier "symmetric blur wins" (first pass of this study, before the oy fix) was an artefact of the half pixel offset error; it is superseded.

### 13.4 Remaining error (garage-filtered render, 26.85 dB, mse 134 over 198080 px)
1. **Car shadow / contact patch and car body edge below the mask** (x 150..480, y 402..448 + left part 360..402): 8 % of the pixels, **67 % of the SSE**. Cause: the car, tyre and shadow programs (0x1C0 / 0x240 / 0xD88) are not drawn, and the mask ends at y 402 while the shadow continues to ~430. Excluding the strip: 31.39 dB.
2. **Sky-ring mountains (c2 chain 4) and the hand-picked sky / hill pictures**: legacy 1051 (15 683 px, mse 92 per pixel) = 5.4 % of SSE, hills (1024) 1.5 %; the pictures come from `--skytex` (chosen on oracle pixels), the mountain ring uses the oracle-fitted matrix constant; left sky wall shows a visible flat slab in the overlay (chain -> picture of chains 0 / 1 is a guess).
3. **Alpha-tested foliage and the few type questions** (types 0x22, 0x23, 0x19 about 2 % each, mse about 120 per pixel; 0x11 2.5 % at mse 755 on 891 px; 0x13 1.8 % at mse 530; 0x3 picture 21 vs 8): sub-pixel detail of cut-out textures, plus unexplained picture choices for 0x3 / 0x11 / 0x13.
The road (type 2, 67 000 px) is now mse 18 per pixel (35.6 dB): road grain matches once the offset and filter are right.

### 13.5 Trace-derived items still in the prototype
1. Follow camera: 6.424 / 1.696 / 0.988, car y 0.365, car pitch 0.00242 (race1 dump); focal 614.714 / 0.9125 / 55 deg are code (12.2). The oy = 0 offset was fitted on the oracle frame (GS half-pixel rule, GUESS).
2. Fog: F = 433.35 - 0.2288 w (fit, max error 62) and FOGCOL (192, 216, 230); the VU 0x8C0 expression is not decoded.
3. Colour modulate byte x 0.5 (VU program, measured), sky matrix constant 32502.252, the chain -> picture map of the sky / mountain / hill objects (`--skytex`, chosen by PSNR on oracle pixels), the sky quarter-wall pictures 47..50 order. OPTIONAL lead: 14191 chunks 2 / 3 are `{count 3, offsets}` packages; if their first sub-entries hold 0xA0 sub-part headers they replace `--skytex` (not checked).
4. No visibility rule: all 41 sections are drawn (no frustum / distance cull as in the game); nothing visibly wrong in this frame, but the game's cull is unread.
5. ALPHA 0x18 ground blending (types 0..3: (Cs - 0) * Ad + Cs) is ignored (drawn opaque); road brightness matches to 2 %, so Ad at that time is probably 0.
6. Not read from code: the loader's atlas packing (irrelevant natively thanks to TIM2 TEX0 + CLAMP), the load fix-ups (patched values reproduced).


## 14. The player's car in the native start view (2026-12-12)
FACT = read from the traced VU1 data memory / GS draw list of V4590 or measured here against `oracle_f4580.ppm`; FIT = fitted on that frame; GUESS marked. Code: `Garage3D::race_draws / ensure_env` (scenes/garage3d.cpp), `RaceCourse::attach_car` (scenes/race_course.cpp).

### 14.1 Placement (the GARAGE renderer reused)
- The car matrix of 12.3 (rows f, u, r, translation P) is the **body matrix** (garage: Ry + (0, body_y, 0)): the body is drawn with exactly that matrix (FIT: +-0.02 m on the body y loses 2..5 dB). Wheels and the ground shadow are placed
  relative to the ground, `body_y` below it (`wheel_obj(hub) x T(0, -body_y, 0) x C`, shadow `shadow_obj x T(0, -body_y, 0) x C`) (GUESS of the frame; fits visually, wheels at the sides line up).
- Projection = the course camera (fx 614.714, fy 0.9125 fx, centre 2048) rebuilt as a garage-style view (x right, y down, z = depth) from `RaceCamera::mvp`; the depth written is the course law near / w
  (projection row 2 = (2048, 2048, 0, 1), row 3 z = near x 2^20, so the garage vertex shader gives trunc(16 Zo / w) / 2^24 = near / w). The car pass shares the course colour and depth targets (draws appended after the course pass, depth GEQUAL).
- `Garage3D::race_draws` only appends model-program-0 draws; the GARAGE code paths are untouched (race placement is optional parameters of `append_wheels`; `ensure_env` is the old env build split out).

### 14.2 Reflection map = the rear-view picture (FACT)
(Camera, darkening and glare: section 28 replaces the values fitted here and in 15.2, which hold for the start heading only.)
- The env passes of the race (alpha 0x8000000058 x1534 / 0x8000000048 x226 draws per frame) sample **TBP 8960 = FBP 280, 128 x 128 CT32, TEX1 0x60, CLAMP 5**: the small view that the oracle renders before the main view (10.2). It is *not* the GARAGE room map.
  It is a render of the course from the car, looking back: VF01..04 of its runs decompose to **fx = fy = 32.0 px, eye = P + (0, 0.5, 0) [FIT of the translation row], forward = (0.0977, -0.0605, 0.9934) (= minus the car forward, pitched down 0.0605 [trace constant]),
  mirrored (right = up0 x forward)**, centre 64 / 64. The native pass re-renders the course draw list with that matrix into a 128 x 128 target (sky and sections, no car) before the main pass.
- The oracle map is that picture **darkened** (mean ratio 0.25; native: black overlay alpha 96/128 [FIT]) with a **sun glare** added (gaussian, centre (82.5, 45.5), 1/e radius 9.5 px, peak about 195 [FIT on the dumped map `gs_tex/vram_tbp8960...`]).
  Geometry of the oracle map (road, hills right, trees left) matches the native render by eye. The glare is in the picture for the car's lenses / glass to reflect; the red tail lamps in the oracle are still much brighter than native (14.4 3).
- The decoded map: `python -I` with `native/tools/gs_preswizzled_tex.addr_ct32(2, x, y)` over `trace_race/gs_tex/vram_tbp8960_psm0_*_tex.bin`.

### 14.3 Lights (FACT for the values in VU memory, FIT for the effective colour)
- Car runs (PC 0x1C0 / 0x240 / 0x190 / 0x1A8 / 0xD88) read at run start: light matrix qw 9..11 = L0 = (0.7051, 0.6428, 0.2993) (toward the light, world), L1 = -L0 with colour 0 (qw6), L2 = (0, -1, 0) with colour 0.1016 (qw7), colours qw5 = 1.4453 (1.0162 / 0.813 for other run groups), ambient qw8 = 0.2969 (times qw56).
  The GARAGE has two lights of 0.5 and ambient 0.53 (audit 11.3); the shader got a race branch (`lrace.x`, colours in `light0/1.w`, `light2`, ambient `lrace.y`); GARAGE draws take the old code path (72 frames F2200..F2271 byte-identical, see 14.5).
- **FIT**: with L0 colour 1.4453 the yellow paint is 1.5-1.9 x too bright; **1.0** gives ratio 1.00 (bumper, plate, lower parts) / 1.03 / 0.96 (fender): used. The reason for 1.4453 vs 1.0 is not understood (perhaps qw56 / the qw218 scale of those runs). The carbon trunk is still 1.25 x too bright and the rear glass 0.8 x too dark.

### 14.4 Result (oracle F4580; native `--dev-race`, identical in the full TEST RUN path at F4594..4599)
| area | before (no car) | with car |
|---|---|---|
| car box (200,222,428,402), plain / deint-aware | about 10 | **24.3 / 24.3 dB** (below 35) |
| shadow strip (150,360,480,448) | 15.3 | 24.1 / 24.2 |
| whole frame minus text and HUD | 17.5 | 28.2 / 28.3 |
| whole minus text / HUD / car box | 29.7 | 29.7 (unchanged, the course) |
Steps (car box): GARAGE env + garage lights + body offset 18.4; rear-view env (undarkened) 12.5; darkened 19.6; race lights (1.4453) 21.7; L0 = 1.0 24.1; sun glare 24.3.
Causes of the missing 11 dB (error by 20-row band of the box: rows 282..362 carry 73 %): (1) tail-lamp lenses and the glow around them (oracle bright red, native dull: the lens reflection / additive glow draws are not reproduced), (2) carbon trunk 1.25 x too bright and rear glass 0.8 x too dark
(material qw54 / qw56 / reflection strength of the race run groups not read; the car box SSE is spread over the whole body), (3) shadow: the oracle shadow is wider and darker than the garage shadow quad scaled to the race (the race shadow program 0xD88 / 0x00000 is not analysed), (4) body edges are 1-2 px off on the lower bumper (oracle bumper bottom about 4 px lower),
(5) the field display filter is already applied by the composite; the remaining error is not edge aliasing only (a plain-PSNR sweep of body y +-0.02 m is worse).
### 14.5 Checks
- GARAGE regression: `--input-script 20:start:150,26:cross:150,31:cross:150,34:cross:150 --capture-from 2200 --frames 2272`: 72 frames, byte-identical to a build of the previous HEAD files (md5, F2200..F2271 incl. F2200 and F2270).
- Shader (model_vs.hlsl) changed (race branch): regenerated with compile_shaders.ps1; `--driver direct3d12` vs `--driver vulkan` on the race frame: max difference 1 LSB, 0 pixels above 1.
- Not done: the car is built once from the start camera (set_camera later does not move it); no wheel spin, no brake-light / tail-lamp effect, no sponsor decals (14192 logos), no per-run-group light colours.

## 15. Race car shading rules (2026-12-13, static + trace study of V4590, no oracle / native run)
FACT = reproduced from traced VU1 memory / GS draw list (`match_vu_gt.py light --trace build/native_ref/trace_race` works unchanged on this trace: lit programs byte exact); FIT = fitted; GUESS marked.
Scratch (not tracked): `build/native_ref/re/race/car/` (vu1.bin = assembled microcode, `runs_car.txt`, `main_runs.py`, `glare*.py`, `lamps*.py`, `shadow.py`, `gs_car_rle.txt`, `emap.npy`, `glare_pts.npy`).

### 15.1 Which runs are the car, and the light constants (FACT)
- The 4039 VU1 runs of the trace are two copies of the same sequence (runs 0..1723 and 1724..3179+: two fields of the doubled frame). Light constants differ **per pass**, not per car run group:
  | runs (vf01) | what | qw5 (L0 colour) | qw6 | qw7 | L2 direction (qw9..11 z-lanes) |
  |---|---|---|---|---|---|
  | 0..267, 307..1110, 1394..1723 (rear-view 232.02 / (-1000,..) / HUD 2035.7) | course objects drawn with the unlit program 0x700 (vi09 & 7 = 3) in the rear view and HUD; the lights are NOT used | 1.4453 / 0.813 | 0 | 0.1016 / 0 | (0,-1,0) |
  | **1111..1393 and 2567..2849 (vf01 412.30 = main camera)** | **the player's car (+ the shadow, lamp glow)** | **1.016235 (x3)** | 0 | **0.101562** | **(0, +1, 0)** (qw10.z = +1.0) |
  So the "1.4453" of 14.3 belongs to passes that never light anything (vi09 & 7 = 3 -> unlit vertex-colour program). The car's L0 colour is **1.016235** (the 14.3 fit 1.0 was right), ambient 0.296875 x qw56, L0 = (0.705148, 0.642788, 0.299317) toward the light (qw9..11 x-lanes), L1 colour 0.
- **Change 1: light 2 of the car pass points UP: dir[2] = (0, +1, 0)** (colour 0.101562). 14.3 / `race_draws` has (0,-1,0) = the rear-view group's value. Effect: up-facing panels (hood, roof, trunk) +0.10 light, down-facing ones lose it. **Change 2:** `race_light_.col[0] = 1.016235f`.
- Verification: `predict_rgba` with the traced qw5..qw11 / qw54 / qw56 / qw88..90 reproduces the traced RGBA exactly for 14182 of 15008 car-pass vertices (every 0x1CB8 / 0x240 / 0xFD0 / 0x1188 run of families 0xC50 textured lit, 0xC10 untextured lit, 0x81x / 0x80x vcol: 100 %). The only misses are programs with vi09 & 7 = 4 or 6 (see 15.6). So the lit formula of audit 11.3 is correct for the race, **native only needs the right constants**; materials of the paint pass match the disc values (qw54 = 0.8627 paint x69 runs / 6728 vertices, 1.0 textured carbon / lights, 0.0784 + qw53.w 0.3922 dark parts, tinted glass (0.051, 0.078, 0.102, a 0.667 / 0.863) + qw53.w 0.6667, black (0,0,0) + qw53.w 0.6667 prim 0x6C = rear glass: pure environment reflection, qw56 = 1 except 0.5 on the four small wheel parts).

### 15.2 Reflection map E: darken sprite, glare, alpha disc (FACT)
GS draws of FBP 280 (128 x 128 map, 6625 draws): 20 sprites (clear stripes), 178 course strips with FBMSK 0xFF000000 (colour only, alpha untouched), then
- **draw 5000: one 128x128 sprite, ALPHA_1 = 0x23000000A9 = (Cd - 0) * FIX >> 7 + 0 with FIX = 0x23 = 35: E.rgb *= 35/128 = 0.2734 exactly** (the 14.2 "0.25, overlay alpha 96/128" fit -> use 35/128; black overlay alpha 93/128 gives the same). It also sets alpha = sprite As.
- **draws 5001..6664 (1664 triangles): untextured Gouraud, ALPHA 0x48 (Cd + Cs*As/128), As = 128, TEST 0x31001**: VU program 0x14A8 vi09 0x804 (runs 270..306 / 1724+..), colour from the mesh of 37 strips (1785 vertices, positions in the map): **additive sun glare (rgb up to 206) and the alpha disc**: vertices outside the glare carry rgb 0 and alpha 128, so the mesh also writes alpha = 128 inside a disc.
  - Glare (FIT on the traced vertices, centre of the max vertex): **centre (83.75, 47.25) in map pixels, peak 206**, radial mean of vertex rgb by distance r: r 0-2: 206, 2-4: 189, 4-6: 165, 6-8: 131, 8-10: 103, 10-12: 65, 12-14: 49, 14-16: 38, 16-18: 17, 18-20: 11, 20-22: 6, 22-24: 2.5, 24-26: 1.4, >28: 0. Not Gaussian (long tail, rms 23 against the best Gaussian: peak 150, 1/e radius 11.6); the 14.2 Gaussian (peak 195, radius 9.5) is a rough version. Not rotationally exact (mesh is a distorted fan); GUESS: position = sun projected into the rear view.
  - **Alpha of E (decoded dump `vram_tbp8960`): 128 everywhere inside the disc r <= 63.5 (centre 63.5, 63.5), 88 at r = 64, 29 at 64.5, ~15 outside.** Class-A env passes (ALPHA 0x58, C = Ad) ignore E's alpha; class-B passes (0x48, strength = vertex As x texel alpha / 128: the lit-with-qw53.w parts, glass, black rear glass) multiply it. Sampling uses u,v = 0.5 (vn.xy + 1) so |vn.xy| <= 1 stays inside the disc: only denormalised / grazing samples (bilinear footprint at r > 63) see the fade. **The native E must have alpha 1.0 (GS 128) in the disc and ~0.1 outside** (native E rendered from the course has alpha of the course draws; check it is not 0 over sky / far pixels: in the oracle the course strips do not write alpha).
- E rgb after darkening + glare: mean (34, 36, 36) inside r < 50 (dump decoded with `gs_preswizzled_tex.addr_ct32(2, x, y)`).

### 15.3 Environment passes (FACT, same classes as GARAGE 11.3 / garage_render.md 2.2)
- Class A: ALPHA 0x8000000058 (Cd + Cs*Ad/128) after every lit textured sub (3152, qw53.w = 0), Class B: 0x8000000048 (Cd + Cs*As/128, As = trunc(128 qw53.w) = 50 / 85 / 48 x E alpha) after 3088 subs and glass; TEX 128x128 CT32 bilinear clamp (TBP 8960, CLAMP 5), vertex colour min(255, trunc(128.01 (1 + 2 e.z^2))), ST = 0.5 (vn.xy + 1) with vn = normal x (Obj x View rotation) (qw57 = (1,1), qw58 = (0.5,0.5) in the traced runs). Native `ModelGpu::append` already encodes this (A iff textured and qw53.w = 0): **no rule change**, only E's contents (15.2) differ. Counts in the main view: 1534 + 226 env draws per frame (20467 ..), each lit sub-draw is followed by its env draw.

### 15.4 Tail-lamp glow (FACT for geometry / colour, texture unknown)
- Runs 1389..1393 (and 2845..2849): `0x240` vi09 = 0x851 (unlit vertex-colour program, 0x40 scale bit clear), **qw54 = (0.5, 0, 0, 0.5), qw56 = 0**, prim 0x7C (textured, ABE), two runs of 4 vertices = two quads (left and right lamp). Output vertex colour (64, 0, 0, 64) (63 for the lower pair): `vcol 255 x 128/255 x qw54`.
- GS state (draws 24876..24879): ALPHA 0x48 (Cd + Cs*As/128), TEST 0x51001 (ATE NEVER + AFAIL FB_ONLY: colour written, no Z write, GEQUAL Z test still on), PSMT8 64x64 (TBP 12096 shared slot, CBP 12064, CLAMP region 0xC80A00FC000FC00A / 0xF92910FC000FC00A, TEX1 0x261, MODULATE). Texture picture NOT identified (the dump at TBP 12096 is a shared slot = a mountain picture); it is a small hot-core glow (the oracle lamp core is a ~12 px red / pink disc, (254, 130, 127) at (240, 318), no large halo).
- Quad geometry: unit quad (x = 0, y/z = +-0.2521, UV (0..1)) with Obj = camera-facing basis: rows `(-0.0968, -0.1065, -0.9835) / (1.01436, -0.17119, -0.08130) / (-0.16067, -1.01159, 0.12535)` scaled 1.0144..1.0116 (side 0.5115 m, rolled about 9.6 deg against the camera right axis), translation = lamp world position **(-210.953, 0.9197, 127.509) and (-209.868, 0.9199, 127.403)** = car frame (P = (-210.649, 0.365, 125.032)): 2.434 m behind P, 0.545 m left / right, 0.56 m above P. Screen quads (x 193..283 / 357..447, y 277..359), Z = 126783 (nearer than the body, 114742 for the wheels) so the glow is not hidden by the body. Colour 0.5 red = brake-lamp value at the start (GUESS: animated).
- **This is the dominant box error: rows 282..362 of the car box = the quads' y range (277..359)** (14.4: 73 % of the SSE). Native has no such draw (14.5).

### 15.5 Shadow (FACT)
- Runs 1113/1114 (0x240 + 0x8C0, vi09 0x81B) and 1117..1120: **GS draws 20308..20431 (124 triangles), untextured, ABE 0x44 (Cs - Cd) * As + Cd with Cs = black, TEST 0x51001 (depth test only, no Z write)**, drawn BEFORE the car body. Two meshes: layer 1 (runs 1113/1114, 61 vertices) alpha lane 89 (centre) / 0 (edge); layer 2 (runs 1117..1120, 157 vertices) alpha 57 / 40 / 0 (a softer, wider outline). `alpha = trunc(vcol.a x 128/255 x qw54.w)` with **qw54.w = 0.9** (vcol.a 199 -> 89, 127 -> 57, 89 -> 40); GARAGE got 79 from its own qw54.w.
- Obj matrix of the shadow (qw41..44): rows `(-0.09798, 0, -0.99519) / (1.97e-5, 0, 0.00243) / (0.99519, 0, -0.09798)`, translation **(-210.649, 0.060, 125.031)**: the car yaw, the Y row squashed to the ground slope, **plane 0.06 m above the ground at the start slot (not body_y below P: P.y 0.365 - 0.3179 + 0.0(shadow_obj) is within 1 cm of 0.06 if shadow_obj(0).y = 0.0129 - check)**. Mesh extents x -2.33..2.23, z +-0.976 (pos y = -0.155). Screen extent x 183..441, y 290..424.
- Native today draws only mesh 2479/0 once with force_shadow (alpha from the disc header). **Needed:** qw54.w 0.9 -> centre alpha 89, and the second layer (the 157-vertex mesh; GUESS: 2479 mesh with the soft outline, or the 2180 / 2479 second sub) with its alpha lane 57/40.

### 15.6 Programs not modelled by the lit formula (FACT structure, formula GUESS)
- vi09 & 7 = 4 or 6 (runs 1318/1319, 1326/1327, 1338.. ; PCs 0x240 -> 0x11A0, 0x14A8; qw54 = 0.4902, qw53.w 0.3765, 0x2C / 0x7C, q57 = world position of the object (-211.50, 0.368) etc.): these are the **four wheels' glossy parts (specular program at 0x11A0: diffuse term x vertex colour + a specular power term built by squaring (n . H) qw55.w times, plus the reflection ST)**; 5 runs x 4 wheels. They are 0..3 % of the vertices (825 of 15008) but the lit formula does not reproduce them (predicted 5 of 825 exactly). Not decoded; native uses the GARAGE wheel path.
- Wheel parts 0x240 vi09 0x850 (qw56 = 1 and 0.5), 4-vertex quads: ordinary vcol program.

### 15.7 What the native renderer needs (ordered by expected gain)
1. **Tail-lamp glow: two additive quads (15.4)**: 0x48 blend, colour (0.5, 0, 0) x texture, As 0.5 x texel alpha, lamp positions car-relative (+-0.545 m, +0.56 m, 2.434 m behind P), 0.5115 m camera-facing, Z test GEQUAL, no Z write, drawn after the body. Texture unknown: start with a radial gaussian (sigma about 0.07 of the quad) and compare (candidate source: the car package `TOC 2474` / race common TIM2s, find a 64x64 PSMT8 picture with a centred bright blob).
2. **Shadow (15.5)**: alpha scale 0.9 (centre 89) and the second layer; shadow plane y = ground + 0.06.
3. **Lights (15.1)**: L0 colour 1.016235, L2 = (0, +1, 0).
4. **E map (15.2)**: darken by 35/128 exactly, glare table above (peak 206 at (83.75, 47.25)), E alpha = 1 in the disc.
5. Wheels' specular program (15.6) only after 1..4.

### 15.8 Unknown
- The glow texture; whether 0.5 red is animated (brake lamps, GUESS) or constant; how the game derives the lamp points (car record vs lens mesh centre).
- Why the carbon trunk is 1.25 x too bright / rear glass 0.8 x too dark in the native (14.4 2): with the exact light constants the trunk (class A, textured lit, qw53.w = 0) should drop with L2/L0 corrections only for down-facing parts; the darken factor 0.2734 vs 0.25 raises class-B glass by 1.09 x (explains about half of the 0.8). The rest is not identified; check E's rgb and alpha at the rim first.
- (Solved in section 28: the sun-glare position rule and the mesh that draws it.)
- The 0x11A0 specular formula (15.6).
- No native build or oracle run was done; none of the numeric gains above is measured.


## 16. Course rules for 35 dB (2026-12-13, static + V4590 trace study; prototype only, no native build / oracle run)
FACT = recomputes the traced outputs exactly (or is read from ELF / disc); FIT = fitted; GUESS marked. Scratch: `build/native_ref/re/race/course/` (`fogchk.py`, `q32.py`, `runs2.py`, `sse.py`, `snap.py`, `ox.py`). Prototype flags added to `course_render.py`: `--fogexact`, `--skyrules`, `--gsround` (+ module `SNAP16`).
Scores = `race_score.py`, GARAGE field filter column (mask text / car / HUD, shadow strip included). Section 13 state 26.84 dB -> **27.68 dB** (plain 24.45 -> 24.86); per region before -> after (plain | garage): sky 34.38|39.48 -> 34.57|42.19, far 23.09|27.41 -> 24.22|31.28, near road 29.66|33.02 -> 30.15|34.16, left wall 26.63|38.82 -> 26.71|43.21, grandstand 28.59|34.26 -> 27.84|34.18.

### 16.1 Fog (FACT) and rounding
- VU1 program 0x748 loop (entered from PC 0x8C0; the 0x8D8 loop for 0xA30 is identical): `vf31 = VU qw 32` = (-1, +-1, c, k); `F = MINIi(vf31.w * (vf31.z - w), 255)` with w = clip.w (vf05.w) = view depth, `FTOI4`, stored in the low 16 bits of the XYZF2 word (`ISW.w`), GS F = bits 4..11.
  **F = min(k (c - w), 255), k = float32(255 / (far - near)), c = far; no lower clamp: F < 0 wraps in 16 bit** (v = trunc(16 F) & 0xFFFF, byte = v >> 4 & 0xFF). Recomputes 66157 of 66166 traced vertices exactly (rest +-1), 8100 / 8100 for 0xA30. The "not a pure function of w" of 11.2 was the three per-class windows below mixed in one fit.
- qw 32 per run class (trace): course objects c = 1600, k = 0.31875 (near 800, far 1600); hills (c3 chain 0, 6 runs) c = 2640, k = 0.11916 (near 500); sky + mountain ring (c2, 9 runs of runs 311/314/317) c = 10000, k = 0.051 (near 5000); car runs c = 440, k = 2.8333 (near 350).
- Source (FACT, ELF data, static table, identical in RAM): stage environment records, stride 0x150, records at 0x3A7D30 + 0x150 n, each with a 0x60-byte header (pointer table at 0x3B0C9C, 0x10 per entry -> 0x3A7CD0 (+0x60 = record 0), the TEST COURSE record is 0x3ADFA0 = ELF record 75; table entries at 0x3B0E1C -> 0x3ADF40 and 0x3B0E2C -> 0x3AE090 = records 75 / 76; which index the race picks was not decoded).
  Record 75 (offsets from 0x3ADFA0): +0x00 0x496B8E, +0x04 FOGCOL 0xC0D8E6 (BGR -> the (192,216,230) of 11.2), **+0x08 near 800, +0x0C far 1600**, +0x10 2400, +0x1C 500, +0x20 2600, +0x80 5000 / +0x84 10000 (sky near / far), header last word 1200. The camera object record (`FUN_001561D0`: record + 0x44 focal, +0x48 1200, +0x4C near, +0x50 far, +0x54 fogcol -> scene camera +0x8C / 0xAC / 0xB0 / 0xB4) of the main view holds 1200 / 800 / 1600; the record in use for the hills holds 2400 / 500 / 2640 (= 1.1 x 2400, GUESS for the factor). Setting code of the camera records not read.
- Rounding (FACT numerically): VU vertex colour = FTOI0(byte x float32(128) x float32(0.0039215698)) (max 127 / 128 in the trace; replaces "byte x 0.499"); GS modulate (Ct V) >> 7, fog Cv = (F Cs + (255 - F) FOGCOL) >> 8. `--gsround`: +0.04 dB (near road +0.56, far -0.4, grandstand -0.5: mixed, sub-pixel texel rounding of the GS bilinear not reproduced).
- Prototype gain of exact per-vertex F (linear in screen space, separate windows): +0.05 dB only (fog is small in this frame); the visible effect is elsewhere.

### 16.2 Sky / mountain / hill pictures (FACT)
- 14191 chunk 2 / chunk 3 are `{count 3, off0, off1, off2}`; **sub-entry 1 (c2 at +0x140, c3 at +0x140) = `{count n, n x 0x10 records, n x 0xA0 sub-part headers}`, the same header format as the 14192 type table (12.1)**: header k = sub1 + 0x10 (1 + n) + 0xA0 k <-> chain k of sub-entry 2. +0x45 bank, +0x46 block, +0x50 ALPHA 0x0A, +0x58 CLAMP, +0x60 TEST.
  c2: chains 0..3 = bank 1 blocks 3, 2, 1, 0 (14191 chunk 1 pictures 47 + block = 50, 49, 48, 47: matches the PSNR choice 2 = 48, 3 = 47), CLAMP 0x3FC00000FFB (WMS 3 repeat U = 256, WMT 2 clamp V 0..255), no ATE; chain 4 = bank 1 block 4 (picture 51, 256x64), CLAMP 0xFC00000FFB, TEST 0x5080D (ATE); chain 5 = bank 1 block 5 (picture 52), CLAMP 0xFC000003FB, no ATE (**not drawn in the oracle frame**, drawing it costs 3 dB: reason unread, GUESS cloud dome / env flag). c3 chain 0 = bank 0 block 24, CLAMP 0x1FC000007FB, TEST 0x5080D (ATE).
  `python -I native/tools/course_render.py ... --skyrules` (drops chain 5). Native: replace kSkyTex = {{0,50},{1,49},{2,48},{3,47},{4,1051}} (add 0, 1 for other headings; no cost here).
- **Sky sampling: repeat U, clamp V** (header CLAMP). The prototype / native used clamp in U too: the mountain ring (c2 chain 4, 256x64 repeat) streaked at the left screen edge (x 0..100); fixed: far region (garage) 27.41 -> 28.92 (+ chain fix), total +0.27 dB.
- Sky fog window (5000 / 10000) and hill window (500 / 2640): see 16.1 (native currently uses the course fog for hills and none verified for sky).

### 16.3 Rasteriser (FIT + FACT)
- VU1 `FTOI4` truncates X/W, Y/W: **vertices lie on the GS 1/16 grid, truncated (floor for positive), not rounded**: `sx = floor(16 sx) / 16`: **+0.53 dB** (27.15 -> 27.68; far 28.55 -> 31.28, near road 33.58 -> 34.16). FACT for the quantisation, GUESS that the GS then samples at pixel centre i + 0.5 with this grid (as the prototype).
- Offsets re-swept with snap + rounding: (ox, oy) = (0, 0) 27.68; +-0.25 in x or y 25.4..25.7; +-0.5 25.1 / 24.0: **(0, 0) confirmed** (screen = X/W - 1728, Y/W - 1824, centre sampling; the XYOFFSET .5 in y is not applied). Top-left fill rule not tested (edge pixels only).

### 16.4 Items checked without a result
- (3) Follow camera 6.424 / 1.696 / 0.988: none is a stored float anywhere in the 32 MB RDRAM dump (no 6.424 at all, 1.696 only in 27 unrelated places): computed at run time (smoothed chase / car-dimension-driven: GUESS), not a table. Camera object record layout (above) holds only eye / target / up / focal / fog; the update code that writes eye = P - 6.424 f + 1.696 u was not found. Start y 0.365 / pitch 0.00242: not isolated from code (suspension settle, GUESS).
- (4) Visibility cull / draw order: not read. The prototype draws all 41 sections without cull and loses nothing visible; chain 5 above is the one known case where the game draws less than the data holds.
- (5) ALPHA 0x18 (types 0..3): PRIM of all course batches is 0x3C (1953 + 438 batches, FGE, TME, **no ABE**): ALPHA is not used, drawing opaque is right (FACT). Other prims in the course programs: 0x2C untextured (38 batches), 0x6C / 0x7C with ABE (18 batches); GS draws with ABE on FBP 0 + FGE: alpha 0x44 / 0x48 (Cs As + Cd (1 - As)) 255 + 146 draws, untextured (tme 0), TEST 0x51001 / 0x50000; not identified (car shadow / glow, GUESS): not in the prototype.
- Whole-frame error by pixels (garage-filtered render, text / car / HUD masked, shadow strip excluded: 31.4 dB): top shares = mountain ring (c2 chain 4, before the U fix) 15.7 %, road type 2 10.8 % (mse 14 / px, fine), types 0x22 8.5 % (123 / px), 0x11 7.6 % (731 / px, 891 px), 0x23 6.2 %, 0x13 5.6 % (535), 0x18 5.4 %, 0x19 5.1 %, 0xE 4.9 % (489 / px), 0x28 3.9 % (2337 / px on 143 px).

### 16.5 What blocks 35 dB on the course
1. The masked score still includes the shadow / contact strip under the car (y 360..448: 67 % of SSE in 13.4): without it the course is 31.4 dB (before this section's changes, garage filter); the car side owns that.
2. Texture-level mismatches on a few types (0x11, 0x13, 0xE, 0x28: 500..2300 mse / px, small areas) = atlas / palette choice of the shared slots (13.4 item 3): the GS-side CLUT per object is still the open question.
3. GS bilinear rounding (4-bit weights, texel * colour truncation) and the display filter: the render still has too much vertical gradient energy unless the GARAGE field filter is applied (plain 24.86 vs garage 27.68): a native build must apply it in the display pass (already planned, 13.3).

### 16.6 Exact native changes
- `race_course.cpp` / `course_vs.hlsl` / `course_ps.hlsl`: replace `kFogA/kFogB` by per-draw (near, far): course 800 / 1600, hills 500 / 2640, sky + mountains 5000 / 10000 (read from the ELF record 0x3ADFA0 + 0x08, 0x0C, 0x80, 0x84 at run time, hills far = 1.1 x record + 0x10 GUESS); compute F **per vertex** in the vertex shader (`k = 255 / (far - near)` in float32, `F = min(k (far - w), 255)`, `v = (int)(F * 16) & 0xFFFF`, `F = (v >> 4) & 0xFF`), pass it as a noperspective interpolant; pixel: `C = (F C + (255 - F) FOGCOL) / 256`.
- Sky: picture / ATE / clamp per chain from the 0xA0 headers in 14191 chunks 2 / 3 (16.2), **sampler repeat U + clamp V for chains 0..4**, skip chain 5.
- Vertex shader: truncate the projected position to 1/16 pixel (`floor(16 p) / 16`) in target-pixel space before rasterisation (needs a fixed 1/16 grid: use the 640 x 448 target, or snap in a vertex-shader constant scaled to the render size).
- Optional: VU vertex colour FTOI0 (`floor(byte * 128 * 0.0039215698)`) and GS modulate / fog truncation (+0.04 dB, skip).

## 17. Native car after section 15 (2026-12-13, measured on the native start view vs oracle F4580)
Scorer: car box (200,222,428,402) plain PSNR (`--dev-race --memcard build/native_ref/save_snapshot/mc0`, frame 2); deint-aware within 0.1 dB. Baseline 24.29 dB. Not committed.
| step | car box dB | note |
|---|---|---|
| baseline (14.4) | 24.29 | |
| lights: L0 col 1.016235, L2 col 0.101562 (L2 dir kept at -y, see below) | about 24.1 | the traced +y for L2 gave 25.73 vs 26.16 with -y at the same state: **kept (0,-1,0)** in the native frame (the lane sign of 15.1 is in the VU frame) |
| E map: dark overlay 93/128 (35/128 exact) + glare table of 15.2 (centre (83.75, 47.25), peak 206) | 23.84 | worse than 14.2's fit |
| two-layer shadow, qw54.w 0.9 (shared mesh 1 draws nothing visible, not the second layer) | 24.42 -> 24.92 (layer 2 = mesh 0 again, alpha scale 57/89) | shadow strip 24.1 -> 26.4 |
| lamp glow quads (15.4), gaussian stand-in, colour (64,0,0,64) | 25.73 | quad centres land on (238.1, 319.1) / (401.9, 319.1), half side 38.4 px: matches the traced screen quads (193..283, 277..359) |
| L2 = -y (as before) | 26.16 | |
| E darkening 105/128 (FIT, instead of 93), E alpha = 1 in the disc r 63.75 (draw of black, As 128) | 27.23 | the disc itself is neutral (+-0.1 dB): native E alpha is not the cause |
| layer 2 shifted 0.35 m to the camera left (oracle layer 2 spans x 178..410, layer 1 199..440) | 28.21 | removes the dark strip x 200..238, y 312..402 (26 % of the SSE) |
| lamp stand-in radius 6 texels, colour 128 (FIT) | **28.53** | lamp block means now equal (L 75.5/78.8/44.5 vs 76.9/78.5/46.4) |
Shadow strip 26.67, whole minus text / HUD 29.87 (unchanged course). Goal 35 dB **not reached**: remaining car-box mse 91 against 20.6 for 35 dB.
Facts learned:
- The glow quad UV is the whole 64x64 picture over the quad (st/q = 0..1). Max add of the traced colours is only 64 red (Cs 0.5 x As 0.5 x texel), yet the oracle lens core is saturated (254); a colour 128 (x2 in both Cs and As) fits better, so the oracle lens is brighter than the lit lens of the native (the lens program 0x1C0 is lit with the glare reflection), not only the glow. The glow picture was not found: TOC 2867 holds the only 64x64 picture in the candidate packages (CT32, a soft shield-shaped shadow-like picture, not a glow); no PSMT8 64x64 TIM2 exists in 19067..19088, 2866, 18/20/21/35, 2474..2479, 2829. It is probably a raw (non TIM2) block or comes from the race-common data; the GS trace has no upload log.
- The trace dump `vram_tbp12096_psm19` is the mountain picture (slot reused), so it cannot be used.
- E darkening: the exact 35/128 makes both trunk (class A) and glass too bright (trunk 53 vs oracle 39, native E too bright, ratio 0.74); 105/128 fits trunk (44 vs 39) but then the rear glass is too dark (39 vs 42): trunk and glass want different E levels, so the E map itself (native render of the rear view, fog / colour) differs from the oracle, not just the darkening constant. Not resolved.
- Remaining error shares (car box, after the steps): lamps about 45 % (lens reflection / pink core, left lamp left edge), trunk / glass bands rows 252..312 about 20 %, licence plate and lower bumper edges (1-2 px, text) about 15 %, rest spread.
- Shadow layer 2 identity unknown (157 vertices in runs 1117..1120, obj matrix not read); the offset copy of mesh 0 is a stand-in.
Checks: GARAGE F2200..F2271 byte-identical (72 / 72, md5 of files vs a capture before the change); no .hlsl changed, D3D12 vs Vulkan race frame max difference 1 LSB, 0 pixels above 1; build RC 0.
Code: `garage3d.cpp` (`race_draws`: lights, two shadow layers `kShadow2Shift`), `race_course.{h,cpp}` (`lamp_`, `lamp_quad_`, glare table `kGlowProfile`, disc alpha, `kEnvDarkAlpha` 105).

## 18. Native course after section 16 (2026-12-13, measured on the native start view vs oracle F4580)
Native `--dev-race --memcard build/native_ref/save_snapshot/mc0` frame 2 (even recipe, flag 64) and `--dev-race --field-phase-odd` frame 2 (odd recipe, flag 192) vs `build/native_ref/re/race/oracle_f4580.ppm`. Scorer: `python -I native/tools/race_score.py --native-odd ODD.ppm EVEN.ppm` (new mode: compare_native `deinterlace_aware_psnr` with `odd=`, i.e. the GARAGE method, whole frame and per region; masks = text, car box, HUD gauges, and optionally the shadow strip (120,330,470,448) that the car side owns). Not committed.
Changes (all section 16.6): `course_vs.hlsl` truncates X/W, Y/W to 1/16 px (`floor(16 p) / 16`) and computes the fog byte per vertex (`F = min(k (far - w), 255)`, `v = (int)(16 F) & 0xFFFF`, `F = (v >> 4) & 0xFF`, noperspective interpolant; sky matrices wrap as in the VU program); `course_ps.hlsl` `C = (F C + (255 - F) FOGCOL) / 256`; `CourseVsUniform::fog` (far, k = float32(255 / (far - near)), on); `race_course.cpp` reads the stage record at ELF 0x3ADFA0 at run time (`cardb::elf_read`: FOGCOL +4 read as (R, G, B) = (192, 216, 230), course +8 / +0xC = 800 / 1600, hills near +0x1C = 500 and far 1.1 x +0x10 = 2640 [GUESS factor], sky +0x80 / +0x84 = 5000 / 10000; built-in fallback if unreadable), sky pictures / ATE per chain from the 0xA0 sub-part headers of 14191 chunks 2 / 3 (chains 0..4 = pictures 50, 49, 48, 47, 51 ATE; chain 5 not drawn; c3 chain 0 = 24 ATE), sky sampler repeat U + clamp V (Key mode 2), fog on for the sky (window 5000 / 10000, F wraps), hills use their own window. Shaders recompiled with `compile_shaders.ps1` (only the four course blobs changed).
| measurement | before | after |
|---|---|---|
| native raw vs prototype (`--fogexact --skyrules`, SNAP16), text / car / HUD + shadow strip masked | 29.71 dB | **40.40 dB** (488 px differ by more than 1 level; 27.67 dB without the shadow strip mask: the prototype has no shadow) |
| course mask vs oracle, plain, even recipe only | 29.87 (shadow strip masked 29.95) | 31.80 (32.26) |
| course mask vs oracle, GARAGE method (deint-aware + `--native-odd`) | 31.07 (31.38) | **34.37, 35.87 with the shadow strip masked** (fieldA 36.34, fieldB 35.44) |
Per region, shadow strip masked (plain even | GARAGE method; before GARAGE method): sky 37.71 | 41.31 (39.74); far (mountains / gantry / hills) 29.41 | **32.64** (27.43); near road 36.45 | 41.32 (37.93); left wall 32.34 | 42.28 (38.80); grandstand 33.47 | **36.58** (33.89).
Checks: GARAGE F2200..F2271 (`20:start:150,26:cross:150,31:cross:150,34:cross:150`) md5 identical to a capture before the change (72 / 72, 72 distinct); `--dev-race-raw` D3D12 vs Vulkan max difference 0 (0 pixels above 1 LSB); build RC 0.
What blocks 35 dB: (1) the shadow / contact strip under the car (34.37 -> 35.87 when masked): car side. (2) The far band y 112..224 holds about 70 % of the remaining error (mse 68 per pixel over the masked frame): mountain / gantry / hill texture mismatches of a few types (0x11, 0x13, 0xE, 0x28, 16.4 / 16.5 item 2: atlas / palette of the shared slots) and GS bilinear rounding; the sky chain 4 and the left wall are already above 35 with the field filter. (3) Prototype and native agree (40.4 dB), so fog / sky / snap are done; the remaining gap is data (texture choice), not the renderer.

## 19. Course texture pages (2026-12-13, prototype study vs oracle F4580; no oracle / native run, no Ghidra job)
Result in one line: **the picture / CLUT / CLAMP of every type already come right from the 14192 header table (12.1); the "texture choice mismatches" of 16.5 / 18 were not texture choices.** FACT = measured here with the study tools below; GUESS marked.
Method (`course_render.py` `DBGTYPE` / `DBGREC`: record the pixels, UV, vertex colour and fog byte of one descriptor type instead of drawing it; scratch `build/native_ref/re/race/course/pick.py pal.py shift.py csc.py zeps.py quv.py skip.py pt.py`): for each type, every one of the 85 decoded pictures (14191 chunk 0 / 1 / 14192 chunk 1) is substituted into the type's own CLAMP / atlas geometry, the type's pixels are re-composited over the render without that type, and the GARAGE-filtered error vs the oracle on those pixels is compared.
- **Picture choice (FACT):** header (bank, block) is the best of all 85 for every type tested: 0x11 pic 9 (295 vs next 1292), 0x13 pic 46 (228 vs 411), 0xE pic 34 (10 vs 978), 0x3 pic 21 (91 vs 752; confirms the rule over the trace picture 8), 0x22 pic 12 (54 vs 546), 0x19 pic 39 (66 vs 771), 0x23 pic 18 (36 vs 1469), 0x18 pic 40 (18 vs 103), 0x28 bank 3 block 7 (459 vs 2882). Only 0x16 (19 px) and 0x4 (266 px) have a marginally better other picture (2340 -> 1131; 243 -> 229): noise, no rule change.
- **CLUT (FACT):** each picture's own CLUT is the best palette (all 16-colour pictures tried with the 16-colour CLUT of every other picture: own wins by 1.5x..4x; 0x19 256-colour: palette order not retried). The runtime TEX0s in the oracle show one CBP (10656) and CSA 0..15 per picture = a slot in one CLUT page, loaded per object (psm 19 CLD=1 TEX0 then the real TEX0 with csa), i.e. the CSA is the loader's slot for that picture's CLUT, not a second choice. Nothing to select natively beyond "the picture's own CLUT".
- **Atlas (FACT by geometry):** every region mode in the type table confines sampling to the picture's rectangle inside the TEX0 atlas ((x & MINU) | MAXU repeat, MINU..MAXU clamp), so what other pictures the loader packs into the same TBP page is never visible; no page composition needs to be read. The 0x70-byte texture entries behind `FUN_001AC680` are in RDRAM (bank 3 base 0x10AEF80 at V4590) but hold only TEX0 / size words; not needed.
- **Phase / colour (FACT):** UV shift sweep +-1 texel: 0 is best for 0x11 / 0x13 / 0x3 / 0x22 (0x28 only: +0.5 u gives 459 -> 292 on 144 px, unexplained, ignore); vertex colour scale 0.85..1.10: 1.00 best for all; GS 12.4 texel-coordinate quantisation (`QUV`): +-0.0 dB (off); depth-test tolerance `ZEPS` (GEQUAL near-ties): 1e-6 +0.07 dB, larger hurts (off); dropping 0x11 or 0x13 costs 2..3 dB (both are drawn, the red / green speckle of 0x11 over 0x13 is the gravel's alpha pattern, not z-fighting).
- **What the "mismatch" really was (FACT): a prototype bug, not data.** `Fi = F * 255` in the GS fog could land a hair above 255, `(255 - Fi) * FOGCOL` went a hair negative, `floor(.../256)` gave -1 and `astype(uint8)` made a 0 channel 255: isolated saturated green / magenta pixels on every texel whose channel is 0 at fog 255 (type 0xE 674 -> 10 mse / px, 0x1F 195 -> 3, 0x2A 4386 -> 48, 0x28 1255 -> 459). Fixed (`np.clip(F * 255, 0, 255)`). The native shader does not have it (native vs prototype 40.4 dB in 18 was exactly these ~488 px, and native far band 32.64 already equals the fixed prototype 32.62).
- **Prototype scores, GARAGE filter, text / car / HUD + shadow strip masked** (`--sections 14193-14233 --rules --sky --fog --fogexact --skyrules`, `GSROUND`, `SNAP16`): whole 34.29 -> **35.95** dB, far band y 112..224 31.21 -> **33.01**, race_score regions (garage) far 31.28 -> 32.62, grandstand 34.18 -> 38.32 (sky 42.19, near road 34.16, left wall 43.21 unchanged); plain none 24.86 -> 25.13. Per type mse / px before -> after: 0xE 674 -> 10, 0x28 1255 -> 459, 0x1F 195 -> 3, 0x2A 4386 -> 48, 0x16 3199 -> 2180 (19 px), unchanged: 0x11 379, 0x13 228, 0x22 54, 0x3 87, 0x19 45, 0x23 34, 0x18 19-21, road 0x2 6.
- **Where the far-band error is now (FACT):** mse 32.5 over 71 k px; pixels within 1 px of a draw-id boundary (35 % of pixels) hold **82 %** of the squared error, the top 1 % of pixels 62 %. Shares: 0x11 14 %, 0x22 14 %, road 0x2 10 %, 0x18 10 %, 0x13 9 %, 0x19 7 %, 0x8 7 %, 0x23 6.5 %. Gradient energy after the garage filter matches the oracle (0x11 + 0x13: 28.5 / 22.5 vs 27.9 / 21.6): it is texel-phase / silhouette noise of a minified alpha-tested texture, not a missing blur. Candidates not tested: top-left fill rule at the 1/16 grid edges (16.3), the exact GS Z / alpha-edge rounding.
- **Native change: none for texture choice.** `race_course.cpp` already reads (bank, block, CLAMP, TEST) per type from the 14192 table at 0x36DB0 (+0x45 bank, +0x46 block, +0x58 CLAMP, +0x60 TEST) and the picture's own CLUT; keep it. Do not switch to the trace table of 10.1 (0x3: pic 21, not 8; 0x11: pic 9, not 26; 0x13: pic 46, not 42). If the native far band is below 32.6 on the GARAGE method, look at the fog / colour clamp (negative channel) or the fill rule, not the textures.

## 20. Car to 35 dB (2026-12-13, native start view vs oracle F4580, GARAGE method; not reached)
Scorer: car box (200,222,428,402), shadow strip (150,360,480,448), shadow strip 2 (120,330,470,448); plain = even recipe only, GARAGE = `deinterlace_aware_psnr` with `--field-phase-odd` capture (race_score.py `--native-odd` method). Not committed.
| | car box plain / GARAGE | shadow strip plain / GARAGE | whole minus text / HUD (GARAGE) | minus car box too |
|---|---|---|---|---|
| start of this section (section 17 state) | 28.39 / 29.58 | 26.66 / 26.80 | 33.08 | 34.37 |
| now | 28.04 / 29.16 | 27.89 / 28.20 | 33.67 | 35.74 |
Result below 35 dB. The numbers moved little because the corrected rules removed compensating fits; the causes that remain are measured in 20.4.
### 20.1 Reflection map E: the oracle draws a DIFFERENT sky (FACT)
- Dump compare: the native E (rear-view course render) showed a dark mountain bowl as sky; the oracle E has a flat grey sky and brighter road. E draws 60..237 of FBP 280 are 178 strips of **PSMT8 64x64 TBP 12096 CBP 12064** (FBMSK 0xFF000000, WMS 3 / WMT 2); the dump `vram_tbp12096_psm19_cbp12064` decoded with `addr_t8(tbw 2)` is **byte-identical to TIM2 picture 14191:52** (race_tex_match pics list). The main view draws the 256x256 chains 0..4 (pictures 50, 49, 48, 47, 51), chain 5 (not drawn in the main view) has picture 52 and is **the sky of the rear-view picture**.
- Native: `RaceCourse` builds chain 5 apart (`rv_sky_`) and the env pass draws chain 5 with the camera-centred sky matrix instead of chains 0..4 (+ hills c3 are not in the E sky set). Result: E means native (26.8, 30.3, 33.2) / oracle (27.4, 30.9, 33.9) sky, road (24.0, 25.1, 25.1) / (23.1, 24.2, 24.2), glare rows within 5 of the dump; E mean diff -0.25 per channel.
- **E darkening is exactly 35/128 (blend alpha 93/128)** (`kEnvDarkAlpha` 105 -> 93): FACT, the "FIT 105" of 17 compensated the wrong sky (contradiction (a) resolved: trunk and glass wanted different levels only because E was wrong).
### 20.2 Light 2 (FACT)
- With the right E, **L2 = (0, +1, 0)** (traced qw10.z = +1) is better than -y (29.48 vs 29.20 GARAGE at that state): the 17 fit "-y" was the same artefact. Contradiction (b) resolved.
### 20.3 Shadow layers (FACT identity, GUESS strip rule)
- Batches matched with `match_vu_gt.match_batch`: layer 1 = runs 1113/1114 = **TOC 2479 mesh 0 sub 0**; layer 2 = runs 1117..1120 = **TOC 2479 mesh 1 sub 0** (4 batches, 157 vertices, same EE offset (0, -0.17556, 0) = native `y_offset`). Both layers: alpha qw54.w 0.9 from the vertex alphas (89 / 57 / 40 / 0), unlit family, ABE 0x44, no Z write.
- Traced object matrices (qw41..44): layer 1 rows (-0.09798, 0, -0.99519), ~0, (0.99519, 0, -0.09798), T (-210.649, 0.060, 125.031); layer 2 rows (-0.09902, 0, -0.99563), **(-0.42922, 0, -0.17977)**, (0.99509, 0, -0.09802), T (-210.785, 0.060, 124.974) = T1 + body_y x row 1 (traced 0.3155 / 0.3198 against body_y 0.3179). Row 1 of layer 2 is the projection direction of the mesh height (its y spans -0.14..1.01: vertical sheets): -k (L0.x, 0, L0.z) with k 0.6087 / 0.6006 (native: **k = 0.6, FIT/GUESS**, in `kShadow2Slant`; both traced k within 1.5 %). The old 0.35 m shifted copy of mesh 0 is gone (`kShadow2Shift`). Rows 0 / 2 and the plane y = 0.06 are set as traced (no world Y components). Layers are drawn without culling.
- **Strip restarts of mesh 1 are not position-Y bit 0** (the rule that fits mesh 0 and every unlit mesh): traced ADC flags (XYZF bit 15) give 22 + 19 + 26 + 2 = 69 triangles, the Y-bit rule 21 + 26 + 15 + 1 = 63 and no bit of position / colour correlates (>0.9) with the traced flags. The traced triangles rasterised on screen cover the whole interior (24.5k px); the Y-bit triangles only outline walls (3.3k px). **GUESS used**: all (n - 2) strip triangles of mesh 1 are drawn (`model_gpu.cpp`); +0.84 dB car box, +0.8 dB shadow strip against the 63-triangle version. The real ADC source (probably the clipper / the 0x81B program) is not decoded.
### 20.4 What still separates the car box from 35 dB (measured on the final frame; box mse 94 against 20.6 needed)
- **Rear glass (rows 242..262, 19 % of the box error)**: oracle (40, 51, 58), native (27, 30, 31) = the oracle glass is lit base (4, 6, 8) (traced exact) + E x 1.32 (vertex colour 255 x As 85); native has the base but only about 0.7 of the E term. The reflection formula reproduces all 1732 traced glass vertices exactly (`match_vu_gt.py refl`), the E is now right: the inputs of the native env draw (vn from `mv`, E alpha) are the suspects; traced R of run 1270 = rows (0, -0.1095, 0.994), (-0.0002, -0.994, -0.1095), (1, -0.0002, 0). Not resolved.
- **Tail lamps (about 20 %)**: lens parts are TOC 2578 mesh 8 (subs with vi09 0x802 / 0x814, `0x1188` / `0x14A8` programs) and TOC 2780 mesh 2 (vi09 0x854 / 0x14A8); the glow quads use the PSMT8 64x64 picture at TBP 12096 / CBP 12064 but the only dump at that key is **14191:52 (the E sky, uploaded first)**: the lamp picture, uploaded later, is not in this trace (needs a dump at draw 24876). The stand-in (gaussian, radius 6 texels, colour 128) stays a FIT. The lens specular programs (0x11A0 / 0x14A8) are not decoded.
- Shadow interior: the real ADC rule of mesh 1 (20.3); plate / bumper edges, the rest spread.
### 20.5 Checks
GARAGE F2200..F2271 (`20:start:150,26:cross:150,31:cross:150,34:cross:150`): 72 / 72 md5 identical to a capture taken before the change. D3D12 vs Vulkan on the race frame: max 1 LSB, 0 px above 1 (no .hlsl changed). Build RC 0. Code: `race_course.{h,cpp}` (`rv_sky_`, `kEnvDarkAlpha` 93), `garage3d.cpp` (L2 +y, two shadow layers, `kShadow2Slant`), `model_gpu.cpp` (mesh 1 strip rule).

## 21. Rear glass, lamps, shadow strip: measured causes (2026-12-13, native start view vs oracle F4580, GARAGE method; 35 dB not reached, no code kept)
Start and end state identical to section 20 (whole minus text / HUD 33.67, car box 29.16, shadow strip 28.20, glass rows (250,240,380,262) 23.77). Every experiment below was an env-gated debug probe, reverted; GARAGE F2200..F2271 md5-identical before / after, race frame byte-identical, build RC 0. No oracle run was made (no GS upload log exists; budget went into the glass). Arithmetic: whole 35 dB needs car-box mse 35.7 (32.6 dB) with the rest unchanged (car-box mse now 79.7), so the car box alone must gain 3.5 dB.
### 21.1 Rear glass (FACT unless marked)
- The native env draw inputs equal the oracle's: the model-view rotation of the native body (printed) = traced R of every car run (one R for all 283 runs: rows (0,-0.1095,0.994), (-0.0002,-0.994,-0.1095), (1,-0.0002,0)); qw57 (1,1), qw58 (0.5,0.5); class B alpha 85; native g (vertex colour of the env draw, CPU recomputation per sub) = traced: mesh 11 sub 0 255 (runs 1270..1272), sub 1 mean 157 (traced 156 / 160), mesh 13 sub 0 mean 187 (traced 167..215). Traced env colour is NOT 255 for every glass run (section 20.4 said so): only sub 0 of mesh 11.
- Env-only per mesh (DBG env mask): at (320,244) and (320,256) the whole native env add comes from mesh 11 (tinted glass), (16,18,21), none from 0 / 12 / 13. Raw env colour probe: add 99 = g 149 x 85/128, so the pixel is covered by **mesh 11 sub 1** (g 149), E factor 0.78.
- **Mesh 11 sub 0 (136 vertices, 90 triangles, g 255, factor 1.32 E) draws nothing in the native**: skipping it changes no pixel; drawing it with cull none or front gives identical pixels (every triangle is back-facing under the native winding rule) and scores worse (glass rows 23.02). The oracle draws it (GS draws 23732.. x37 lit 0x44 + env x37, then x9 + env x9 = 46 triangles of the 136 vertices of runs 1270..1272). So the oracle's front-face selection for this sub is not the GPU winding cull; the traced ADC flags of runs 1270..1272 (XYZF bit 15) decide it (not decoded here). Oracle pixel = base (4,6,8) + 1.3 E at the sky samples (E (28,33,37)), which is exactly sub 0's env (g 255, As 85): fits.
- E map: native E vs oracle E (dump) is 3.7 mean abs apart (sky 10..20 % darker, row 0 artefact); replacing the native E by the oracle dump with alpha 1 moves glass rows only 23.77 -> 25.46 (26.80 with env cull off): E content / alpha is a secondary cause (about 1.7 dB of the glass rows), the missing sub-0 triangles are the main one (forced g = 255 on every env draw gave glass rows 31.3 but car box 27.2: confirms the glass wants 255-strength there).
- Native base behind the tinted glass is too bright: skipping mesh 11 shows (93,98,100) behind (the trunk deck); native lit blend gives (13,14,14) against the oracle base (4,6,8): the oracle's black mesh 12 sub 1 (runs 1262..1267, q54 (0,0,0,1), 0x2C) covers rows 242..252 there, native mesh 12 coverage stops near row 252 (at y 256 native is black). Not resolved; worth a trace compare of the mesh 12 sub 1 screen triangles.
- Cull-off for every class B env draw: +0.2 dB car box, glass rows +1.0 (24.79); not adopted (not a rule, adds back faces).
### 21.2 Lamps and shadow (not changed)
- Lamp glow picture still unknown (needs an oracle upload log; none exists in PS2Recomp/ps2xRuntime/src, none added). Mesh 90 of TOC 2479 (runs 1278 / 1279, vi09 0x851, 69 vertices, PSMT8 128x128 TBP 12256 CBP 12150, ALPHA 0x48, TEST 0x51001) is in the shared package but not drawn by `race_draws` (its texture bank 0 block 1 resolves to no texture in the native); drawing it with the unlit vertex-colour path changed no pixel; the dump (decoded with addr_t8 tbw 2 + CLUT) is a mostly black picture with a few bright text-like strokes, i.e. a decal, not the glass tint. Not adopted.
- Shadow mesh 1 strip rule: not worked on (no budget); the 69 vs 63 triangle GUESS (all strip triangles) stays.
### 21.3 Next steps
1. Decode which triangles of mesh 11 sub 0 the oracle draws (runs 1270..1272: traced XYZF bit 15 / the 0xC10 program's cull test) and apply that to the native cull (expected: glass rows 23.8 -> about 30, about 1 dB of the car box).
2. Trace-compare mesh 12 sub 1 screen coverage (rows 242..252).
3. Then lamps (needs the one oracle run with a texture dump at draw 24876) and the shadow ADC rule.

## 22. Window tint, shadow strip rule, lamp picture (2026-12-13, native start view vs oracle F4580, GARAGE method; whole 34.91, 35 not reached)
Scorer: car box (200,222,428,402), shadow strip (150,360,480,448), glass rows (250,240,380,262), whole minus text / HUD, all GARAGE method (`--field-phase-odd` capture). Not committed.
| | car box | shadow strip | glass rows | whole minus text / HUD | course (no car / strip) |
|---|---|---|---|---|---|
| section 21 state | 29.16 | 28.20 | 23.77 | 33.67 | 35.88 |
| 22.1 window tint | 30.50 | 28.20 | 35.08 | 34.27 | 35.88 |
| 22.2 shadow layer 2 rule | **31.25** | **29.35** | 35.08 | **34.91** | 35.98 |
### 22.1 21.3 item 1 refuted: mesh 11 sub 0 is culled by the oracle too; the glass error was the tint colour (FACT)
- Runs 1270..1272 (mesh 11 sub 0, TOC 2475) have **every** XYZF2 ADC bit set (0x8FF0 on all 136 vertices): the oracle draws nothing from it, as the native does. The "46 of 90 triangles" of 21.1 are runs 1274 / 1275 = **mesh 11 sub 1** (48 + 20 vertices, 37 + 9 triangles); there ADC = position-Y bit 0 exactly (the native rule), orientation of all kicked triangles front-facing. So there is no per-triangle rule to add for mesh 11.
- Real cause: native window tint rgb was **(0, 0, 0)** (paint records 5 / 6 = the GARAGE code constants, black); the race trace has qw54.rgb = **(0.05098, 0.07843, 0.10196) = (13, 20, 26) / 255** on both glass subs (alpha 0.6667 / 0.8627 as the native already had; mesh 13 stays black). Traced lit vertex colours (14, 21, 28, 110) show it. The "oracle base (4,6,8)" and "native env factor 0.7" of 21.1 were this tint, not E.
- Code: `ModelDrawSpec::window_tint` (rgb for subs with paint mask 0x40 / 0x80; null = package value, GARAGE unchanged), set in `Garage3D::race_draws`.
### 22.2 Shadow layer 2 (TOC 2479 mesh 1) strip rule (FACT, 216 of 218 traced vertices)
- Over runs 1113 / 1114 / 1117..1120: **ADC = bit 0 of the V4-8 lane-0 byte of the vertex (the S-8 flag broadcast to the colour lanes; 254 / 255) OR the VU back-face test** (the 11.7 parity rule on the screen triangle: even k cross < 0, odd k > 0). Only 2 mismatches left (zero-area triangles; 7 more are degenerate ties). The position-Y rule is wrong for mesh 1 (and mesh 0 has its flag bit at i = 0, 1, 41, 42 only: both rules draw it alike, kept as is so GARAGE is untouched).
- Native: mesh 1 triangles = strip triangles without the flag bit (`model_gpu.cpp`), layer 2 drawn with back-face culling (`kBack`; the walls seen from behind drop). Replaces the "draw all strip triangles" GUESS of 20.3.
- Extension (trunk-lid decal under rear wing, TOC 2474 mesh 15 sub 1, `model_gpu.cpp` `ModelGpu::build`): the colour-lane strip-restart rule applies to all unlit vertex-colour subs (`kFamUnlitVcol`) without an S-8 flag slot that carry V4-8 colour (`kSlotColour4`), except `vi09 & 0x8` subs (shadow layer 1, TOC 2479 mesh 0, which keeps the position-Y rule; FIT: chosen because it scores better, not from code). Traced ADC bits on runs 1299 / 1300 match V4-8 lane-0 bit 0 on 50 / 50 and 16 / 16 vertices. Measured (`compare_native.py --deinterlace-aware --drop-last-col --native-odd`): race F4500..4704 whole 35.60 -> **35.75 dB**, band `(244,284,400,306)` 30.40 -> **37.59 dB**, car box `(200,222,428,402)` 32.13 -> **32.59 dB**; GARAGE rear F3074 whole 40.22 -> **40.66 dB** (wing `235,190,495,240` 34.39 -> **37.29 dB**), F3180 whole 39.03 -> **39.63 dB** (wing `240,190,400,220` 29.89 -> **37.37 dB**); GARAGE front F2200 whole 40.06 -> **40.14 dB**.
### 22.3 Tail-lamp picture (oracle run race2, GS trace V4590 + new env-gated dump, SAVE_OK pre / post)
- PS2Recomp diff (trace only, unset = no change; confirmed: oracle vsync 1300 run with frame dumps 1170..1188 byte-identical to `frames_tuneup`, 7 / 7): `gs_frontend.cpp`, `PS2X_TRACE_GS_REDUMP_TBP=<tbp0>` adds a content hash of the first 16 KiB of that VRAM page to the texture dump key, so a reused texture slot is dumped again when its content changes. Output of the run: `build/native_ref/trace_race2/gs_tex` (not tracked).
- The lamp draw 24876 (3 vertices, tbp 12096 tbw 2 psm 19 64 x 64, cld 1, TEXA 0 / 0) samples a **64 x 64 star flare**: centre index 255 (rgb 255), radial mean red 255 (r < 1) / 200 (1..2) / 141 / 108 / 95 (4..6) / 52 (6..8) / 21 (8..12) / 9 (12..16) / 3 (16..24) / 0.6 (24..32), four faint axis rays, every texel alpha 255 (so As = 255 x 64 / 128 = 127 = 1.0), palette 241 distinct greys with a slight warm tint. It is not in BUILD.DAT or the ELF as raw swizzled blocks, linear indices or a CLUT (searched), so it is generated or compressed.
- Experiment: the radial-mean picture instead of the Gaussian stand-in scored **worse** (car 31.25 -> 30.78 with colour 128, 30.68 with 96, 30.23 with the traced 64): the traced picture with the traced colour is too weak, so the missing energy is in the lens (lit lens parts 0x1188 / 0x14A8, unlike the glow), not in the glow picture. Reverted; stand-in kept (FIT). Pink core via green / blue vertex colour 24 / 48: no gain / worse.
### 22.4 Remaining (car box mse 72, 20.6 needed for 35 whole)
Error shares of the car box now: tail lamps about 32 % (left 13 %, right 15 %: lens specular programs 0x11A0 / 0x14A8, decode still open), licence plate block (296..368, 342..366) 12.7 %, the rest spread (mse per 24 px block under 2.5 %). Whole minus text / HUD needs about 2 % less total error. Mesh 12 sub 1 coverage was not compared: the glass rows already score 35.08 (21.3 item 2 not needed).
### 22.5 Checks
GARAGE F2200..F2271: 72 / 72 byte-identical against a capture of the unchanged build. D3D12 vs Vulkan race frame: max 1 LSB, 0 px above 1 (no .hlsl changed). Builds RC 0 (native, PS2Recomp release).

## 23. Tail-lamp lens decal (TOC 2479 mesh 90); 0x11A0 / 0x14A8 are the wheels (2026-12-13, native start view vs oracle F4580, GARAGE method; whole 35.24, goal reached)
Scorer as in 22 (car box (200,222,428,402), shadow strip, whole minus text / HUD, `--field-phase-odd` capture). Not committed. Scratch: `build/native_ref/re/race/lens/`.
| | car box | shadow strip | course | whole minus text / HUD | plain whole |
|---|---|---|---|---|---|
| section 22 state | 31.25 | 29.35 | 35.98 | 34.91 | 31.95 |
| 23.2 lens decal | 31.55 | 29.35 | 35.98 | 35.03 | 32.00 |
| 23.3 glow colour 64 | **32.13** | **29.35** | **35.98** | **35.24** | **32.11** |
### 23.1 The 0x11A0 / 0x14A8 programs do not draw the lamps (FACT)
- Runs with vi09 and 7 = 4 or 6 in the car pass: 1318..1320 / 1326..1327 and the same at +20, +40, +60 (0x814: 50 + 47 + 7 vertices, 0x854: 46 + 26): screen boxes 4..7 px wide, 30..40 px tall at the four hubs (q57 = hub world position), qw54 0.49, qw53.w 0.376 = the wheel's glossy rim parts (15.6 was right; 20.4 / 22.4 "lens specular programs" was not). They cover about 4 x 7 x 35 px, nothing of the lamps; not decoded (the 0x11A0 loop: lit x vertex colour with a squared (n . H) term; vertex stride 4 qw: position, ST (ITOF12), normal (ITOF15), colour (ITOF0)), not needed for the target. The lamp error was not a missing program.
- Draws under the left lamp core (238, 320), in oracle order: shadow layers, 1153 / 1234 (lit 0xC50 lens, class A env), 1216 black, **1278 / 1279 (TOC 2479 mesh 90, vi09 0x851, prim 0x7C, additive 0x48, colour 127)**, 1282 (mesh 13 black glass), 1362 (wheel), 1390 (glow quad).
### 23.2 Mesh 90 = the lens picture of the brake lamp (FACT)
- Mesh 90 (69 vertices, 48 + 21 in runs 1278 / 1279; screen x 232..248 / 393..408, y 309..329) samples a PSMT8 128 x 128 atlas of lamp lens pictures (TBP 12256, CBP 12150; dump `gs_tex/vram_tbp12256_psm19_cbp12150_*`, CLUT read through `addr_ct32(1, x, y)` of the dump into the 16 x 16 stream, then `clut_rgba`): blue disc, white oval, orange stripes, grey, and the **dark red disc (texels 74..119 x 72..117)** that the decal vertices (ST / q = 0.55..0.9 x 0.53..0.96) map. Its sub header names bank 0 block 1, a TEX0-only reference (16 x 16 PSMT8), so 21.2 saw "no texture": the pixels are the **disc file** `LOD0 package block 3` (TOC 2474 / 2180 bank, 128 x 128 PSMT8 with CLUT, found by a linear index search of BUILD.DAT entries: the index image is byte-identical at offset 450170 of 2474). So the source is the car LOD0 texture bank, no generated data.
- Native: `Garage3D::race_draws` draws mesh 90 of the shared package with `lod0_.block_texture(3)` (the sub's own header state: unlit vertex colour, ABE 0x48 additive, TEST 0x51001 depth test only), **inserted after mesh 11 and before mesh 13** (the oracle order; drawn after the black glass the depth test failed and nothing showed: 21.2's "no pixel changed"). `append_body_upright` got an optional `after_mesh` callback (GARAGE passes none). Left lamp now a red disc as in the oracle (core still slightly paler).
### 23.3 Glow quads
- With the decal in, the FIT glow colour 128 is too strong (pink / white core); the traced vertex colour **64** is now best (sweep 0 / 48 / 64 / 80 / 128: whole 34.97 / 35.20 / 35.24 / 35.22 / 35.03). `kLampColour` = 64 (FACT value), the gaussian stand-in picture stays (the real star flare was not retried; it scored worse before and the glow is now a minor term).
### 23.4 Checks and remaining
GARAGE F2200..F2271 (`20:start:150,26:cross:150,31:cross:150,34:cross:150`): 72 / 72 md5 identical to a capture of the build without the change (stash / rebuild / compare). D3D12 vs Vulkan race frame max 1 LSB, 0 px above 1 (no .hlsl change). Build RC 0. Code: `garage3d.{h,cpp}`, `race_course.cpp` (`kLampColour`).
Remaining car box error (mse about 60): plate frame edges 1 px (top row 343, bottom rows 363 / 365 / 367: sub-pixel raster differences, car body y sweep +-0.003 m is worse), right lamp rim, wheels' glossy parts (not drawn natively with their own program), shadow strip 29.35.

## 24. Race start 2D: entry, countdown, HUD (2026-12-15, oracle frames `frames_tuneup` / `frames_course_explore5` + package decode + static tables; no oracle / native run)
FACT = measured on frames or read from BUILD / ELF. GUESS = inferred. Scratch and scripts: `build/native_ref/re/race/hud/` (`stat.py` frame means, `reg.py` region diffs, `atlas.py` picture sheets, `tree.py` object trees, `mb*.py` motion bank, `elf.py` ELF reader, `g1/g3.log` Ghidra decompiles). Frame numbers F = oracle dump names (frames_tuneup is every 3rd). T0 = popup OK press = F4067 (vsync 4080, task statement).
### 24.1 Timeline (FACT, mean brightness and region diffs)
| F | T0+ | event |
|---|---|---|
| 4067 | 0 | OK on the shift-assist popup (NO row highlight drops at F4074) |
| 4070..4111 | 3..44 | whole screen (popup stays, nothing closes) fades to black, **linear, 40 frames** (mean 134.7 -> 0, 3.37 / frame = overlay A 0 -> 128 at 3.2 / frame, same fade as load_system_data 11) |
| 4112..4266 | 45..199 | pure black (0.0 mean), 155 frames = race load; no 2D drawn (GUESS: load time, not a designed hold) |
| 4267..4287 | 200..220 | fade-in **20 frames linear** (ratio to final 0.07 @4269, .22, .38, .52, .68, .82, .97 @4287, 1.00 @4290). Identical ratio on course, HUD label, speed, bars, dials: **the overlay covers the HUD too** (= `home::kFadeLen` 20, A = int(128 (20 - c) / 20)) |
| 4275..4299 | 208..232 | "START YOUR ENGINE" bubble (24.2) |
| 4284..4296 | 217..229 | first digit "2" fades in (orange px 4 / 121 / 187 / 490 / 794 / 795 at F4284 / 87 / 90 / 93 / 96 / 99) |
| 4296..4361 | 229..294 | digit 2, ".000" held until F4296, then the ms counter runs (24.3) |
| 4309..4318 | 242..251 | word RUN fades in (region diff 5.6 / 8.2 / 2.7) |
| 4362 | 295 | digit 2 -> 1 (one-sample change, cut or <= 2 frames) |
| 4369..4378 | 302..311 | word FOR fades in (4.5 / 6.9 / 2.2) |
| 4419..4422 | 352..355 | digit 1 -> 0 (7.4 / 12.4: about 6 frames) |
| 4428..4437 | 361..370 | word TRIAL fades in (4.9 / 7.4 / 3.3) |
| 4479..4495 | 412..428 | digit 0 and the three words fade out, white dot-matrix **GO** (G left, O right, ghost seen at F4485) fades; nothing left by F4500 |
| 4500.. | 433.. | static: HUD only, car waits (no input in the script; diff 0.00 F4500..4545) |
The word / digit cadence is 59..60 frames (1 s at 60 vsync). Per-field interlace stripes seen on fading sprites at 4479 / 4485 are alpha, not geometry.
### 24.2 Packages and objects of the start (FACT: pictures / positions read with `kaido_ui.Package`; assignment of roles by comparing frames)
Table `0x3D6040` (FACT, 12 B rows {toc, n_frames, n_cmds}, FUN_001FBA40 reads it with bit 0x388 & 1 of the HUD manager picking the odd / even column): row 0 = 19190 (HUD) / 19206, row 2 = **19191** (countdown) / 19248, row 4 = 19192 (REVERSE), 6 = 19193 (arrows), 8 = 19212 (CLEARED / CONCLUDE / FAILURE / RETIRE), 10 = 19194, 12 = 19241 / 19242, then 14 = 19240, 15 = 19225 (RANKING / YOU WIN banners, result screens, not shown at the start), 20 = 19293 (a copy of 19191's digit set with CA KING / SP KING / READY / SPEED KING words, not used here: RUN / FOR / TRIAL are only in 19191). Second table `0x3D6140` (rows {a, toc, n}: 19199, 19198, 19195, 19197, 19200, 19196, 19202, 19201, 19292, 19291, 19204, 19203, 19205, **19272**, 19211, 19210, 19209, 19269, 19273, 19296, 19278 ...) is indexed by the HUD manager bytes +0x13C / +0x13D / +0x13E (set by FUN_001FD860 from the race type: type 9 -> +0x139 = 0xF/0x10/0x11, +0x13C = 4, +0x13D = 0xC, +0x13E = 5, 1-player layout; 19272 is the row of `+0x13D = 0xC`-class label set). Raw single textures: 19067 (256 x 192 PSMT8 font sheet), 19072 (512 x 128), 19101 (64 x 64 boost dial), 19106 (112 x 112 Km/h dial), 19122 (112 x 112 tachometer 0..11 + red needle tip), plain TIM2 (no UI header).
**19191 (START / countdown), root draws parts 4..13 in reverse (13 first)** (all x,y are 640 x 448 screen px; sprite anchor = centre unless noted):
- part 13 group 0 at (344, 248): ms counter = '.' (frame 16, 32 x 32) at x+0, three digits (frame 6 = '0' .. 15 = '9', italic white 32 x 32) at x+8, +22, +36 (stride 14).
- part 12 sprite frame 0 = **START YOUR ENGINE disc**, 96 x 96, centre (320, 224).
- parts 9 / 10 / 11 = three word slots, frames 17 / 18 / 19 in the file (template PREPARE / FOR / STRUGGLE), 104 x 16, right edge x = 288, y centres 208 / 224 / 240 (anchor -104 / -108 / -104, -8). Words are picture frames of the same package: 30 RUN, 18 FOR, 31 TRIAL (others 17 PREPARE, 19 STRUGGLE, 20 SECTION, 21 PRACTICE, 22 READY, 23 CATEGORY, 24 RACE, 25 SPONSOR, 26 TEST, 27 ATTACK, 28 CA STYLE, 29 TA STYLE, 32 GYMKHANA, 33 RECORD, 34 TOUR). The oracle shows RUN on slot 1, FOR on slot 2, TRIAL on slot 3 (screen y 205 / 222 / 238, x 250..290 right aligned). GUESS: the frame is set by the race code per mode (test run = RUN FOR TRIAL).
- parts 6 / 7 / 8 = dot-matrix digits frames 1 / 2 / 3 = '0' / '1' / '2' (80 x 96 pictures, orange, CLUT bank 14 for frames 2 / 3), all centre (320, 224). Part 4 = **G** (frame 4, white), centre (280, 224), part 5 = **O** (frame 5), centre (360, 224). At rest alpha 1, 0, 1? (file: digit 1 alpha 0): the code sets alphas.
Bubble F4275..F4299 (FACT frames): appears dim at F4275 while the overlay still fades, brightest F4287, scale slightly bigger at F4293..4296, gone by F4299 (region mean 114 @4287 -> 70 @4299 = no bubble). Digit "2" fades in under it (above).
### 24.3 Countdown logic (FACT from the frames; code not located)
- Displayed value = `floor(t)` as dot-matrix digit and `t - floor(t)` as `.%03d` in the italic digits, with t counting down 3.000 -> 0 at 1 per 60 frames: ".000" shown until F4296 (t not started), then tenths 0.9 @4302, .8 @4308, .5 @4320, .1 @4332 (-0.1 per 6 frames), digit 2 -> 1 at F4362, 1 -> 0 at F4420, t = 0 at F4479..4482 (so t = 3.0 at about F4299..4302). The hundredths / thousandths columns flicker every frame (cannot be separated in the dumps).
- Words: RUN appears when t ~ 2.85, FOR t ~ 1.85, TRIAL t ~ 0.85 (each ~9 frames after the digit change, 9-frame fade-in), they stay until GO.
- The ms group draws over the car's rear window (x 344..420, y 248..280); it is in front of the 3D scene and under the fade.
- No sound / engine-rev dependency visible; the car does not move at GO in the script (no throttle).
### 24.4 HUD (all 19190 unless noted; FACT positions from the package, state from frames F4500, speed / bars static F4290..4545)
Draw order: parts in reverse, so the layout is shadows (group 6) < right gauge group 2 < tire / brake bars < labels; the dial face textures are drawn by the meter code (FUN_00207CC0 / FUN_002098E0, 0x4A84 = 19076 object) between the shadow and the group 2 sprites (GUESS for z, FACT that the face is visible with the sprites over it).
| element | package / part | position | value at start |
|---|---|---|---|
| left label icon | 19272 part 3 (32 x 32 drive layout icon) | (24, 24) | frame 11 + `drive_icon()`: 11 4WD, 12 car 182, 13 FF, 14 FR, 15 MR, 16 RR (0x1F93F4, DB+0x2F6) |
| line 1 "SPECIAL" | 19272 text box 1, (56, 24) 200 x 16, brown (151, 59, 19) | text x 58 | message 2913 SPECIAL (FACT string) |
| line 2 "RIVAL CAR 322" | text box 0 (56, 40) | x 58..182 | rival car name from the race car record (GUESS: messages 4334..5046 are `RIVAL<35>nnn`, code 35 = space / 'No.' glyph) |
| "RIV322" | text box 2 (64, 24), right aligned to x 264 (text x 206..260) | | short id (GUESS) |
| speedometer shadow disc | 19190 group 6 part 28 = frame 32 112 x 112 (has the small "Km/h" print) | centre (552, 336) | |
| small (boost) dial shadow | group 6 part 29 = frame 33 64 x 64 | (456, 248) top-left | face texture 19101 (0..2.0), needle at 0 (oracle: pointing left-down, idle) |
| big dial face | texture 19122 (tach 0..11, 112 x 112; the face follows the car, DB+0x3D9: 19111 + type - 4 for types 4..15, 19123..19125 for 1..3; range 7500 / 8000 / 9000 / 10000 / 11000 rpm for each three types) | centre (552, 336) | needle near 0.5 (idle rpm, GUESS from the picture); 19106 (speed face 0..250 Km/h) is the other meter mode, not seen |
| hub | group 2 part 20 = frame 34 (black disc 48 x 48) | centre (552, 336) | |
| gear | group 2 part 17 (frame 8 template '1'); letters: 8..15 = '1'..'8' orange, 16 = D, **17 = N grey**, 18 = R red | centre (552, 336) | **N** (neutral) |
| transmission tag | group 2 part 13, frame 20 = **MT** (19 = AT), 32 x 16 | centre (536, 320) | **MT** (shift assist NO in the popup, GUESS link) |
| speed digits | group 2 parts 14 / 15 / 16, frames 21..30 = '0'..'9' (white, 32 x 32), centres x 516 / 540 / 564, y 376 | | **000** (leading zeros drawn); sprite template shows '1','0','2' = runtime sets frames |
| red dot | group 2 part 19 = frame 36, 16 x 16 | centre (488, 280) | rev / boost marker (not located in the oracle crop) |
| "Km/h" word | part of frame 32 | | |
| tire bar | root part 38 = frame 1 (8 x 8 tan) scaled x 13 | (504, 396) 8 px high, measured x 504..609 | **full width (104 px)** |
| brake bar | root part 37 | (504, 408) | **full width** |
| TIRE / BRAKE labels | root part 39 = frame 2 (160 x 32) | (456, 392) | fixed |
| left layout (not drawn in 1P) | group 1 + group 5 (mirror at x 272..408) | | |
| vertical gauge, 'G' marker | root parts 40..44 (frames 3..6) at x 24 | | not visible at the start (alpha 0 or not drawn) |
Alpha of everything above under the fade-in as in 24.1.
### 24.5 Native recipe (kit `home::HomeArt` walker + `test_run_art.cpp` pattern)
1. Fade layer: black overlay A = 128 -> 0 over 40 frames (popup screen, T0+3..T0+44), black hold, then A = int(128 (20 - c) / 20) c = 1..20 from the first course frame (kFadeLen 20). Draw the overlay over the HUD and the countdown.
2. HUD: static sprites from 19190 (group 6 shadow, group 2, root parts 37..39), dial textures 19122 / 19101 + needle by code, label from 19272 + messages. State: speed 0, gear N, MT, bars full.
3. Countdown: a float t = 3.0 at about c = 80 after the first course frame (F4300), t -= 1/60. Show digit sprite floor(t) (2 / 1 / 0, orange, centre (320, 224)), ms group `.%03d` of frac(t) at (344, 248); bubble alpha 0 -> 0.6 -> 0 over F4275..F4299 (centre (320, 224)); words RUN / FOR / TRIAL in slots 1 / 2 / 3 with a 9-frame fade-in at t = 2.85 / 1.85 / 0.85; at t = 0 fade digit and words out and fade G / O in and out (about 16 frames).
### 24.6 Open questions and reference dump
- The code that drives the countdown (HUD manager object at `*0x4C97F8`, scene-object calls FUN_00222850(obj, id, sequence, 0) / FUN_00222260 in FUN_001FEE10, FUN_001B3780, FUN_001B2570) was not decoded; the exact motion bank (19297) sequences of the bubble / digits / words are unidentified (candidates by object count: 183, 148, 622, 648, 749 are other screens). Alpha and scale curves above are from every-3rd-frame samples (+-1 frame).
- Bubble size curve, digit cross-fade shape (1 -> 0 is about 6 frames, 2 -> 1 at most 3), GO sprite alpha / scale, dial needle angles and the z order of dial texture vs sprites are not measured.
- Fade-in start is tied to the end of the race load (black hold 155 frames is the load); in native pick a fixed hold.
- Needed oracle dump: every frame F4064..F4076 and F4108..F4114 (fade edges), **F4266..F4320 step 1** (fade-in, bubble, digit, RUN), F4355..F4380 and F4414..F4440 step 1 (digit / word changes), **F4470..F4500 step 1** (GO), plus one frame at F4500 with the HUD only for the needle crop. A trace of 19191 sprite property writes (FUN_001ED860 / 1EDF90 ids 0, 2, 3, 12, 13, 15 on objects 4..13) over F4266..F4500 would give exact curves.
### 24.7 Countdown decoded (2026-12-15, static disassembly; corrects 24.2 / 24.3 / 24.6)
- The HUD motion bank is TOC **19077** (78 sequences, FUN_00206040), not 19297. The countdown is **sequence 27** (230 frames) on the 19191 parts 4..13; the race type of the test run is mode **10** (label row 0xE = 19272).
- FUN_001f8c30 keeps a tick n (mgr+0x398, 0 on the first course frame, oracle n = F - 4267): black fader A = min(128, trunc((21 - n) 128 / 20)); sequence frame c = n - 2 from n = 2. It writes only the ms digits; alpha / scale / x / CLUT bank all come from the sequence.
- ms digits: ".000" for n < 32; for 32 <= n <= 210, m = (211 - n) % 60, v = m * 0.16667f (0x3E2AAB8A), d1 = (int)v, d2 = (int)((v - d1) 10), d3 = (int)(((v - d1) 10 - d2) 10), frames 6 + d on children 1 / 2 / 3; ".016" held at n = 211, the group vanishes at c = 211. Beeps at n = 32 / 92 / 152, GO sound at n = 210.
- Type 1 keys are a cubic Bezier (FUN_00201b90): P1 = v0 + (dt / 300) tan(-tout0 / 2), P2 = v1 + (dt / 300) tan(tin1); native `MotionSeq::value_bezier` (opt-in, the other scenes keep `value`).
- The digits are drawn 80 x 96, the size of their pictures, not 80 x 104 as the sprite says (SEEN in PCSX2; the reason is not decoded).
- Words for mode 10 (FUN_001f9700): parts 9 / 10 / 11 = frames 30 RUN / 18 FOR / 31 TRIAL. Digit changes are cuts (both digits for one frame).
- The orange / white bars over the ms digits in the oracle (about x 336..400, y 232..276, F4299..4479) are an oracle defect: the code draws only '.' and three white digits there. That box is excluded from the comparison; the native output there was checked by eye.
- Native (race_hud.cpp `draw_countdown`): F4262..4506 every frame >= 35.14 dB (min) with that box excluded, F4500..4704 35.60 dB. The native fade keeps 128 (20 - c) / 20 from F4267 (the code formula placed one frame later scored 33.65 dB at F4268..4287: display latency of the fader).

## 25. Race car LOD1 body, start pose, and race wheels (2026-12-15)
FACT = reproduced from traced VU1 memory / GS draw list; GUESS = inferred.

### 25.1 Race body from LOD1 (FACT)
- Every lit body run in the trace (mesh 0 subs 0, 1, 2, 4, 5; meshes 11, 12, 13, 14, 15 sub 0) matches only LOD1 (TOC 2475) batches, with window alpha 0.667 / 0.863 from the non-mirror runtime (`rt`, `mirror_lod_alpha = false`). GARAGE upright remains LOD0; the race main view uses LOD1.
- Native (`garage3d.{h,cpp}`): added `lod1r_` built from `lod1_pkg_` with the normal `rt` (not `rt_mirror_lod`) and `append_body_race(pass, spec, after_mesh)` which uses `find_sub(lod1r_, mesh, sub)` where it exists and falls back to LOD0, keeping the mesh 90 lamps callback after mesh 11. Called only from `Garage3D::race_draws`; GARAGE paths (`append_body_upright`, `append_body_mirror`) are untouched.
- 2026-12-23, checked against PCSX2_ref with five cars: a mesh that LOD1 has is drawn with **all its LOD1 sub-parts** (the number differs from LOD0: the badges of car 107 are mesh 8
  subs 1 and 2 of LOD1 only); a mesh LOD1 lacks comes from LOD0. The body **pictures are those of LOD2** (third entry of `toc_ids_of_model`: 256 x 256 instead of 512 x 512, same block
  numbers); a block without pixels there is LOD0's. GUESS: read off the pictures (straight-line frames 35.7 -> 39.3 dB for car 200, 38.2 -> 40.4 dB for car 107), the code that loads them was not read.

### 25.2 Start car frame and follow-camera constants (FACT values; not a derived rule)
- Native (`race_course.cpp` `make_start_camera`): uses the car frame `(F, U, R)` (`F = (-0.0979796648, 0.00241690851, -0.995185494)`, `U = (1.97007321e-05, 0.999997079, 0.00242665433)`, `R = (0.995188475, 0.000218156725, -0.0979794264)`) and 9-digit follow constants (`kFollowBack = 6.424013730`, `kFollowUp = 1.696084742`, `kTargetUp = 0.988123561`) read from the oracle trace / RDRAM at race start (game physics state, not a rule yet). `kCarY = 0.365` is kept (traced `P.y` 0.36548391 is not needed).

### 25.3 Race wheels: TOC 2578 mesh 8 (FACT draw, GUESS selection rule)
- Oracle race wheels draw TOC 2578 mesh 8 (LOD1 tyre design) and TOC 2780 mesh 2 (face), with no 2582 rim draw and no 2579 draw in the main view.
- Native (`garage3d.cpp`): in `Garage3D::load`, `tyre::rewrite_tyre_mesh(*tp, 8, *P[ax], 0)` is called alongside meshes 0 and 1. In `Garage3D::append_wheels`, the race branch (`race_car != nullptr`) draws `ws.tyre_a` mesh 8 with `spec_for(wh.right)` (flipped object matrix for right wheels, as traced) instead of the GARAGE tyre/rim set (`2578`/`2579` meshes 0/1 + `2582` rim). The non-race GARAGE branch is untouched.
- Open: the mesh-selection rule is a GUESS (distance LOD); TOC 2780 mesh 2 face and wheel spin angle are not implemented.

## 26. Ground shadow on kerbs, tyre sidewall (2026-12-22, replaces the plane rules of 15.5, 20.3 and `kShadow2Slant`)
FACT = read from the ELF / VU1 microcode, checked in PCSX2_ref display lists.
- **Plane** (FUN_001808A0): through the road points under the four wheels (contact records C+0x1460 + 0x60 w, copied by FUN_0013AE20): n = normalize(n1 + n2) of the
  two triangles. The car rotation, `n . (body - point)` above the origin, is projected along L = normalize(normalize(dir) + (0, -1, 0)) onto the plane, then moved
  to the mean of the four points + 0.01 n. dir = straight down for layer 1 (mesh 0), away from the sun for layer 2 (mesh 1). Native: `shadow_matrix` (garage3d.cpp).
- **Depth**: both layers use a projection with the near plane x 1.1 (immediate at 0x183088 in FUN_00182FB0), so a shadow pixel wins against ground up to 10 % closer to the camera. This is what
  keeps the shadow visible on a kerb: the drawn kerb rises above the plane, and the collision road under it is flat.
- **Strength** (FUN_00182FB0): 0.587 c0 + 0.114 c1 + 0.29 c2 of the mean baked road colour under the wheels (FUN_00190C80), limited to 0.5 .. 0.9 (immediates at 0x13B7EC). With race flags
  (P+0x190 block, bytes +2 / +3) the limits are 0.7 .. 1.0. The third shadow set (street lamps at night) is in race_courses.md 7.
- Both layers have the back-face test (the code sets vi09 | 0x18).
- **vi09 bit 0x10 = back-face test** in the VU1 programs. The race tyre TOC 2578 / 2579 meshes 8..10 sub 2 (sidewall and tread) have it clear and contain
  triangles of both windings; culling them made holes in the sidewall. Car mesh 12 sub 0 (TOC 2474 / 2475) is the other part without it. `ModelGpu::append` follows the bit.
- Check: same inputs in PCSX2_ref and native, right turn across a kerb; shadow outline and tyres agree by eye; before the start and GARAGE the score is unchanged.
- The bright kerbs of PCSX2 are the sun glow of section 27 (the second copy of an object plays no part; its ALPHA 0x18 is not used, there is no ABE).

## 27. Sun glow on the road (types 0..3)

Order in the main view (FACT, display list in EE memory): sky and hills with the frame alpha masked (FBMSK 0xFF000000); full-screen strips that set the frame alpha to 0
(FUN_00162490); road objects of types 0..3, opaque, which leave **As = texture alpha x vertex alpha / 128 in the frame alpha**; then one full-screen sprite with
ALPHA 0x58 = **Cd + Cs x Ad / 128**, TEST 0x33001 (colour only) (FUN_001621A0); then all other course objects, shadows and cars. The headers of these types carry the flag 0x01000000.
- Source of the sprite: view 3, a 128 x 128 16-bit target (FBP 0x124), stretched to the screen with bilinear filtering. It is cleared to a colour of the scene record (+0xC4: black in fine
  weather, grey in the wet), that colour is dimmed by +0x44 / 128 (FUN_00162350), and then it gets one textured quad,
  added (0x48), drawn by the sun function FUN_0018B5F0. View 3 has the chase camera with the focal length / 5 and the pixel aspect x 4/3.
- Quad: point = eye + 10000 x sun direction with **y negated** (mirror image of the sun), projected, whole pixels; nothing if it is behind the camera. Sun direction = (1, 0, 0) turned
  by -(+0x24) about z and (+0x28) - 90 about y (degrees, scene record 0x3ADF40). Size = picture x scale (+0x34, +0x38) x view aspect; rotation = atan2(dx, dy) from the map centre. Picture = sun
  picture + 2 of TOC 14191 (number at 0x3A3540 + 0x0C), PSMT8 with a **24-bit CLUT** (clut_type 2, 0x300 bytes). The position worked out this way agrees with the display list.
- So the glow depends on the heading: at the start slot the sun is behind the camera and the map is black, which is why the start comparison never showed it.
- Native: `RaceCourse::set_camera` works out the quad, `course_ps.hlsl` `sun_glow` adds picture x road alpha after the fog. The road pictures are kept a second time with their raw alpha
  (it goes above 0x80) and the glow picture below them, so there is no extra pass. Difference: no 16-bit steps in the map, the mean loss of 3.5 / 255 is subtracted instead.
- Check: same inputs in PCSX2_ref and native, right turn across a kerb: kerb, grass and asphalt agree by eye; start view and GARAGE unchanged; nvrhi = sdlgpu, D3D12 / Vulkan within 1 / 255.
- FUN_0018B5F0 also draws the sun disc and the lens flares (section 29).
- **Which types** (FUN_0018CDF0, tables 0x3B17C0 / 0x3B1820): the types whose record (u32 before the headers) has a **key 0..49** are drawn before the glow sprite; the others come after it and get no glow.
  The flag 0x01000000 plays no part: the roads of courses 14 and 18 do not have it and glow too.
- In wet weather there is no sun picture, but the grey of the map still brightens the road; snowy roads have a high alpha, so there it is seen best.
- **Vertex alpha** = colour byte 3 >> 1; only bit 0 is the strip flag. Roads have about 90..112, some objects 39, most 127. It scales the texture alpha for the glow, the alpha test and the blend.

## 28. Reflection map while driving

Until 6a923d5 native built the map camera once, at the start slot, and added a fixed glare picture: the map did not follow the car. The rules of the game (FACT, code + display list):
- **Course camera** (FUN_00155F20, the look-at pair at camera +0x120): eye = body origin + (0, 0.5, 0), target = main camera eye - (0, 1.57, 0) (immediates in the code), focal length 32 px, mirrored, near plane
  0.2 m (with the 0.5 m of the main view, D3D12 cut the ground at the lower edge of the map; Vulkan did not). The
  "pitch 0.0605" of 14.2 is this rule at the start slot.
- **Sky camera** of the map: the main camera turned round (forward negated, so it looks up by the chase pitch), focal length = main / 5, mirrored.
- **Darkening** (FUN_00162350): FIX = scene record 0x3ADF40 + 0x40, over 128.
- **Glare**: model TOC 2857, a half sphere of radius 10 (1785 vertices, 37 strips), focal length 1000, at the distance where its outline has a radius of 64 px. It turns with the main camera. Black material,
  so VU1 program 0x11A0 leaves the specular part only: colour = light 0 x strength x (R . V)^8 per vertex, R = L - 2 (L . N) N, V = main camera forward, zero where L . N <= 0. The program squares
  while the exponent of the material lasts, which gives the power 8 for the exponent of this record (+0x4C; race_courses.md 3). Strength = scene record + 0x48. L = the sun direction of section 27 without the mirror.
  It is a small spot with the sun behind the camera and a wide arc with the sun ahead. The mesh also writes the alpha disc of 15.2.
- Native: `RaceCourse::update_env` each frame (two matrices, vertex colours on the CPU), record values and mesh read from the game files.
- Check: the native map agrees with the PCSX2_ref map at the start slot and in the right turn across the kerb (left: noise of the minified pictures); roof, rear glass and boot lid agree by eye. The start view
  changes by 0.3 dB and stays above 35 dB. nvrhi = sdlgpu, D3D12 / Vulkan within 1 / 255 (map and picture).

## 29. Sun disc and lens flares (FUN_0018B5F0, main view)

Seen only where the sun is low: course 0 by day (scene record +0x24 = -20 degrees), uphill. In the other courses the sun stands 39 degrees or higher, above the picture.
- Pictures: P = number at 0x3A3540 + 0x0C in TOC 14191; P = disc, P + 1 = light around the sun, P + 2 = ground glow (section 27), P + 3 + n = flare n. 24-bit CLUT, so the alpha is that of the vertex.
- Sun: eye + 10000 x sun direction, projected, whole pixels + 0.5; nothing when it is behind the camera.
- Disc: size x record +0x2C / +0x30 (x 0.9125 for v), turned by atan2(dx, dy) from the picture centre, added (0x48), Z = 1: only where nothing but the sky is drawn (depth 0).
- v (FUN_0018B290, callback 0x18AFB0) = sky pixels / 256 in the 16 x 16 pixels around the sun. **0 when these pixels cross the left or the upper edge** (an unsigned compare); the right and the lower
  edge only cut them.
- v > 0: 4 quads of P + 1 with one corner on the sun, turned by 0 / 90 / 180 / 270 degrees, size x (+0x3C) x v, alpha 0x80; then 12 flares from the table 0x3B1A10 {size, t, picture, colour} at
  centre x t + sun x (1 - t), not turned, alpha 128 v. No depth test; after the frame is reduced to the field, before the dials.
- With the mirror on the screen nothing of this is drawn while the sun is inside the rectangle of the mirror.
- Native: `RaceCourse::emit_sun`, `emit_flares`; `gs_vs.hlsl` counts the sky pixels in the depth target, so nothing is read back.
- Check: course 0 cannot be started by a patch in PCSX2_ref (the game stops), so course 1 with a patched sun (-14, 123.18): place, shape and flares agree by eye while driving; standing 34.2 / 35.2 dB, 5520
  33.0 / 34.5 dB (trees, fences and wires, as without the sun). Not checked: flares over the mirror with the sun just outside of it.

## 30. Tail glow and car light (2026-12-23, replaces the fits of 14.3, 20.2 and 23.3)
- The tail-lamp glow is the real picture of TOC 18 (FUN_00182BE0), no longer the gaussian stand-in with a fitted colour. Its strength is that of the
  car object (+0x474): one value by day and one at night. FUN_001412A0 builds its axes from the x axis of the view, so the rays lean by the angle at which
  the lamp lies below the eye. No fit is left.
- The far end of the hill fog is the larger of 1.1 * draw distance and far (race_courses.md 3), which gives the traced 2640.
- The car light comes from the scene record (+0x50, +0x54, +0x58), no longer from a fitted factor. Weather, night and lamps: race_courses.md.
