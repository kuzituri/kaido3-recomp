# CUTTING SHEETS (vinyls): pictures, colouring, editor preview, car drawing

Source: static reading of the ELF, the VU1 microcode and disc data; a Python prototype compared with PCSX2_ref captures.
Nothing was dumped at run time. FACT = read in code/data or matched against a capture. GUESS / OPEN = not settled.
Screen data and the editor state machine: dress_up_shop.md. Model format: FORMATS 10.8. `rec` = 0xD8-byte car record.
Coordinates are 640x448 screen pixels.

## 1. Sheet data in the save (FACT)
`rec+0x7C + 0x20*side`: 5 layers of {u16 hue, u8 sat, u8 val, s16 id}, then +0x1E luster bits (bit = layer).
**side 0 = bonnet, side 1 = both body sides.** id -1 = empty. hue >= 360 = no recolour.

## 2. Pictures (FACT)
| side | BUILD.TOC | chunk of sheet id | stride | chunks |
| --- | --- | --- | --- | --- |
| 0 | 16 | **id + 1** (chunk 0 = carbon-fibre picture) | 0x17800 | 386 |
| 1 | 17 | **id** | 0x2C800 | 415 |

Each chunk holds four TIM2 pictures (PSMT8, 256-entry CT32 CLUT, CSM1 swizzle), one per car LOD size:
| pic | side 0 offset / size | side 1 offset / size |
| --- | --- | --- |
| 0 | 0 / 256x256 | 0 / 512x256 |
| 1 | 0x10800 / 128x128 | 0x20800 / 256x128 |
| 2 | 0x15000 / 64x64 | 0x29000 / 128x64 |
| 3 | 0x16800 / 32x32 (no user found) | 0x2B800 / 64x32 (no user found) |

- CLUT entries are logical indices (after the CSM1 un-swizzle). Entry 0 = transparent magenta key. All 800 pic-0
  pictures use only 0..47. 25 sheets have a few texels with higher indices (255) in pics 1..3: the composer maps an index
  >= 48 to the first entry 0..47 with the identical raw CLUT colour (4 pictures have no match: ids side 1/231, 254, 396).
- CLUT alpha is stored and used raw, 0..255 (not halved). A texel is visible when alpha >= 0x40.
- Side 1 holds **two 512x128 pictures**: top half (v 0..0.5) and bottom half (v 0.5..1). Text and logos are mirrored in
  the top half. The car's two flanks use one half each (section 5.3). The editor preview shows the bottom half only.

## 3. Colouring (FACT)
Recolouring rewrites the CLUT on the EE (no vertex colour). Both the preview and the car use the same routine
(FUN_00176320; default colour FUN_0017FFD0).

Per entry i in 1..47 of the **original** CLUT get (h, s, v) with integer RGB->HSV (all divisions truncate):
```
v = max(R,G,B);  d = v - min(R,G,B);  s = d*255/v (0 if d == 0)
if s == 0: h = 0
else r' = v - R*60/d;  g' = v - G*60/d;  b' = v - B*60/d        (each term truncated on its own)
     h = R==v ? b'-g' : G==v ? (r'+120)-b' : (g'+240)-r';   if h < 0: h += 360
```
Statistics over entries 1..47 **with alpha != 0**: hmax = largest h; smax, smin; vmax, vmin; hb = h of the entry with
the largest v (scan in index order: when v > running vmax, set vmax, and set hb only if s != 0).
`rs = max(1, smax + 255 - smin)`, `rv = max(1, vmax + 255 - vmin)`.

- **Default colour** of a sheet: H = hmax, S = smax*255/rs, V = vmax*255/rv.
- **Recolour** to (H, S, V), for every entry 1..47 (also alpha 0 ones; alpha kept):
```
h0 = (s == 0) ? hb : h
h' = (H - hmax + h0 + 360) % 360
s' = clamp(rs * (S - (smax*255/rs & 0xFF)) / 255 + s, 0, 255)
v' = clamp(rv * (V - (vmax*255/rv & 0xFF)) / 255 + v, 0, 255)
rgb = HSV->RGB(h', s', v')
```
  HSV->RGB (FUN_001CB1F0): s==0 -> grey v; else f = (h*6) % 360, sector = (h*6)/360, p = v*(255-s)/255,
  q = v*(255 - s*f/360)/255, t = v*(255 - s*(360-f)/360)/255; sectors (v,t,p) (q,v,p) (p,v,t) (p,q,v) (t,p,v) (v,p,q).
