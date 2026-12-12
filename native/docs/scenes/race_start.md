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
