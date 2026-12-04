# KAIDO3 2D UI object engine: file format, object model, text, scene script, porting recipe

Status: the "LOAD SYSTEM DATA" screen (oracle frames 52-168) is rebuilt **without any recorded trace** by
`native/tools/compose_load2.py` (default mode) from `native/tools/kaido_ui.py` (format reader) and
`native/tools/kaido_ui_scene.py` (scene model + renderer glue): **min 51.9 dB, mean 57.8 dB over frames 52-168**
(reference: oracle frames, `build/native_ref/frames_boot`; every frame >= 51.9 dB, the 35 dB bar is cleared by 17 dB).
Everything is read from the user's `BUILD.TOC/BUILD.DAT`; no game bytes are stored in tracked files.
Items marked **[fact]** were verified against the oracle (trace, RAM dumps, rendered frames), **[measured]** are
game-logic constants fitted to the oracle (timings, small tables), **[guess]** are not verified.

## 1. Resource packages (TOC 19669, 19654, 19503, 19298, 19308) **[fact]**

One container format for every UI resource. Little endian.

```
0x00 u32 0x0C                      offset of the count block
0x04 u32 meta_size                 tables end at 0x0C + meta_size
0x08 u32 image_size                size of the TIM2 stream
0x0C u32 n_frames, n_t0, n_t1, n_t2, n_t3
0x20 frames  n_frames x 20 B       {image u32, u0 f, v0 f, u1 f, v1 f}     UV frame = picture index + rectangle (0..1)
     cmds    ncmd x 12 B           {cmd u32 (= its index), type u32 (0..3), idx u32}    ncmd = n_t0+n_t1+n_t2+n_t3
     t0      n_t0 x 0x68 B         Sprite   (textured rectangle)
     t1      n_t1 x 0x48 B         Group    (list of parts, translation/scale/alpha node)
     t2      n_t2 x 0x10C B        Shape    (flat coloured polygon, count + vertex array)
     t3      n_t3 x 0x4C B         Text box / helper (x y at +8/+12, w h at +0x20/+0x24)
     comps   (n_t1+1) x 20 B       {group id i32, first_part u32, n_parts u32, w u32, h u32}   last row id = -1 = root
TIM2 stream at 0x0C+meta_size: "TIM2", version 4, format 1 (pictures start at +0x80), u16 picture count
```

Sizes verified: TOC 19669 = 28 frames, 39 sprites, 19 groups, 7 shapes, 4 text boxes, 22 pictures; the arrays end exactly
at `meta_end` for 19669, 19503, 19308 (19654 and 19298 carry 4 extra bytes of padding before the TIM2 stream).

**Cmd table / composites.** A group `k` owns the parts `first_part .. first_part+n_parts-1`; part `p` is `cmds[p] =
(p, type, idx)`, i.e. the part is object `idx` of array `type` (0 sprite, 1 group, 2 shape, 3 text box). Groups nest
(the root row id -1 lists the top-level parts). This is also the id space of the property setters (`FUN_001ED860`:
`scene+0x60 + cmd*12` = `{id, type, idx}`, objects at `scene+0x4C` (t0, stride 0x68), `+0x54` (t1, 0x48), `+0x48` (t2,
0x10C), `+0x50` (t3, 0x4C)).

**TIM2 pictures** (`Picture` in kaido_ui.py): header `{total u32, clut_size u32, img_size u32, hdr_size u16 (0x80),
colours u16, ..., img_type u8 @+0x13 (4 = PSMT4, 5 = PSMT8), w u16 @+0x14, h u16 @+0x16, TEX0 u64 @+0x18}`, then the
image, then CLUT banks (PSMT4: 64 B = 16 RGBA32 colours per bank, PSMT8: 1024 B per bank in CSM1 order, GS alpha
0x80 = opaque). **Byte +0x10 of the picture header: bit 4 set = the pixel data is stored in the GS block-swizzled
order of its texture format** (the game uploads such pictures as CT16 words of w/2 x h/2 for PSMT4, CT32 words of w/2 x
h/2 for PSMT8, buffer width `pow2(w)/64` units); clear = plain row-major rows (low nibble first). This explains the
63 "fixed-stride crop" upload sources of load_system_data.md section 16: they are whole TIM2 pictures
(19654 +0x12AD0.. = 344x256, +0x1D7D0 / +0x23CD0 = 320x160, +0x2A1D0 = 320x200, +0x31FD0 = 320x56, +0x1050 = ring
PSMT8 240x224 with 18 CLUT banks at +0xE250 (+1024 each)). To decode swizzled pictures kaido_ui_scene.picture_tex
re-uses the GS addressing model of compose_load.Vram (write as CT16/CT32, read as PSMT4/PSMT8). In C++ do the
swizzle table once at load time (or keep the bytes and use the GS formula) and store a linear RGBA/indexed image.