- Recolouring with the default colour is the identity (up to HSV round-trip rounding).
- Multi-colour sheets keep their relative differences (hue offsets from hmax, sat/val offsets).
- Apply only when hue < 360.
- The default-colour query returns hue 360, S 0, V 0 only when the layer is empty or its picture is not loaded yet;
  every loaded picture yields a colour. Whether the picker is offered is a separate UI rule (dress_up_shop.md 4.2).

## 4. Editor preview (view class vtable 0x3E3150, size 0x300)
2D quads drawn straight to the screen; no composed texture.

### 4.1 Commands of FUN_0020F230 while this class is active (slot +8 = FUN_00363800) (FACT)
| cmd | arg | meaning |
| --- | --- | --- |
| 0 | work (0x40 bytes) | 10 entries: side 0 layers 0..4, side 1 layers 0..4 |
| 1 | placing (0x20 bytes) | 5 entries: the sheet/preset under the cursor, on the side of cmd 2 |
| 2 | side | visible side (work entries of the other side are not drawn) |
| 3 | layer | stored, no visible use found |
| 4 | layer | selects the placing layer for cmd 5 |
| 5 | out {u16 H, u8 S, u8 V} | default colour (section 3) |
| 6 | n (screen sends 9) | work layer k draws in bucket n+k (higher on top); all placing layers use bucket n, in submission order (layer 0 first) |
| 7 | u32 x,y,w,h | box of the **placing** quads |
| 8 | u32 x,y,w,h | box of the **work** quads |
| 9 | 4 x (u,v) u32 | UVs of the placing quads (TL, BL, TR, BR) |
| 10 | 4 x (u,v) u32 | UVs of the work quads |

FUN_0020F0E0 runs the view's per-frame update/draw. Pictures load asynchronously (a layer appears when loaded); only
pic 0 is read (0x10800 / 0x20800 bytes).

The other class (vtable 0x3E31B0, 3D car; states 0..4, 8, 0xD, 0x12, 0x17, 0x1A) uses the same numbers for other
things (FUN_00366520, jump table 0x3DEEC0) (FACT for the effect; names are GUESS):
| cmd | effect |
| --- | --- |
| 0, 1 | (re)load the car from the given record (two variants); returns the load result |
| 2 | camera preset (table 0x3CAAC0, 12 bytes each; does nothing if already current) |
| 3, 4 | store a word at +0x6C (camera view index) / +0x70 |
| 5 | apply camera view +0x6C (table 0x3CAB00, stride 0x30) |
| 6, 7 | set (arg != 0) or clear flag bit 0x1 / 0x2 of +0x64 |
| 8 | held camera buttons, arg bits: 1 (separate branch), 2 / 8 turn angle +0x24 / +0x20 by +0.0209 rad, 4 the opposite of 8; +0x20 clamped to 0..0.393 |
| 9..15 | set / clear flag bits 0x4, 0x8, 0x10, 0x20, 0x40, 0x80, 0x100 |

### 4.2 Boxes (FACT: the 16/32-byte blocks at 0x3D8CF0.. are initialised data in the ELF, not zero)
| state, side | placing box x,y,w,h | work box |
| --- | --- | --- |
| 5/6, side 0 | 224,120,192,192 | 424,120,192,192 |
| 5/6, side 1 | 232,120,384,96 | 232,232,384,96 |
| 7, side 0 | 320,120,192,192 | none |
| 7, side 1 | 232,168,384,96 | none |

UVs (texels): side 0 = (0,0)..(256,256); side 1 = (0,128)..(512,256).

### 4.3 Quad and state
- **The picture is smaller than the box.** Drawn size = (w*w/uw, h*h/vh), centred on the box centre, uw/vh = UV span.
  Side 0: 144x144; side 1: 288x72. (FACT: measured on captures; the frame art around it is UI.)
- Bilinear, vertex colour 128 (neutral), **no blending** (ALPHA 0x0A), alpha test A >= 0x40 (TEST 0x2040B, fail = keep,
  no depth test). So layers are hard cut-outs, higher layer on top.