## 2. Object model **[fact]**

All of Sprite/Group/Shape share a 0x48-byte node header (property ids = indices of the setter table at `0x3C3910`,
8 bytes each `{byte offset, is_float}`; FUN_001EDC40/1EDE20/1EDF90/1EBB30 write through it):

| Offset | Prop | Meaning |
|---|---|---|
| +0x00 | 0 | sprite: UV-frame index; group: group id; shape: vertex-count related |
| +0x08/+0x0C | 2, 3 | x, y (float, pixels, relative to the parent group origin; the parent anchor is its own origin) |
| +0x20/+0x24 | 8, 9 | width, height (int, texture pixels) |
| +0x28/+0x2C | 10, 11 | anchor offset (px, **added to x,y before scaling**; ring and bokeh use -w/2,-h/2 = centred) |
| +0x30/+0x34 | 12, 13 | scale x, y (wide panel edges use 15.5 and 7.5 to stretch a 32 px cell) |
| +0x38 | 14 | rotation (unused here) |
| +0x3C | 15 | alpha (float, 1.0 = opaque, multiplied down the tree) |
| +0x40/+0x44 | 16, 17 | runtime flags (+0x40 = draw layer: 0xE/0xF backdrop pictures, 0 UI) |

Sprite tail (+0x48..+0x64): constant 1, texture rect size (w, h) twice, CLUT select, mode 2, modulation colour
0x00BBGGRR (0x808080 = neutral, -> GS vertex colour 128). Shape tail: `u32 count` at +0x48, then **2*count**
`{x f, y f, ARGB u32}` entries forming one triangle strip (colour word `0xAARRGGBB`); for quads (count 4 with 4 entries read)
the order is BR, TR, BL, TL (the strip order of the emitter). Text box: kind 0x22 (34) or 0x12, size = layout box.

**Draw order [fact]:** depth first, **parts in reverse order** (last part drawn first), recursively. Group 18 of TOC
19669 `[60 text container, 61 title, 62 frame, 63 shadow]` is drawn 63, 62, 61, 60; the backdrop root of 19654
`[9 bokeh, 10 tiles, 11 tiles, 12 vignette, 13 ring, 14 picture, 15 background gradient]` is drawn 15 ... 9
(matches the oracle's 139-item order).

**Emitter conversion [fact] (FUN_001989A0 + FUN_001A0BA0, 17-qword packet; 1989A0 is also the glyph emitter called by the
text drawer FUN_00209D90):** quad = triangle strip TL, BL, TR, BR (PRIM 0x154: strip, TME, ABE, FST), 1/16 pixel fixed
point from float with truncation, UV in 1/16 texel (`frame.uv * picture size`), ALPHA = (Cs-Cd)*As+Cd (0x44), TEST 0x30000,
CLAMP region (0..w-1, 0..h-1) with bilinear filter, vertex colour (128,128,128,round(alpha*128)). Shapes use
`a = floor(((a8+1)>>1) * node_alpha + 0.5)`, Gouraud untextured.
Stage geometry: backdrop = full-resolution frame buffer (fbp 0): `x - 0.5, y - 0.5`; panel/text = the 640x224 field
buffer (fbp 140 even / 210 odd vsync): `x - 0.5, y/2 - 0.25` (all heights halved: the panel is authored at 640x448).
Event offset `ofy = base + 8` on even vsyncs (half-pixel field shift), vertices identical on both parities.

## 3. Text system **[fact]**

* Font = TOC 19068. Cells of 352 B (32x22 PSMT4, 22x22 used) from file offset **0x1B0**, **cell index = text code**
  (the earlier "glyph offsets from +13456" were the cells of code 37 and up). Codes 0..36 = space(0), digits(2 = '1', 3 = '2' verified;
  1 = '0' presumably), quotes, brackets; 37.. = A-Z, a-z, symbols, kana (143 = no, 211 = wo, 235.. = katakana),
  kanji (JIS order). Header `{4, 3, 22, 22, 32, 22, 0, 0, 0x1B0, 0x30, 0x160, 0x40}`; six 16-colour CLUT banks of 64 B at
  0x30; **bank 0** (alpha ramp 0..0x7D over black) is the screen's text colour, so the text is black with the
  coverage in the CLUT alpha.
* Strings = **TOC 19075** (529,946 B, 9,586 messages; 19076 is a subset): arrays of u16 codes, message = codes up to
  0xFFFF. Control codes: **0xFFFE** line break, **0xFFFB** insert the caller's prefix string (message 365 =
  "KAIDO no shisutemu deeta"), **0xFFFA** insert the memory-card slot digit (code 1 + slot), 0xFFFD n palette select,
  0xFFFC n alpha. Messages on this screen: **334** (checking: prefix + "wo" / "checking..." / "MEMORY CARD slot 1 no" /
  '"PlayStation 2" senyou memory card (8MB) wo' / "nukanaide kudasai") and **347** ("LOAD chuu desu" in line 1; message
  numbers 334-336 and 337.. are variants for other card slots / states **[guess]**, only 334 and 347 occur in the oracle path).
  The same table is in RAM at 0xCEB200 (present in the vsync-70 dump).