- Prototype vs captures (pixels of the sheet's colour, threshold 64, bilinear): STRIPE1/2/3 bonnet, STRIPE1 and BRUSH1
  side differ in 6..30 edge pixels; SET3 (two layers, ids 6,7) matches with layer 1 over layer 0 and not reversed.
- The "ART FACTORY GRAPHICS" badge is a UI-package object (dress_up_shop.md 4.2, FUN_00263A20), not part of the view.

## 5. On the car

### 5.1 Composition (FACT; EE, FUN_0017A860 -> FUN_0017C540)
Every car LOD package (LOD0..LOD3) has in its texture bank two **reference-only blocks: block 1 = bonnet sheet, block 2
= side sheet** (PSMT8). The loader allocates real buffers for them (zeroed) and composes the pictures into them:

| car LOD | block 1 | block 2 | source picture |
| --- | --- | --- | --- |
| LOD0, LOD1 | 256x256 | 512x256 | pic 0 |
| LOD2 | 128x128 | 256x128 | pic 1 |
| LOD3 | 64x64 | 128x64 | pic 2 |

For each side, layers L = 0..4 in order (empty layers skipped):
```
CLUT[48*L + i] = colour i of layer L's picture (recoloured if hue < 360), i = 1..47
for each texel: k = source index
    if k != 0 and (dst == 0 or alpha(source CLUT[k]) >= 0x40): dst = 48*L + k
```
- One 256-entry CLUT per side; layer L owns entries 48L..48L+47. Later layers win where they are opaque (alpha >= 64);
  over empty texels any non-zero index is written, so anti-aliased alpha survives there.
- **Carbon bonnet** (`rec+0x32` == 1): before the layers, chunk 0 of TOC 16 is written into block 1 (all texels,
  CLUT entries 240..255, 16 greys, alpha 128). Then sheets replace carbon only where alpha >= 64. No carbon under
  side sheets.
- Sheet masks: bit (5*side + L) set when id != -1. A luster flag per side is set when any layer with a sheet on that
  side has its luster bit (so LUSTER acts on a whole side).

### 5.2 Which sub-parts (FACT)
Sub-parts with header flag **0x80** (e.g. flags 0x4D0) carry a second texture record at +0x70. They are the normal body
sub-parts, drawn twice; no extra geometry. Selection by the paint mask (+0x04):

| mask | part | second texture | enabled when (run-time state bit 0x10) | LUSTER bit used |
| --- | --- | --- | --- | --- |
| 0x1, 0x2, 0x4 (no 0x10/0x20) | body sides/body | own bank, block 2 | side 1 has a sheet | side 1 |
| 0x11, 0x12 (bit 0x10) | bonnet | own bank, block 1 | side 0 has a sheet, or carbon bonnet | side 0 |
| 0x20, 0x21 (bit 0x20) | boot lid | shared bank 0 block 0 (carbon weave, repeat) | `rec+0x33` == 1 | - |

- "own bank" = the LOD's own package (bank 1 = LOD0, 2 = LOD1, ...). Without a sheet the sub-part draws once.
- Almost all of these are in mesh 0. A few models also have them in other body meshes of the same package (14, 15, 51,
  52, 55, 56; 51/52 are optional body-part slots, see `mesh_order` in garage3d.cpp). Meshes without the flag get no
  sheet (car 0: 51/52). Rule: honour flag 0x80 on whatever mesh is drawn.
- Wide-body cars are separate model packages (car_model_id with flag 1) with the same sub-part rule (scanned).
- LOD1 (mirror car) has the same sub-parts, so reflections show the sheets (seen on the captures).
- Car ids without any 0x80 sub-part: 190..218, 245, 247 (of 0..263).
- Carbon bonnet also changes the bonnet paint: mask 0x10 takes the car's appearance record at +0xA2 (boot: 0x20).
- For 8 model ids (table 0x396F90) the loader hides the bit-0x10 sub-parts on LOD1 and lower in the single-car load
  kind (GUESS: meaning of that list).

### 5.3 UVs (FACT)
The vertex stream has V4-16 per vertex = (u, v, u2, v2), each /4096. Base texture uses (u, v); **the sheet uses
(u2, v2)** (region clamp to the block size). Sample on car id 0 (car front = +X, up = +Y):
- bonnet: u2 across the width (u2 = 0 at +Z, 1 at -Z); v2 along the length.
- sides: u2 = 0 is at the front on both flanks. **+Z = the car's right flank = v2 0..0.48 (top half); -Z = left =
  v2 0.50..0.98 (bottom half).** (+Z/half: FACT from the vertices. "Right": derived — seen from the right the front is at
  the viewer's right, so the picture is mirrored there and only the half with mirrored text reads correctly; it also
  matches a right-handed X-front, Y-up frame.)

### 5.4 Draw (FACT: VU1 program at 0x16A8, the body-paint program)
Per sub-part, in this order: **1. base paint** (lit, paint colour) -> **2. sheet pass** -> **3. environment reflection**.
Sheet pass (same positions, so same depth):
| item | value |
| --- | --- |
| PRIM | 0x3C: textured Gouraud strip, fog, **ABE = 0 (no blending)**; the record's ALPHA 0x98 has no effect. The packet builder (FUN_00199700) takes the second pass's PRIM from the record unchanged; the capture's bright sheet colour agrees (the blend 0x98 with dest alpha 9 would be nearly black) |
| texture | composed block, bilinear (draw flags 0x800040) |
| TEST | 0x5040B: alpha test A >= 0x40 (fail = keep), Z >= |
| vertex colour | the same scene lights on the vertex normal, material = white (128): **not** multiplied by paint colour or qw54 |
| output | rgb = sheet * light / 128, replacing the paint |
| alpha write | NORMAL: masked (FRAME alpha mask 0xFF). LUSTER: written = texel A * vertex A / 128 |

Vertex alpha of the sheet pass = 128 is a GUESS (constant qw1.w of the VU program; the car threshold 64 rests on it).

**LUSTER** changes only that alpha write. The reflection pass (body class A, ALPHA 0x58: Cd + env * Ad/128) uses
destination alpha. NORMAL leaves the body atlas alpha (small; 9 at most paint vertices of car 0), so sheets reflect like
the paint. LUSTER replaces it with the sheet alpha (255 on opaque texels), about 2x the environment picture: a strong
gloss. No other material value changes. (Mechanism FACT; visual strength not measured.)

### 5.5 Where it applies / race (FACT unless marked)
Composition is part of the car resource loader (type 2). Each caller of its set-up (FUN_0017F850 -> FUN_00175D00) passes
a byte pair {kind, lodSet}; lodSet 0 / 1 / 2 loads LOD mask 0x3 (LOD0+1) / 0x1E (LOD1..4) / 0x12 (LOD1+4). Stickers are
composed only when kind == 1; sheets in every case.
| caller | kind, lodSet | use |
| --- | --- | --- |
| 0x366E30 (3D car view) | 1, 0 | menus |
| 0x13A0D0 (loops over several cars) | 0, 1 | GUESS: race |
| 0x3654D0 | 0, 2 | not identified |
| 0x3631A0 | 1, 3 (mask not set by this value) | not identified |

Compose into every LOD that is loaded (LOD4 has no sheet blocks). The body-paint VU program (0x16A8..0x1CD8) is byte
for byte the same in the race microcode image, so the sheet pass is identical there.

## 6. Native implementation notes
1. `formats/car_parts::fill_pictures`: compose blocks 1 and 2 (LOD0 and LOD1) from the record with section 5.1 + 3
   (RGBA + raw alpha is enough; keep the >= 64 rule). It already loads the carbon picture into block 1: make it the first
   step of the same composition.
2. `formats/car_material`: today the second record is used only for carbon. Enable it for sides (side 1 has a sheet) and
   bonnet (side 0 or carbon), with the second UV pair (`carbon_index` path in `model_gpu`).
3. The pass must be **opaque with alpha test** (5.4). `model_gpu.cpp` draws the carbon overlay with a destination-alpha
   blend; by PRIM 0x3C that blend is off in the game. Re-check the carbon bonnet against a capture.
4. LUSTER: write the pass's alpha into the target; NORMAL: keep destination alpha (colour write mask).

## 7. OPEN and how to settle
| item | how |
| --- | --- |
| sheet-pass vertex alpha, LUSTER strength | PCSX2_ref capture NORMAL vs LUSTER of one car (du3 views), compare after implementing; or GS trace of the sheet A+D / XYZ-RGBAQ packet |
| composed texture check | at run time: car object +0x40C = LOD0 texture set; its word at +0x1C is the entry array (0x70 per block); block 1 image pointer at array+0xCC, block 2 at array+0x13C (TIM2 header there; CLUT and indices) |
| which loader the race uses | GS trace of a race with a sheeted car (block sizes show the LOD) |
| view class 0x3E31B0 camera tables (0x3CAAC0, 0x3CAB00) | read from the ELF when the full-car views are built |