* Layout (text box = type-3 object #0 of TOC 19669: x 56, y 142, w 528, h 132): lines are 22 px high, the block is
  centred vertically `top = y + (h - 22*n)//2`, every line is centred horizontally `x0 = x + (w - W)//2` with
  `W = sum(advance)`, advance **11 px for codes < 130, 22 px otherwise** (code 130 = value in the header of the width table
  TOC 19073, which is not needed for this screen). Glyph sprite: 22x22 px (22x11 in the field buffer), prim 6, TEST 0x3000D
  (alpha test != 0), UV (0,0)-(22,22), region clamp 0..21. Verified on all five lines of both messages: glyph counts
  14/10/16/30/10 and 22/16/30/10, widths 253/220/220/440/220, positions exact.
* The 22,201 draws' "glyph sprite preceded by a 32x22 upload" of load_system_data.md: the game keeps a small glyph-cell cache
  in VRAM block 0; a native renderer needs none (draw the cell directly).
* Text drawer FUN_00209D90(x, scene, y, fontobj, alpha, string): codes 0xFFFD set the colour, 0xFFFC sets the alpha,
  0xFFFE/0xFFFF end markers, glyph = code - `font+0x82` (37 here), advance from `font+0x324` (short table) or the cell width.
  Scene text API (FUN_00222440/222260/2227C0, FUN_001EBBA0/1EBDD0): menu item commands set properties of the
  scene instance (0x24C bytes each, `*0x4FB180 + FUN_00205C00(id)*0x24C + 4`).

## 4. Scene script of this screen **[measured]**, timeline `t = vsync - 62`

| Object (file) | Track |
|---|---|
| root group 18 of 19669 (panel, at (320,224)) | scale 0 -> 1 = smoothstep(t/15) (RAM dump at vsync 70: 0.549934 = S(8/15), exact). Panel visible vsync 62-140 |
| group 17 (shadow) | alpha 0.8 (patched at run time, file has 1.0; RAM dumps confirm) |
| 19654 picture 344x256 (part 14) | alpha 0.6 * S(t/30), drawn from vsync 63 |
| 19654 group 1 (three 320x200 / 320x56 tiles) | x offset -320 -> 0 = S(t/40), alpha 0.3 |
| 19654 group 2 (two 320x160 tiles) | y offset +64 -> 0 = S(t/30), alpha 0.3*S(t/30), from vsync 63 |
| ring (part 13, PSMT8) | from vsync 93, alpha 0.4*S((v-92)/30); CLUT bank = file bank b(v), steps at v = 93:7, 94:8, 99:9, 103:10, 107:11, ... 132:17, 139:0, 142:1, 146:2 ... (about 4.17 vsync/bank) |
| vignette quad (part 12) | static, alpha 0.7529 * 51 -> 38 |
| text | message 334 at vsync 92-122, message 347 at 123-138; nothing afterwards |
| progress bubbles (group 15, 6 sprites + 6 octagon shapes) | vsync 124-138: alpha S((v-123)/10); the right bubble's shape colour goes from (11,121,146) to (27,47,133) in 14 steps (table `BUBBLE_MIX`) |
| fade | black overlay A = 128 -> 12 over vsync 62-80, 0 until 140, min(128, floor(3.2*(v-140))) until 180 (load_system_data.md section 11) |
| bokeh (part 9, 4 sprites 48x48, alpha 0.2) | **generated** from TOC 19654 group 0 (vertex alpha 26 from vsync 93); leg timings fitted, see load_system_data.md section 18 |

The state machine behind "checking -> LOAD": `FUN_001EC420(scene)` switches on the state word `scene+0x1574`
(1 = menu items set up through FUN_001EBDD0/1EBBA0, 2 = running, 3 = result), message/slot selection through
`scene+0x15DC/0x15E0/0x1578`. The vsync numbers 123/124 above are measured; the tween code, the owner of the fade slot
`0x4C2210` and the exact trigger for the message switch were **not located** (see section 6).

## 5. Verification summary

`python -I native/tools/compose_load2.py --game game` (about 35 s): frames 52-168, **min 51.91, mean 57.78 dB**,
worst 116 (51.9), 117, 115, 125, 114. Without drawing the bokeh sprites; with the ring CLUT bank 11 steps (vsync 107-110)
taken from the plain file bank although the game overwrites that CLUT slot with a rotating window (error below the noise).

## 6. C++ porting recipe (SDL_GPU)

1. **Load time**: read the package (section 1); for every picture decode to an RGBA8 texture per (picture, CLUT bank):
   PSMT4 -> 16 colours of the bank, PSMT8 -> 256 colours (CSM1 order: `pal[e] = file[(e & ~0x18) | ((e & 8) << 1) | ((e & 0x10) >> 1)]`),
   undo the swizzle of pictures with header bit 0x10 once (CPU) and cache. Alpha: GS 0x80 -> 255 (`min(255, a*255/128)`).
   Keep the texture linear-filtered with clamp-to-edge (the GS region clamp cell), no mipmaps. The font (19068) becomes one
   atlas: 2070 cells of 22x22, palette bank 0 (black RGB, alpha from CLUT) -> glyph = black quad with coverage alpha.
   The ring needs 18 RGBA textures (one per bank; 240x224 each, 215 KB total) or a 256x18 palette texture sampled with a
   shader (R8 index texture + palette row `b(v)`), which makes the rotation free.
2. **Per frame**: build the draw list by walking the object tree (reverse part order), applying the tracks of section 4,
   then emit quads (two triangles TL,BL,TR,BR) with vertex colour (1,1,1,alpha) and shapes as flat triangle strips.
   Blend: `src*a + dst*(1-a)` for every UI draw (GS 0x44), the glyphs need no special blend (alpha test != 0 only).
3. **Frame structure** (needed only to match the oracle): backdrop into an offscreen 640x448 target (clear black, background
   gradient quad 105/163 grey, picture layers), field copy with a 2-row box filter, panel + text drawn at half height into the
   field target, fade quad last. A progressive native renderer can draw the panel and text at full height directly onto the
   backdrop (heights are authored for 640x448), skipping the field/parity logic: use pixel centres, drop the 0.5/0.25 px offsets.
4. **Text**: decode messages from TOC 19075 once, resolve 0xFFFB/0xFFFA, lay out with the rule of section 3 (floor division
   for the centring), draw glyph quads at 22x22 (full height) per cell.
5. Keep the scene script as data: `{object id, property, start, duration, from, to, curve}` rows (section 4); the oracle
   shows plain smoothstep S(t)=t*t*(3-2t) with durations 15/30/40/10 and a 62-vsync start.

## 7. Facts vs guesses, what is left

Facts: package format and counts, cmd/group/part model, node fields, reverse draw order, emitter conversions, picture swizzle
flag, font cell/CLUT layout, message format and ids 334/347/365, layout rule, advance 11/22, panel/picture/bubble/ring
geometry (rendered frames match to > 51 dB).
Measured (not found in code): all tween parameters of section 4, `RING_STEPS`, `BUBBLE_MIX`, message switch time, the
threshold 130 of the half-width rule (any value between the largest half-width code used (88) and the smallest full-width
code used (180) reproduces the oracle).
Not done / open: (1) bokeh path; (2) the script code that issues the tweens (probably `FUN_001EC420` and its callees through
`FUN_001ED860(value, scene, cmd, prop)`, scene instance array at `0x4FB180`, scene state at `iRam4C97F0+0x1560..0x15F0`);
(3) owner of the fade slot `0x4C2210` (not found; the fade is generated from the measured table); (4) the 0xFFFD/0xFFFC
colour and alpha codes (not exercised); (5) other layouts (type-2 shapes with more than one strip, rotation, nested
scale) are implemented by the model but untested.

## Engine extensions found with the mode-select screen (marked, see scenes/mode_select.md 15-17)

* Motion-bank sequences: `kaido_ui.Sequence` / `MotionBank` parse the TOC 19297 key tables (types 0 linear, 1 smoothstep,
  2 hold; value kept before the first key, last value held after; looped sequences use c % (length + 1)).
* Property 23 on a sprite (word +0x5C) is the CLUT bank select; tweens never rewrite CLUT bytes.
* Property 7 on a sprite (obj 18, sequence 3, 448 -> 0) acts as a vertical wipe of the old picture (visible only above
  screen y = value). [GUESS for the exact semantic; reproduces the oracle.]
* Two-stage frame: layer >= 0xC objects are drawn full resolution into fb0, copied (2 taps) into the half-height field
  buffer, other objects are drawn into the field buffer at x - 0.5, y / 2 - 0.25.
