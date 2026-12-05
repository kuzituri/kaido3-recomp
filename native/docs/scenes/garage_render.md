# GARAGE (screen 0x0A): per-frame GS draw recipe (oracle trace analysis, 2026-12-06)

Source: fixed oracle GS traces `build/native_ref/trace_garage_gt{1,2,3}/gs_trace.txt` (GARAGE ctor V2093). Frame numbers: the task gives F = V - 13; in `frames_garage_menu` the measured offset is **F = V - 11** (FACT, two checks: the black fade starts rising at F2083 = V2094 ... V2093 -> F2082.5, and the highlight move caused by the RIGHT at V2400 appears at V2401 = F2390). Frame numbers below use F = V - 11 unless marked.
Scratch scripts and pickles: `build/native_ref/garage_render/` (`gp.py` parser, `runs.py`/`cls*.py` class tables, `bbox.py`, `cmp.py`, `gt3ui.py`/`uidiff.py`, `vd.py`). Not committed.
Marks: **FACT** = read from the trace/frames, **GUESS** = inferred. Draw index `i` = the trace's `draw=` counter inside one vsync (resets to 0 each vsync).
Register decodes (FACT, from the raw words): TEST = ATE[0] ATST[1..3] AREF[4..11] AFAIL[12..13] ZTE[16] ZTST[17..18]; ALPHA = A,B,C,D[0..7] + FIX[32..39]; CLAMP/TEX1 as in the GS manual.

## 0. Summary (what a native renderer has to do per frame)

1. **3D target** `T3` = 640x448 PSMCT32 (FBP 0). Clear colour (17,16,15,a128) + depth 0. Draw the 2D backdrop (gradient + 2 art images) into it.
2. Build the **environment map** `E` = 256x256 PSMCT32 (FBP 280, ZBP 312): clear, add 2 glow/sky textures (one of them vertically flipped).
3. **Mirrored car** (floor reflection) into `T3`: whole car again, world-Y mirrored (screen y' = 586.6 - y), reversed winding, vertically flipped env layers.
4. **Floor sprite** (256x256 PSMT8 stretched over 640x192, y 223..415, alpha from the texture) into `T3`; it also rewrites depth = 0 in that band, so the real car is not occluded by the reflection.
5. Rebuild `E` with the two layers' flip state swapped, then **shadow** (55 Gouraud black triangles, vertex alpha 79/0, no depth write), then the **real car** (lit pass + additive env pass per batch).
6. **Composite** `T3` into the field buffer (640x224) with a 2-tap vertical box (two passes 0.5*Cs and +0.5*Cs, v offset 1 line), draw the **2D menu** (204 draws, 224-line field space), then the 20-strip **black fade overlay** (alpha 0 in steady state).
7. Every vsync is a full re-render (both parities); the turntable moves 360 deg per 1440 vsyncs.

There is **no bloom** in this screen (Q3). The "bloom chain" of garage.md 7.4 is the environment-map buffer (fbp=280) built from two textures.

## 1. Display / field handling (Q2, partly FACT, partly from DESIGN.md)

| item | value | mark |
|---|---|---|
| 3D target `T3` | FBP 0, FBW 10 (640 px), PSMCT32, 640x448, scissor (0,639,0,447); 140 pages (1,146,880 B) | FACT |
| 3D depth | ZBP 140 (even vsync) / 210 (odd vsync), PSMZ16S (0x3A), ZTE on, ZTST GEQUAL (0x50000) for all car draws; ZMSK=0 | FACT |
| env buffer `E` | FBP 280, FBW 4 (256 px), PSMCT32, scissor 0..255 (strips 0..12, 13..25, ...), ZBP 312 PSMZ16S ZMSK=0, XYOFFSET (1920,1920) | FACT |
| display field buffers | even vsync V2160: FBP 140 (also ZBP 140; the Z written during 3D is overwritten by the composite), odd V2161: FBP 210; FBW 10, PSMCT32, scissor 0..639 x 0..223 (224 lines), ZBUF zmsk=1 | FACT |
| boot-time registers seen in the traces (lines 373..400, not inside the V2160 window) | DISPFB2 = 0x14d2 (FBP 210, FBW 10, PSM 0) / 0x148c (FBP 140); DISPLAY2 DW=639 DH=223 (640x224), SMODE2 = 3 (INT=1, FFMD=1 field mode), PMODE = 6 (EN2, CRTMD 1) | FACT (boot writes; GARAGE-time DISPFB not in window) |
| presented frame | woven from the two field buffers by row parity (DESIGN.md 751..753: even rows from FBP 210, odd from FBP 140) | FACT in DESIGN.md, not re-traced here |
| field jitter | 3D target even vsync: XYOFFSET y = 29192 (1824.5 px), odd vsync 29184 (1824.0): the scene is rendered with a 0.5 px vertical offset between parities; UI draws use y offset 30984 (even) / 30976 (odd) in field space (UI y = 139.25 even, 139.75 odd) | FACT |
| composite resample (per field) | even: pass-1 v = 9/16 .. 7177/16 (0.5625 .. 448.5625), pass-2 v + 1 line (25/16 ..); odd: pass-1 v = 1/16 .. 7169/16 (0.0625 ..), pass-2 17/16 ..; u = 32*i .. 32*i+32 (strip i, 20 strips), screen x = 32*i-0.5 .. 32*i+31.5, y 0..224 | FACT |

Native progressive path: render `T3` once at 640x448 without jitter; treat the composite as a 2:1 vertical box filter of two adjacent rows only if bit-matching the oracle fields is required (compare_native.py is deinterlace-aware). UI field y -> frame y: 2*y (DESIGN.md 607: "y - 1 for field-stage items").

Common state (FACT, all 18070 draws of V2160): PSM(frame)=0, FBMSK=0, FBA=0, PABE=0, DTHE=0, COLCLAMP=1, AA1=0, FIX=0, TFX=0 (MODULATE), TCC=1 (RGBA) wherever TME=1. Primitive type 4 = triangle strip, each trace draw is ONE triangle (3 vertices); type 6 = sprite (2 vertices).

## 2. Draw groups of V2160 (even parity; V2161 differs only by the parity items of section 1 and by the triangle counts)

Total 18070 draws in V2160 (18074 in V2161). Boundaries move per vsync (culling changes with the angle); find them by the markers in section 2.1.

| id | draws (V2160) | prim | target | ZBUF zmsk | TEST (decode) | ALPHA | TEX0 / TEX1 / CLAMP | what (FACT unless marked) |
|---|---|---|---|---|---|---|---|---|
| G0 | 0..19 | sprite x20, 32 px wide strips (x 32i..32i+32, y 0..448) | T3 | zbp140, zmsk=1 | 0x31001 (ATE NEVER, AFAIL=FB_ONLY, ZTE ALWAYS) | - (ABE=0) | TME=0, rgba (0,0,0,0) | colour-only clear of T3 to 0 |
| G1 | 20..39 | sprite x20 same strips | T3 | zmsk=0 | 0x30000 (ZTE ALWAYS) | ABE=0 | TME=0, rgba (17,16,15,128), z=0 | colour + depth clear: RGB (17,16,15) A=128, Z=0 |
| G2 | 40..41 | tri strip x2 (quad), Gouraud | T3, xyoff (1728,1824.5) | zmsk=0 | 0x30000 | 0x44 (Cd+(Cs-Cd)*As) | TME=0; vertex colours TL 143, TR 165, BL 133, BR 154 (grey), A=128; screen x -0.5..639.5, y -1..447 | background gradient (opaque) |
| G3 | 42..43 | tri x2 (quad) | T3 | zmsk=0 | 0x30000 | 0x44 | TME=1 FST=1, tbp 10688 tbw 8 PSMT8 tw9 th8 (512x256) cbp 10656 (CT32) csa 0, CLAMP region 0..319 x 0..223, TEX1 0x261 (bilinear), uv 0..320 x 0..224 texels over the whole 640x448, vertex rgba (128,128,128,38) | backdrop art image #1 at alpha 38/128 (0.30). Uploaded this vsync: 320x224 8-bit (GSTRANS dbp 10688 dbw 4 rrw 160 rrh 112) + 256-entry CLUT (dbp 10656, 16x16 words) |
| G4 | 44..47 | tri x4 (2 quads) | T3 | zmsk=0 | 0x30000 | 0x44 | tbp 11200 (CLUT cbp 10660), same size/clamp/TEX1, rgba (128,128,128,90); quad L (draws 46,47) x -0.5..319.5, quad R (44,45) x 319.5..639.5 with u reversed (320 -> 0); both y 47..271, uv 320x224 | backdrop band image #2 (mirrored about the screen centre line), alpha 90/128 (0.70) |
| G5 | 48..67 | sprite x20, strips 13 wide (scissor 0..12, 13..25, ... 247..255; y 0..256) | E | zbp 312, zmsk=0 | 0x30000 | ABE=0 | TME=0 rgba 0, xyoff (1920,1920) | clear E (RGBA 0, Z 0) |
| G6 | 68, 69 | sprite x2, (-0.5,-0.5)..(255.5,255.5), scissor 0..255 | E | zmsk=0 | 0x30000 | 0x48 (Cd + Cs*As) | 68: tbp 15872 tbw 4 PSMT8 tw8 th8 cbp 15840, CLAMP region 0..255, TEX1 0x261, uv (0,4096)->(4096,0) = **v flipped**, rgba (128,128,128,128). 69: tbp 16128 tbw 2 PSMCT32 tw7 th7 (128x128, re-uploaded this vsync: GSTRANS dbp 16128 dbw 2, 128x128 words), uv (0,0)->(2048,2048) (not flipped), rgba (255,255,255,128) = x2 modulate, 128 px stretched to 256 | environment map layers A (sky/room, static in VRAM, GUESS: TOC 2857 day / 2858 night image) and B (glow/highlight, GUESS), added into E |
| G7 | 70..7658 (7589 draws) | tri strip x7589 (3 vertices each) | T3, xyoff (1728,1824.5), scissor 0..639 x 0..447 | zmsk=0 | 0x50000 (ZTE GEQUAL), some 0x5040d / 0x51001 (see 2.2) | see 2.2 | see 2.2 | **mirrored car** = floor reflection (Q4). Lit triangles 4911, env triangles 2678. y range 259.5..405.5 |
| G8 | 7659..7678 | sprite x20, 13 px strips | E | zmsk=0 | 0x3100c (ATE off, ZTE ALWAYS, AFAIL FB_ONLY) | 0x58 (Cd + Cs*Ad) | TME=0 rgba 0 | Z=0, alpha channel := 0, RGB unchanged (Cs=0) |
| G8b | 7679 | sprite (-0.5,-0.5)..(255.5,255.5) | E | zmsk=0 | 0x33001 (ATE NEVER, AFAIL=RGB_ONLY) | 0xa9 (A=Cd, B=0, C=FIX=0, D=0) | TME=0 rgba 0 | RGB := 0. G8+G8b clear E to (0,0,0,0) again |
| G9 | 7680 | sprite (-0.5,223)..(639.5,415) | **T3** | zmsk=0 | 0x30000 | 0x44 | TME=1 FST=1, tbp 10688 tbw 4 PSMT8 tw8 th8 (256x256) cbp 10656, CLAMP region 0..255, TEX1 0x261, uv (0,0)->(4096,4096), rgba (128,128,128,128), z=0. Uploaded just before: 128x128 words at dbp 10688 + CLUT dbp 10656 | **floor**: 256x256 paletted RGBA stretched to 640x192; blends over the mirrored car by texture alpha; writes Z=0 over the band y 223..415 (FACT: zmsk=0, ZTE ALWAYS, z=0) |
| G10 | 7681, 7682 | sprite x2 | E | zmsk=0 | 0x30000 | 0x48 | 7681: tbp 15872 as draw 68 but uv (0,0)->(4096,4096) **not flipped**; 7682: tbp 16128 as draw 69 but uv (0,2048)->(2048,0) **v flipped**; rgba as 68/69 | env layers rebuilt with the flip state swapped (A normal, B flipped) for the real car |
| G11 | 7683..7737 (55) | tri strip x55, Gouraud, TME=0 | T3 | zmsk=0 | 0x51001 (ATE NEVER AFAIL=FB_ONLY: colour only; ZTE GEQUAL: depth tested, not written) | 0x44 | vertex rgb (0..1), vertex alpha 79 or 0, y 256..296, x 66..564 | **ground shadow** under the real car (darkens by As/128, max 0.62). GUESS (vertex data only); 55 draws in every traced vsync |
| G12 | 7738..17785 (10048 draws) | tri strip x10048 | T3 | zmsk=0 | 0x50000 / 0x5040d / 0x51001 | see 2.2 | see 2.2 | **real car**, y 147.8..293.2. Lit triangles 6281, env triangles 3767 |
| G13 | 17786..17805 | sprite x20, 32 px strips, y 0..224 | field buffer (FBP 140 / 210), xyoff (1728,1936) | zbp = FBP, zmsk=1 | 0x31001 | ABE=0 | TME=0 rgba 0 | clear the field buffer to black |
| G14 | 17806..17825 | sprite x20 | field buffer | zmsk=1 | 0x30000 | **0x40000000a8** (A=Cs,B=0,C=FIX,D=0, FIX=64: result 0.5*Cs, replaces) | TME=1 FST=1, tbp0 0 tbw 10 PSMCT32, tw10 th9 (1024x512 nominal), CLAMP region u 0..640, v 0..447 (0x6fc00a0000a), TEX1 0x61 (bilinear), TEXA 128/1, rgba (128,128,128,128), uv see section 1 | **composite pass 1**: sample T3, 640x448 -> 640x224, first tap row |
| G15 | 17826..17845 | sprite x20 | field buffer | zmsk=1 | 0x30000 | **0x4000000068** (A=Cs,B=0,C=FIX,D=Cd, FIX=64: Cd + 0.5*Cs) | as G14, v + 16/16 (one line lower) | **composite pass 2**; G14+G15 = 0.5*row(v) + 0.5*row(v+1) |
| G16 | 17846..18049 (204) | mixed, see 2.3 | field buffer, xyoff (1728, 1936.5) | zmsk=1 | 0x30000 (94) or 0x3000d (110: ATE, ATST GREATER, AREF 0: pass if A > 0) | **0x44** for all 204 | TME mostly 1 (PSMT4 / PSMT8 UI textures), FGE=0 | 2D menu (UI engine, same as HOME) |
| G17 | 18050..18069 | sprite x20, 32 px strips y 0..224 | field buffer, xyoff (1728,1936) | zmsk=1 | 0x31001 | 0x44 | TME=0, rgba (0,0,0,A), A = 0 in steady state | **screen fade overlay** (black, alpha A/128 blend; section 5) |

### 2.1 Markers to find the group boundaries in any vsync (FACT, valid for V2160, V2161, V2398..V2440)
- env buffer draws = draws with FRAME.FBP = 280: groups (48..69), (floor-8 .. floor-1, floor+1, floor+2) where `floor` = the sprite into FBP 0 with tbp0 10688, PSMT8, tw 8 (V2160: 7680, V2161: 7693, V2398: 7989, V2400: 8003).
- shadow = the 55 draws with TEST 0x51001 and ALPHA 0x44 right after `floor+2`.
- composite = first draw with tbp0 = 0, tw = 10, sprite; 40 draws; then UI.
- part 1 (mirrored) = draws 70..floor-22, part 2 (real) = shadow end +1 .. composite start - 1.

### 2.2 Car pass state per draw class (G7 and G12; FACT, counts from V2160)

All car draws: scissor 0..639 x 0..447, FOG enabled (FGE=1, FOGCOL 0,0,0) but **every vertex has F = 255** (no fog effect, FACT: only value seen in 30144 vertices), IIP=1 (Gouraud), STQ texturing (FST=0, q = 1/w in the vertex), TFX=0 MODULATE, TEX1 0x...261 (bilinear mag/min, no mip; the high bits are L/K, unused). ZBUF zmsk=0, ZTE on, ZTST GEQUAL; z values 2718..3599 (Z16S).

Per batch the GS sees N lit triangles followed by N env triangles with the **same screen positions** (draw k and draw k+N share xy; FACT for draws 70/80); the env triangles use context 2 (ctxt=1). Class counts (part 1 / part 2):

| class | TME ABE ctxt | TEST | ALPHA | texture | p1 / p2 draws | role |
|---|---|---|---|---|---|---|
| lit textured body | 1 0 0 | 0x50000 | - | tbp 14528 tbw 8 PSMT8 512x512 (tw9 th9) cbp 13062, CLAMP region 0..511 (various MINU/MINV bits per draw, e.g. 0x3f06d7fc007fc00a), vertex rgb 128-ish, A=128 | 1124-ish / 2025 pairs | painted body (LOD0 in part 2, GUESS LOD1 in part 1: the body triangle counts differ, the wheel triangle counts are identical at 530 pairs) |
| lit untextured | 0 0 0 | 0x50000 | - | (stale TEX0 in the trace) | many | glass-less parts, rims, underbody, Gouraud vertex colour |
| lit textured small | 1 0 0 | 0x50000 | - | tbp 15744 / 15808 PSMT4 128x128 (tw7 th7, cbp 15712 / 15776), 15648 PSMT8 128x128 (cbp 15554) | 449+430+... / 884 | tyres, wheels, small decals; uploaded to VRAM during the pass (GSTRANS at draws 2997, 5336, 13067, 15429) |
| alpha-key textured | 1 0 0 | **0x5040d** (ATE, ATST 6 = **GREATER**, AREF 0x40, ZTE GEQUAL: pass if A > 0x40) | - | tbp 13504 PSMT8 256x256 (tw8 th8) cbp 13066; 15648 / 15808 | 24+4+44+44+... / 41+12+88... | lamps / glass cut-out: pixels with alpha <= 0x40 (modulated alpha, texture alpha x vertex alpha 128/128) are discarded (AFAIL=KEEP: neither colour nor depth written) |
| translucent untextured | 0 1 0 | 0x50000 | **0x44** | - | 48 / 99 | glass, vertex alpha 63/85/110/128 (Cd + (Cs-Cd)*As), depth written |
| additive untextured | 0 1 0 | **0x51001** (colour only, depth tested, not written) | **0x48** (Cd + Cs*As) | - | 60 / 121 | glows (vertex alpha 128) |
| **env pass A** | 1 1 1 | 0x50000 | **0x8000000058** (A=Cs,B=0,C=Ad,D=Cd: Cd + Cs*Ad/128) | tbp 8960 (= fbp 280, `E`) tbw 4 PSMCT32 256x256, CLAMP 0x5 (WMS=WMT=1 clamp), TEX1 0x60 (bilinear), vertex rgba (255..240,.,.,**0**) | 1124 / 2025 | environment reflection, strength = destination alpha (the 3D target alpha at that pixel). GUESS: Ad = 128 over car pixels |
| **env pass B** | 1 1 1 | 0x50000 | **0x8000000048** (Cd + Cs*As) | same | 1554 / 1742 | environment reflection, strength = source alpha (vertex alpha 48 / 85 / 50 modulated by the E texel alpha) |

The order inside one pass is the VU1 batch order (body pairs, untextured pairs, glass, glow, wheels, small parts; draw ranges in section 2.4).

### 2.3 UI draws (G16, 204 draws, V2160; roles are GUESS from geometry, positions/state FACT)
All: ALPHA 0x44 (plain alpha), ZMSK=1, FGE=0; glyph sprites use TEST 0x3000d (alpha > 0 passes), others 0x30000; TEX1 0x340 (mag nearest) for 118 draws, 0x261 (bilinear) for 36 draws, the rest carry different K bits. Coordinates are field space (224 lines; frame y = 2*y).

| draws | geometry (x, y) | tex | what |
|---|---|---|---|
| 17846..17863 | 9 pairs, 64 x 32 at x = 31.5 + 64 i, y 139.25..171.25 | tbp 10720 PSMT4 64x64 csa 2 | 9 item tiles (right to left in draw order) |
| 17864..17865 | 80 x 40 at x 31.5..111.5, y 139.25..179.25 | tbp 10688 PSMT4 128x128 csa 10, vertex A = blink (see 6) | cursor highlight (HOME-like, 19328 pic 11) |
| 17866..17883 | 9 pairs 56 x 28, y 139.25..167.25, CLUT banks csa 9..1 | tbp 10784 / 10752 / 10720 PSMT4 | item icons (one CLUT bank per icon) |
| 17884..17887 | x -0.5..271.5 and 271.5..303.5, y 119.25..135.25, vertex A 90 | tbp 10688 csa 3 / 5 | white label bar behind the item name |
| 17888..17889 | x 31.5..223.5, y 99.25..115.25, A 77 | tbp 10816 PSMT4 256x32 | big "GARAGE" word |
| 17890..17901 | 12 sprites 32 x 8, y 124.25..132.25 | font atlas tbp 10688 512x128 PSMT4 | item name glyphs ("PLAYER'S CAR"), 12 sprites; 7 after RIGHT |
| 17902..17969 | 68 draws, 24 x 8 sprites / small quads at y 175..191 | tbp 10688 256x256 PSMT4 csa 0/3/4 | car spec block (4WD/TURBO, SPECIAL, RIVAL CAR 322, kg/PS/rpm/cc/kgm digits) |
| 17970..17977 | full width, y 187..223 | untextured, rgba 0/38, 192, (48,69,126), (11,23,94) | help bar background |
| 17978..17985, 17998..18015 | header and button icons, y 207..215 / 7..39 | tbp 10720 / 10688 | SELECT / OK / CANCEL legend, header bar icons |
| 17986..17995, 17996..17997 | header bar y -0.75..31.25 and 0..47 | tbp 10752, 11776 | day/night + money panel (garage.md 11, ui_engine.md) |
| 18016..18037 | 22 sprites 22 x 11 at y 196.25..207.25 | glyph cells uploaded per draw (GSTRANS dbp 0, 32x22 words) | help text, one kanji cell per sprite |
| 18038..18049 | 12 sprites 32 x 8 at y 11.25..19.25, x 470..624 | tbp 10688 font | money "963,498,000CP" digits |

### 2.4 3D pass order inside one part (FACT, V2160 draw ranges; env triangles follow the lit ones of the same batch, "ENV" = class env A/B)
Part 1 (mirror), lit/ENV triangle counts: 70..1411 body textured 671/671; 1412..1615 untextured 102/102; 1616..1797 body 91/91; 1798..1826 translucent 29; 1827..1976 untextured 150; 1977..2118 body 71/71; 2119..2142 alpha-key lamps 24; 2143..2534 body 196/196; 2535..2630 translucent 48/48; 2631..2750 additive 60/60; 2751..2940 body 95/95; 2941..3356 tyres/untextured parts (no env); 3357..3858 small textured 358/144; 3859..4918 wheel untextured 530/530; 4919..5417 wheel parts with alpha-key; 5418..6230 tyre parts; 6231..7294 wheel untextured 534/530; 7295..7658 rest. Part 2 repeats the same sequence (7738..17785) with larger body counts (7738..10551 body textured 1407/1407, 10552..10899 untextured 174/174, 10900..11107 body 104/104, 11245..12021 body 107+261, translucent 99/99 (12259), additive 121/121 (12457), body 146/146 (12699), wheels 13915..14974 530/530 and 16337..17396 530/530).

## 3. Bloom chain (Q3): none (FACT)

No draw other than the 40 composite strips (G14/G15) reads T3 as a texture (tbp0 = 0, tw 10); no downsample/blur/add draws exist in V2160/V2161/V2398..2440. FBP 280 is the environment map (it is sampled as tbp 8960, 256x256 PSMCT32, by the env passes). The only blends of 3D output are: backdrop alpha 38/128 and 90/128 (G3/G4), floor alpha (G9), shadow alpha 79/128 (G11), glass 0x44, glow 0x48 and the env additions (0x58 / 0x48).

Equation (words): `E := (layerA * a_A) + (layerB * 2 * a_B)` clamped to 8-bit; env pass colour = texel(E) * vertex_rgb / 128; `dst += env_colour * k`, k = dst alpha / 128 (class A) or src alpha / 128 (class B).

## 4. Floor reflection (Q4, FACT unless marked)

It is a **second render of the car geometry** (not a texture copy), drawn first (G7, draws 70..7658), then veiled by the floor sprite G9.
- Geometry: wheel batches match one-to-one (530 lit/env pairs in each part). For the 3180 vertices of the wheel batches: `y_part1 + y_part2 = 586.6` (min 585.06, max 589.19, sd 0.78) and `x_part1 - x_part2 = -0.95` (min -1.63, max -0.31): a **vertical mirror about the screen line y = 293.3** (the floor contact line; real car bottom y 293.2, mirror image top 259.5). Winding reversed (443 of 530 sampled triangles positive in part 1, 87 in part 2). GUESS: world Y negated about the ground plane through the model matrix (the 3D camera is preset A, eye (0,1.65,10) target (0,0.53,0)).
- Body: 1124 vs 2025 lit-textured triangles and only 219 of 1124 mirrored positions find a counterpart: GUESS = lower LOD (TOC 2475 LOD1 vs 2474 LOD0) for the mirror pass, or different culling. Wheels identical.
- Environment layers: flipped state swapped (G6 vs G10: layer A flipped in part 1, layer B flipped in part 2). That is the mirror of the sky/room reflection.
- No shadow triangles in part 1 (G11 follows the floor sprite).
- Floor sprite G9: 256x256 PSMT8 + CLUT, alpha-blended (0x44, vertex alpha 128: result = texture colour at texture alpha), covering y 223..415 -> dims the mirrored car with distance (GUESS: texture alpha gradient). It also writes Z = 0 over the whole band (ZMSK=0, ZTE ALWAYS, z=0): the real car (GEQUAL) is never occluded by the mirror image.
- At V2120 (first 3D vsync) part 1 and the env layers are absent (3D y range 148..291 only, `E` cleared but G6/G10 missing): see section 5.

## 5. Fades (Q5)

### 5.1 Screen fade overlay (G17, FACT per vsync, V2094..V2120, trace gt1)
20 black strips (rgba (0,0,0,A), ALPHA 0x44, TEST 0x31001) as the last 20 draws; A (vertex alpha) per vsync:

| V | 2094 | 2095 | 2096 | 2097 | 2098 | 2099 | 2100 | 2101 | 2102 | 2103 | 2104 | 2105 | 2106 | 2107 | 2108 | 2109 | 2110 | 2111 | 2112.. |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| A | 121 | 115 | 108 | 102 | 96 | 89 | 83 | 76 | 70 | 64 | 57 | 51 | 44 | 38 | 32 | 25 | 19 | 12 | 0 |

= floor(128 - 6.4 k) for k = V - 2093 = 1..18 (FACT: fits all 18); k = 19 would give 6 but the trace shows 0 from V2112 on (last nonzero 12 at V2111). Blend: dst*(1 - A/128). Fade-in is therefore 19 vsyncs (V2094..V2112 = F2083..F2101 in `frames_garage_menu`; frame brightness rises 7.2 per frame there = 6.4/128 of the full image).

### 5.2 2D intro animation (V2096..V2119, FACT: draws 102..127 and the strips change; 296 draws per vsync, 2D only)
- draws 102/103 (logo ring halves, tbp 10688): x slides 194..306/189..300 (V2096) -> 237..326/169..258 (V2119), y grows 70..129 -> 60..139.
- item tiles / icons (draws 104..119): scale up from a point (x 572..572 at y 153) staggered right to left (rightmost starts first, ~4 vsyncs between tiles), then CLUT bank csa 11 -> 12 -> (14 | 15) -> 2.
- label bar (draw 122) alpha 3 (V2096), 20 (2100), 45 (2104), 70 (2108), 87 (2112), 90 (2114+); "GARAGE" word (draw 126) alpha 2, 17, 38, 60, 75, 77 at the same vsyncs.
These are UI-engine sequences (HOME-like); use ui_engine.md.

### 5.3 The "car fade-in" is a **veil fade-out**, not a car opacity ramp (FACT for the structure, curve measured from frames)
- V2120 (first 3D vsync, 10366 draws, 3D 10008): the car is drawn at full vertex alpha and the composite is already 0.5+0.5 (alpha 0x40000000a8 / 0x4000000068), same as V2160; vertex colours of the car (alpha 128/0/48/127/85, mean rgb 88.0 vs 88.4) are identical in V2120 and V2160.
- But in V2120 the field pass after the composite contains **16 veil draws** (draws 10158..10173 of V2120, immediately after the composite; absent in V2160) = a copy of the backdrop in field space on top of the composite: gradient quads (rgba 154/165/133 grey, A 128), image tbp 10848 (A 38), tbp 11360 4 quads (A 90, x 0..320/320..640 y 23..135), 3 bars tbp 10720 (A 128, x 304..496, y 85..117) and the logo ring tbp 10688 (2 draws, x 169..326 y 60..139). It hides the car (opaque gradient). The other 8 differing draws of V2120 (10174..10181, item tiles x 352..604 with CLUT banks csa 11/12/15) are NOT part of the veil: the same tiles exist in V2160 with csa 2 (intro CLUT animation of 5.2, still running at V2120).
- Measured veil weight alpha_v(F) (F = V - 11 here) from the presented frames (least squares of each frame between F2112 (veil) and F2146 (car) in the car region, GUESS-grade, +-0.03): 1.00 up to F2121; F2122 .99, 2123 .98, 2124 .96, 2125 .94, 2126 .90, 2127 .86, 2128 .81, 2129 .75, 2130 .685, 2131 .62, 2132 .55, 2133 .475, 2134 .40, 2135 .33, 2136 .27, 2137 .20, 2138 .15, 2139 .10, 2140 .07, 2141 .045, 2142 .04, ..., 2146 0. That is V2132 .. V2156 (V = F + 11), an S-curve about 24 vsyncs long; V2157 is the first without the veil (V2160 is clean, consistent; with the task's F = V - 13 the range would read V2134..V2158). The per-vsync register/vertex values in V2121..V2159 are **not traced** (gap): the veil draws' vertex alpha As (A of the gradient, images, bars, tiles) carries the ramp (GUESS: all veil draws scale together).
- The car brightening is therefore: (a) veil alpha down; (b) from some vsync between V2121 and V2159 the env layers (G6/G10) and the mirrored pass (G7) appear (absent at V2120, present at V2160): GUESS: they start when the env textures (TOC 2857/2858) are loaded.

## 6. RIGHT press (gt3, RIGHT at V2400; FACT)

- 3D: nothing changes. The set of 3D GS state classes (16 classes, parity items excluded) is identical in all of V2398..V2440; no new texture; the car yaw advances smoothly (first-vertex x: 2071.44, 2070.75, 2070.06, 2069.31, 2068.63, 2067.88, 2067.19, 2066.44 for V2398..2405: no jump at V2400/2401). The 3D draw count falls from 18288 to 17643 over V2398..V2440 only because of the turntable angle (culling).
- UI: the first changed vsync is **V2401** (press V2400, one vsync later; V2400 itself still shows the old frame): 224 UI draws -> 218.
  - Highlight (2 draws): x 31.5..111.5 -> 95.5..175.5 (+64 = item pitch), vertex alpha reset to 128 at V2401 and then the blink curve; V2398..V2400 old highlight alpha 62, 58, 54.
  - Label glyph sprites (12 draws 17890..17901) -> 7 sprites (new item name, different atlas cells, x starts 31.5 / 44.5 / 57.5 ... vs 31.5 / 43.5 / 54.5 ...): -5 draws.
  - Help text: 22 -> 21 glyph sprites (one `P6` draw at x 485.5..507.5 removed; glyph bitmaps are uploaded per draw, content not in the diff): -1 draw.
  - Nothing else (item tiles, icons, header, money, car spec block) changes.
- Highlight blink (FACT, = home.md sequence 0, period 31): alpha per vsync after V2401: 128, 128, 127, 125, 124, 121, 119, 116, 112, 109, 105, 101, 96, 92, 88, 83, 79, 74, 70, 66, 62, 58, 54, 51, 48, 45, 43, 41, 40, 39, 38, then V2432 back to 128 (period 31 vsyncs, 128 -> 38). In the static state (no input) the 2 highlight draws (vertex alpha) are the only UI draws that change from vsync to vsync (V2398 -> V2400 and V2402 -> V2404: exactly those 2 draws differ).

## 7. 3D update rate (Q7, FACT)

- **Every vsync is a full 3D re-render.** Both parities draw the complete pass (18070 / 18074 draws). Per-vsync XGKICK count (VU trace, V2160 / V2161) = 9519 / 9379, i.e. about equal VU work, not half. The earlier "half VU work" observation does not hold here.
- The car vertices move every vsync: first-vertex x over V2398..V2405 steps -0.69, -0.69, -0.75, -0.69, -0.75, -0.69, -0.75 px; V2160 -> V2161 -0.5 px raw (the 0.5 px y jitter excluded: V2160 raw (2184.75, 2194.5), V2161 (2184.25, 2194.625)).
- Presented frames repeat every **1440 frames** (mean abs difference 1.74 at +1440 vs 3.35 / 3.39 at +-1; measured F2300 vs F2300+k): **360 deg / 1440 vsyncs = 0.25 deg per vsync**. garage.md 11.9 derived 0.5 deg per update from the constants (`row[3] = 2.0`); the measured rate is half of it (either the speed word is 1.0 in the car record, or the update runs once per 2 vsyncs with interpolation: not resolved; a native port should use the measured 0.25 deg per vsync).
- Parity: even vsync -> FBP 140 / ZBP 140 / 3D xyoff y 29192, odd vsync -> FBP 210 / ZBP 210 / xyoff 29184 (section 1). There is no "other vsync that draws something else".

## 8. Native port notes and blockers

Recipe per frame (progressive, one pass per displayed frame):
```
T3 (640x448 RGBA8 + depth) ; E (256x256 RGBA8)
1  clear T3 colour (17,16,15,128) depth far
2  gradient quad (TL143 TR165 BL133 BR154), alpha 1.0
3  image#1 (320x224 paletted) over the full screen, alpha 38/128, bilinear
4  image#2 on y 47..271, left half normal + right half mirrored, alpha 90/128
5  E := 0 ; E += layerA(256x256 PSMT8, v flipped) ; E += layerB(128x128 RGBA, x2, stretched, not flipped)
6  mirrored car (matrix Y mirrored about the ground, reversed winding): for each batch lit triangles, then env triangles (additive)
7  E := 0 ; E += layerA(normal) ; E += layerB(v flipped)
8  floor sprite y 223..415 (alpha from the palette, depth := far over the band)
9  shadow triangles (alpha-blended black, depth test only)
10 real car: lit passes (opaque / alpha-key: discard alpha <= 0x40 / translucent 0x44 / additive 0x48-no-Z-write), env additive per batch
11 present: T3 -> frame, then UI (field y -> frame 2*y), then black overlay A/128
```
Blockers / open (all need a trace or a data link, none is a code unknown of the pass itself):
1. Sources of the 2D textures: backdrop images (tbp 10688/11200 + CLUTs), floor (256x256 PSMT8), env layers A (15872, static) and B (16128, re-uploaded each vsync): TOC packages not identified here (guess: UI packages of garage.md section 2 for the images, TOC 2857/2858 for the env). Needs `PS2X_TRACE_GS` upload dumps keyed to TOC.
2. Veil fade values for V2121..V2159 and the vsync where the env layers and the mirrored pass first appear: needs a GS trace of V2121..V2160 (only measured curve from frames available).
3. Mirror pass details: which LOD, exact reflection plane and matrix, whether the winding flip is done by the VU culling; the 219/1124 body mismatch.
4. Env pass A uses destination alpha (Ad): the 3D target alpha channel is needed (backdrop quads write As = 128*tex.a... = 38 / 90 / 128 depending on the order, car lit passes write tex alpha): an exact port must keep an alpha channel in T3 or assume Ad = 128 over car pixels (GUESS).
5. Turntable rate 0.25 deg per vsync (measured) vs 0.5 (code): needs the angle word trace (garage.md 11.11).
6. Interlace: the oracle blends two 224-line fields with a 0.5 px 3D offset; a progressive native frame will be sharper vertically than the oracle; use the deinterlace-aware comparison (DESIGN.md 587..594).
7. UI part: draw list and positions are in 2.3; glyph content (help text, spec digits) is uploaded per draw, i.e. rendered by the game's text engine (ui_engine.md / home.md 9).

## 9. Texture sources and fade-in trace (gt4)

Run: `build/native_ref/trace_garage_gt4/` (GARAGE script `20:start:150,26:cross:150,31:cross:150,34:cross:150`, exit 2170, `PS2X_TRACE_GS=1 PS2X_TRACE_GS_FROM=2118 PS2X_TRACE_GS_TO=2160 PS2X_TRACE_GS_DUMPTEX=<dir>/gs_tex`). rc=0, SAVE_OK before and after. Trace = `hr/gt4.err` (636 MB, copied to `gs_trace.txt`), 96 VRAM dumps in `gs_tex/` (first draw of each texture key in V2118..V2160). Scratch scripts and pickles: `build/native_ref/garage_render/tex_id/` (not committed). Draw positions below are per-vsync list positions (the trace `draw=` counter is global across vsyncs).

### 9.1 Draws per vsync (FACT)
| V | draws | note |
|---|---|---|
| 2118, 2119 | 296 | 2D only (composite present, no 3D) |
| 2120 | 10367 | 3D starts; E cleared (41 env draws), no env layers, no mirror (car max y 289) |
| 2121 | 17874 | mirror pass (car max y 410) and env layers A and B first drawn |
| 2122..2159 | 17884 .. 18061 | full re-render every vsync (grows slowly with the turntable) |
| 2160 | 18070 | |

Each 3D vsync has 40 composite draws (tbp0 0, tw 10) and the floor sprite once (prim 6, tbp0 10688, PSMT8 256x256, alpha 0x44, zmsk 0, corner (-0.5, 223)) from V2120 on.

### 9.2 Texture sources (FACT unless marked)
Matching: GS-side index/CLUT bytes (from the VRAM dumps, PSMT8/PSMT4 addressing of `gs_decode.py`, CT32 raw word stream where the upload is dpsm 0) searched in all 19882 TOC entries (`tex_id/match_all.py`, log `tex_id/match2.log`). "exact" = full index image and full CLUT bytes equal.

| GS texture (tbp0, psm, size, tbw, CLUT) | use in garage_render.md | TOC source (entry offset) | match |
|---|---|---|---|
| 10688 PSMT8 320x224 (CLUT 10656) | backdrop art 1, G3 (alpha 38) | **19500** (image @1104, CLUT @72784), **19705** (@1856, CLUT @73536) | exact: 71680/71680 index bytes, CLUT exact. Stored as a raw word stream (see 9.3) |
| 11200 PSMT8 320x224 (CLUT 10660) | backdrop art 2, G4 (alpha 90) | 19500 (@73936, CLUT @145616), 19705 (@74688, @146368), 19712 (@64048, @135728), 19652 (@12880, @84560) | exact (same as above). 19500 and 19705 are in the GARAGE load list (garage.md 3); 19712 and 19652 are not |
| 10848 PSMT8 320x224 (CLUT 10658) | veil copy of art 1 (veil image A38) | same bytes as 10688 (art 1) | index bytes equal (CLUT not compared) |
| 11360 PSMT8 320x224 (CLUT 10662) | veil copy of art 2 (veil image A90) | same bytes as 11200 (art 2) | index bytes equal (CLUT not compared) |
| 14528 PSMT8 512x512 (CLUT 13062) | car body (lit, env) | **2474** (LOD0, @443792), **2475** (LOD1, @407280); identical copies **2180** (= 2474 layout), **2181** (= 2475 layout) | exact index + CLUT |
| 13504 PSMT8 256x256 (CLUT 13066) | alpha-key lamps / glass cut-out | 2474 (@528112), 2475 (@491600), 2180, 2181 | exact index + CLUT |
| 15648 PSMT8 128x128 (CLUT 15554) | small car part | none | not matched: the CLUT region is all zero at the first draw (gt4 clut dump) |
| 15744 PSMT4 128x128 (CLUT 15712, csa 0) | tyre / wheel | **2578** (@165760), **2579** (@174080), **2580** (@169024), **2581** (@165760) | exact 8192-byte 4-bit index (16-entry CLUT not compared). Wheel/tyre packages (garage.md 2576..2582) |
| 15808 PSMT4 128x128 (CLUT 15776) | tyre / wheel / decal | **2829** (@81568), **2780** (@81568, identical to 2829) | exact 4-bit index |
| 15872 PSMT8 256x256 (CLUT 15840) | env layer A (sky / room), G6 v-flipped, G10 | **2858** (@101216 in a 102240-byte entry; night room, TOC 0xB28+2) | exact index + CLUT |
| 16128 CT32 128x128 (tbw 2) | env layer B (glow / highlight), G6 x2, G10 | **none** | no TOC entry holds this 128x128 RGBA image (full and row patterns, all entries). Re-uploaded from host memory every vsync (see 9.3). GUESS: generated at run time from EE memory |
| 10688 PSMT8 256x256 (tbw 4, CLUT 10656) | floor, G9 | **not identified** | no dump: the key equals art 1's key and the dump is taken at the first draw only (the floor data is uploaded from host memory each vsync, 128x128 words, not captured). Needs a HOSTDUMP run |
| 8960 (psm 0, tbw 4), 0 (T3) | env pass / composite | not sources | render targets (E and T3) |

Summary of the backdrop and car sources: both backdrop arts and both veil copies come from TOC 19500 / 19705 (and 19712 / 19652 for art 2); the car body, lamps and the night environment come from the car packages 2474 / 2475 (+ identical 2180 / 2181) and room 2858; wheels and tyres from 2578..2581 and 2829 / 2780.

### 9.3 Upload records (FACT)
- Backdrop: `GSTRANS dbp 10688 dbw 4 rrw 160 rrh 112 dpsm 0 dir 0` (host to VRAM, 160x112 words = 71680 bytes = 320x224 8-bit). The TOC picture equals the raw byte stream of this transfer read with CT32 addressing (dbw 4), 71680 of 71680 bytes. Read with PSMT8 addressing at tbw 8 (the same bytes, the sampling layout used in the other matches) it agrees in only 2296 (art 1) and 18786 (art 2) bytes. The sampler layout of this upload is therefore not settled: check it with a render before porting the backdrop (open item).
- Env layer A: `GSTRANS dbp 15872 dbw 4 dpsm 19` 256x256, twice at V2120 (sbp 0, dir 0), not again in V2121..V2160: static in VRAM.
- Env layer B: `GSTRANS dbp 16128 dbw 2 dpsm 0 rrw 128 rrh 128 dir 0`, once per vsync V2121..V2160 (40 uploads): the data comes from host (EE) memory each frame. Not found in TOC: not a static TOC image in linear form.
- Floor: `GSTRANS dbp 10688 dbw 2 rrw 128 rrh 128` before the floor draw (host), CLUT `dbp 10656 dbw 1 rrw 16 rrh 16`.

### 9.4 Veil (the 16-draw backdrop copy over the composite) per vsync (FACT, from gt4)
The veil block is at per-vsync positions composite+40 .. composite+55 (V2120: 10159..10174). Its order is: gradient (2 tris, rgb 154/165, Gouraud grey), image 10848 (2 tris), image 11360 (4 tris), bars tbp 10720 (6 tris), logo tbp 10688 (2 tris). ALPHA is 0x44 (blend Cd + (Cs-Cd)*As) for all 16 draws in every vsync. Vertex alpha As (first vertex of each draw) per vsync:

| V | gradient A | image 10848 A | image 11360 A | bars A (pos 8) | logo A (pos 14) |
|---|---|---|---|---|---|
| 2118..2132 | 128 | 38 | 90 | 128 | 128 |
| 2133 | 127 | 38 | 89 | 124 | 124 |
| 2134 | 124 | 37 | 87 | 115 | 115 |
| 2135 | 120 | 36 | 84 | 100 | 100 |
| 2136 | 115 | 34 | 80 | 83 | 83 |
| 2137 | 108 | 32 | 76 | 64 | 64 |
| 2138 | 100 | 30 | 70 | 45 | 45 |
| 2139 | 92 | 28 | 64 | 28 | 28 |
| 2140 | 83 | 25 | 58 | 13 | 13 |
| 2141 | 74 | 22 | 52 | 4 | 4 |
| 2142 | 64 | 19 | 45 | 128 | 128 |
| 2143 | 54 | 16 | 38 | 128 | 128 |
| 2144 | 45 | 14 | 32 | 128 | 128 |
| 2145 | 36 | 11 | 25 | 128 | 128 |
| 2146 | 28 | 8 | 20 | 128 | 128 |
| 2147 | 20 | 6 | 14 | 128 | 128 |
| 2148 | 13 | 4 | 9 | 128 | 128 |
| 2149 | 8 | 2 | 6 | 128 | 128 |
| 2150 | 4 | 1 | 3 | 128 | 128 |
| 2151 | 1 | 0 | 1 | 128 | 128 |
| 2152..2160 | (block absent: the draw at composite+40 is a 10720 sprite) | | | | |

- The first 8 veil draws (gradient, 10848, 11360) follow one ramp: As = 128 x w(V), with w = 1.0 until V2132 and 0.008 at V2151 (e.g. V2140: 83/128 = 0.65, 25/38 = 0.66, 58/90 = 0.64).
- The bars and logo (last 8) do not follow that ramp (V2140: 13/128 = 0.10) and jump back to 128 at V2142: they are not part of the fade (GUESS: separate 2D animation, see garage.md 5.2).
- The veil is present already in the 2D-only vsyncs V2118/V2119 (same values), so it is part of the 2D frame, not of the 3D pass.
- This replaces the frame-based curve of section 5.3: the trace says the veil weight is 0.99 at V2133, 0.65 at V2140 and 0.008 at V2151, and the veil is gone from V2152 (not V2157).

### 9.5 First vsyncs (FACT)
- Mirrored car pass (car triangles below y 293): first at **V2121** (max y 410.2; V2120 max y 289.0).
- Environment layers A (15872) and B (16128): first drawn at **V2121** (env draws in FBP 280: 41 at V2120 = clear only, 45 from V2121 = clear + 2 layer A + 2 layer B sprites). Layer A is uploaded at V2120 (2 uploads), layer B is uploaded from V2121 on.
- Floor sprite: every vsync from V2120.

### 9.6 Open items
1. Floor (tbp 10688 PSMT8 256x256) source not identified: needs a run with `PS2X_TRACE_GS_HOSTDUMP` (the same gt4 window), not done (one run only).
2. Env layer B: no TOC match; the host data per vsync is not dumped (needs HOSTDUMP to check whether the content changes per frame).
3. Backdrop sampling layout (9.3): TOC picture = raw CT32 word stream; the PSMT8 tbw-8 reading does not reproduce it. Check the sampler before porting.
4. 15648 (small car part): not matched (CLUT not uploaded at the first draw).

## 10. Env layer B, floor, backdrop layout, turntable (gt5)

Runs (all rc=0, SAVE_OK before and after, same GARAGE script, exit 2175, scratch in `build/native_ref/trace_garage_gt5/` and `build/native_ref/garage_render/gt5/`, not committed):
- gt5: `PS2X_TRACE_GS=1 _FROM=2158 _TO=2162 _DUMPTEX _HOSTDUMP=<dir> PS2X_TRACE_DMASRC=1 PS2X_TRACE_CALLS=3658D0,366960,141870 PS2X_TRACE_WATCH=*4FEB98+88` (host upload payloads V2158..V2162: 233 uploads per vsync).
- gt5b (angle word watch, layer pointer 0x014B4B60, angle word at 0x014B550C = layer+0xD0+0x8DC) and gt5c (watch on the layer B EE buffer). Two short extra runs were needed because the angle word address was only known from gt5. No PS2Recomp source was changed.
- Tools (new, in `native/tools/`): `gs_preswizzled_tex.py` (decoder, section 10.3). Ghidra private copy: `C:\Users\kuzit\tools\ghidra-ee\projects_gt5`, script `scripts/DisAsm.java` (listing).

### 10.1 Env layer B (GS 16128, CT32 128x128) = procedural specular sphere map, generated on the EE (FACT for the structure, GUESS for the alpha detail)
- The 65536-byte upload is **identical in all five vsyncs** (V2158..V2162; EE source 0x018AED00, VIF1 chain qwc 4096 every vsync, content static). Linear row-major RGBA8 (CT32 written and sampled as CT32, no swizzle trick). Statistics: R=G=B (grey) 0..127, A = 128 everywhere, mean grey 3.0: black with two soft ellipsoidal highlights in the lower half (one near (70,95), one elongated near (45,110) in a 128x128 grid, see `gt5/envB_rgb.png`).
- Not in the TOC: no hit for the full stream, for RGBA rows, nor for R-plane rows in any of the 19882 entries (`gt5/host_find.py`, `gt5/envb_find.py`). The buffer word 0 changes 0 -> 0x80000000 at V2120 (gt5c), i.e. it is built when the 3D layer starts, then re-sent every vsync.
- Generator: `FUN_001a22e0(obj, dst, w, h, ctx)` (called from `FUN_00185480` at 0x185664 when the object's mode byte (+0x18) == 3 and flag 4 is set; w = h = `obj+0x1c` = 128; dst = `FUN_001512b0(obj+0x90, 0)`, written through the uncached alias 0x2xxxxxxx). Mode 1 uses the sibling `FUN_001a1f10` (not read). Loop (decompiled and disassembled, `re/gt5/d3.log`, `d5.log`):
  - for each pixel the unit coordinates are u = -1 + (i+1) * 2/(w+1), v likewise in y (`1/((w-1)/2+1)` per step, starting at -1);
  - `FUN_001a1ea0`: inside the unit disc test (1 - u^2 - v^2 >= 0, VU sqrt) -> hemisphere normal N = (u, v, sqrt(1-u^2-v^2)); outside -> pixel word 0 (`FUN_001a2640(dst,0)`);
  - `FUN_001a1d80(255.0, 10000.0, out, ctxM)` per pixel, with scratchpad 0x70003f10..: M = 3x3 of the matrix copied from `ctx+0x180` (translation zeroed, then `FUN_001416e0` = inverse/transposed), L = matrix at `ctx+0x130` (columns = the 3 light directions), C = matrix at `ctx+0xB0` (rows = the 3 light colours, w-row ambient), E = vector from `FUN_00142ce0(1.0, ., ctx+0x40)` (view direction). Steps: N1 = M*N; d_i = N1 . L_i (i = 0..2) via `N1.x*L.row0 + N1.y*L.row1 + N1.z*L.row2`; lit_i = clamp(d_i * 10000, 0, 1) (a step); R_i = L_i - 2 d_i N1 (reflection of the light about the normal); s_i = clamp((R_i . E) * lit_i, 0, 1)^32 (five squarings); colour = clamp(255 * (s_0 C.row0 + s_1 C.row1 + s_2 C.row2), 0, 255), truncated (ftoi0); the word is R | G<<8 | B<<16 | 0x80000000 (`FUN_001a2610`);
  - degenerate normals (VU flag test `vc1 & 0xE0 == 0xE0`) give black.
- So layer B is a **Phong specular (exponent 32) sphere-map of the three scene lights**, evaluated per pixel of the unit disc; it is used by the env pass as a "light reflection" texture. A C++ port implements the loop above (128x128, no game data besides the three light directions/colours and the view/env matrices, which come from the same light setup the lit passes use) and uploads it once (it is static in the GARAGE; regenerate when the lights or the matrix change). **Open (GUESS):** the observed alpha is 128 also for the outside-disc pixels although `FUN_001a2640` writes 0 for them; a later pass (not located) must set the alpha byte (all A = 128 in the upload). The constants of ctx+0x130/+0xB0/+0x180/+0x40 were not dumped: verify the port against `host.bin` seq 6 (65536 bytes) of a new HOSTDUMP run or against `trace_garage_gt5/host.bin` if it is kept.

### 10.2 Floor texture (GS 10688 PSMT8 256x256, CLUT 10656) = TOC entry 19614 (FACT, exact)
- Host upload V2158 seq 25: `dbp 10688 dbw 2 dpsm 0 rrw 128 rrh 128` (65536 bytes, CT32 stream) + CLUT seq 26 `dbp 10656 dbw 1 16x16` (1024 bytes). **TOC 19614: image at offset 448 (65536 bytes), CLUT at offset 65984 (1024 bytes): both byte-identical to the uploads** (full match, `gt5/host_find.py`). The same entry layout as the backdrop arts (pre-swizzled PSMT8, see 10.3), sampled as 256x256 with tbw 4.
- Decoded (`native/tools/gs_preswizzled_tex.py 19614 448 65984 OUT 128 128 2 4 256 256`): a vertical alpha gradient (black rgb, alpha 128 in most of the palette; 2 distinct RGB values in the CLUT: black and white (255,255,255,77)); the picture is a dark-top to mid-grey fade (`gt5/dec/floor_alpha.png`). It is the floor "gloss" sheet drawn once per vsync (prim 6, alpha 0x44).
- Bonus (the "15648 small car part" of 9.2): host upload seq 7 `dbp 15648 dbw 2 dpsm 19 128x128` (16384 bytes) + CLUT seq 8 (`dbp 15554`) = **TOC 2576 and 2577 @ 97392 (index) and @ 113776 (CLUT)**, full match.

### 10.3 Backdrop art sampling layout (FACT)
- Upload: `dbp 10688 dbw 4 dpsm 0 160x112 words` (71680 bytes) = TOC 19500 @1104 / 19705 @1856 (art 1), art 2 at 19500 @73936 etc. The TOC bytes are a **pre-swizzled PSMT8 image stored as a CT32 word stream**: the game writes them to VRAM as CT32 (dbw 4) and the GS then samples the same VRAM as PSMT8 with **TBW 8, TW 9, TH 8** (512x256 texture, the visible part is 320x224 at the top-left; the rest of the 512x256 area is other data and is never sampled with in-range UVs).
- Decode for a port: for each stream word position (x, y) (x < 160, y < 112, row-major) write the 4 bytes to VRAM byte offset `addr_ct32(dbw=4, x, y)`; the index at texel (u, v) is the byte at `addr_psmt8(tbw=8, u, v)` (page = (v>>6)*4 + (u>>7) ... with the PS2 block/column tables of `ps2_gs_psmt8.h` / `ps2_gs_psmct32.h`). `native/tools/gs_preswizzled_tex.py` does exactly this (`stream_to_psmt8`), **71680 of 71680 bytes equal to the oracle VRAM read with PSMT8/TBW 8** (art 1, gt1 dump). The linear TOC bytes are NOT the image (viewed as a 320x224 linear 8-bit image they are a stripe pattern); the earlier "2296 bytes agree" came from comparing the unswizzled stream with the swizzled readback, which is expected to differ.
- The pictures (decoded to `build/native_ref/garage_render/gt5/dec/art1_alpha.png`, `art2_alpha.png`, `*_rgb.png`): the CLUT carries the information in **alpha**: art 1 = RGB (0,0,0), alpha = a soft cloud field (alpha ramps 0..128 with the index), art 2 = bokeh blobs (grey-white 192 with alpha), exactly the "As = 128*tex.a" quads of section 2. The oracle frame at V2160 (`frames_garage3d_cpu_fast/frame_02147.ppm`) shows the same soft cloud/bokeh structure in the sky/background behind the UI and the car; by eye the blob placement (large cloud top-left, bokeh row near the bottom) is consistent; a numeric comparison is not meaningful because the layers are blended (alpha 38 / 90 over the gradient, then the veil, car and UI), not done.

### 10.4 Turntable (FACT, gt5 + gt5b)
- One call per vsync: `FUN_00366960` -> `FUN_003658D0` -> `FUN_00141870(angle)` is called exactly once per vsync from V2119 (first update, layer ready) to V2174 (56 calls in 56 vsyncs; 54 `FUN_00366960` entries are listed in the window only because of the trace start/end). The angle word (layer+0xD0+0x8DC) at V2119: -0.008508 rad; the code is `angle = angle - obj[0x54] * 0.017453292 * 0.25`.
- **`obj[0x54]` is NOT constant 2.0.** From the watched angle words (gt5b) `k = (a_{n-1} - a_n) / (0.017453292*0.25)` is **k_n = 1 + 0.95^n** (n = 1 at V2119: 1.95, 1.9025, 1.8574, ... V2129 1.5688; V2174 1.0994; matches to 4 decimals). So the speed eases from 2.0 (row[3], the start value) towards 1.0 (row[7]) with factor 0.95 per update (k += (1-k)*0.05; the smoothing site was not located, GUESS). The table value 2.0 of garage.md 11.11 is only the starting value.
- Reset: at V2130 the angle word is cleared to 0 by a call from 0x20AB48 (-> `FUN_002224D0`, the cmd-5/`s1` reset of garage.md 11.11) and **k restarts at 1.95**: the sequence of V2119..V2129 repeats exactly from V2130 on (first values -0.008508, -0.016810, -0.024914 ...). The reset happens at V2130 (not at V2093 + const known); a port should treat "angle = 0, k = 2.0" as the state at the moment the car becomes visible after the load (V2130 in this script, i.e. when ready/after the fade starts) and run the recurrence from there.
- Closed form (deg, one call per vsync, n = vsyncs since the reset call, n >= 1): `angle = -0.25 * (n + 19 * (1 - 0.95^n))` degrees; the per-vsync step is `0.25 * (1 + 0.95^n)` degrees (0.4875 deg at n = 1, 0.2979 deg at V2160 (n = 31), -> 0.25 deg asymptote). The VU yaw is the opposite sign (yaw = +|angle| plus the camera/placement offset).
- Reconciliation: the VU-trace yaw of +0.30 deg per vsync at V2160..V2162 is simply this ease: step at n = 31..33 is 0.2979, 0.2951, 0.2922 deg (measured 0.3009, 0.2985: the measured values were rounded and also include the one-frame offset; yaw(V2160) = 11.2305 = 0.25 * (30 + 19*(1-0.95^30)) = 11.23 using the update of the previous vsync, n = 30). Neither 0.5 nor 0.25 per vsync is correct for the observed window; 0.25 deg/vsync is the settled rate (period 1440 vsyncs = 360/0.25, the period measured in the presented frames at late times), and the first seconds after the reset are faster.
- Real hardware (60 fields/s): one update per vsync is the oracle's rate (the game runs its 3D update from the vsync-driven main loop, FACT in the oracle, assumed identical on hardware since no time input exists in the code): 15 deg/s at the settled rate, 29 deg/s right after the reset (k = 1.95), exponential approach with time constant 20 vsyncs (0.95^20 = 0.36).

## 11. Timing, frame mapping and UI layout (2026-12-06)

Evidence: oracle runs with PS2X_TRACE_FRAME_VSYNC, GS trace, CALLTRACE/WATCH (run tm1, frames F4340..4457), frames_garage_menu, frames_garage_reenter. FACT = measured/derived from code or trace; GUESS = inference.

### 11.1 Frame index F vs vsync V
- FACT: draws carrying GS trace tag L appear in dumped frame F = L - 11. (Section 3 / audit 10 "F = V - 13" is the naive relation between the EE tick at dump time and F; the display adds 2 more vsyncs: draw in tick, flip, display next tick, capture at the following vblank.)
- FACT: each dumped frame updates only one field parity: even F -> even rows (odd-V field), odd F -> odd rows (even-V field). Fresh rows of parity F&1 show candidate f, the other parity candidate f-1 (matches compare_native.py).
- Proof: fade brightness of the fresh-parity rows for F2083..2100 matches 1 - A/128 with L = F + 11 within 0.002-0.005 (offset 12 would be 2x off); RIGHT pressed at script 2400 first changes F2390 (L2401).
- Game tick t (CALLTRACE vsync) -> draws tagged L = t + 1 -> frame F = t - 10. Native kDisplayLag=6 = 16 - 10 and kLabelOfTick=17 are consistent with this.

### 11.2 Timeline (c = tick - ctor tick; ctor = state-enter)
| event | first entry (ctor t=2093) | re-entry (ctor t=4373 = OK+53) |
|---|---|---|
| fade draws A = floor(128 - 6.4k), k = L - ctor_L (1..18), 0 from L = ctor+19 | L2094..2111 | L4374..4391 |
| first 3D update (3674B0, cmd5, 366960) | c=26 (t2119) | c=25 (t4398) |
| first 3D draws (10367) / mirror+env (17874) | tag 2120 / 2121 | tag 4399 / 4400 |
| 20F020 returns 0 | t2120 | t4399 |
| poll 273BC0 -> 0, 20B750 1->0, 20B6D0 0->1 | t2129 (c=36) | t4409 (c=36) |
| first label/highlight (220E50/2221F0) drawn | tag 2130 (F2119) | tag 4410 |
| input P[0]=1 | from t2130 (c=37) | from t4410 (c=37) |
| turntable angle reset to 0 | t2130 (c=37) | t4408 (c=35) |
| veil start tag (w = 1 - smoothstep((L-Ls)/20)) | 2132 (c=39) | 4411 (c=38) |
Label/input timing relative to ctor is identical on re-entry; the 3D layer and veil are 1 vsync earlier, the turntable reset 2 earlier (FACT). Rule: the 3D start is event driven (load completion), not a fixed delay. Reset is issued by FUN_00366520 -> 003674B0 via 0x20AA18 inside the FUN_0020A910 chain; the 2224D0 call at 0x20AB48 runs every vsync and is only an observation point (corrects 10.4). GUESS: reset follows BGM start.
- Input unlock is E+37 (tick of P[0]=1), not E+36; the first RIGHT edge accepted at t2134 (earlier edges at 2100, 2127/2128 ignored).
- Veil: gradient weights A = floor(128*a0*w + 0.5), a0 = 1.0/0.3/0.7 for the three gradient layers, ends 20 vsync after start (3 of 19 samples are 1 higher than the formula; rounding on the 0.7 layer). Bars+logo (last 8 draws) use a different 10-vsync dip: A 124,115,100,83,64,45,28,13,4 for 4411..4419 then 128.
- Same event sequence on re-entry (cmd 0 car load at ctor), car yaw differs between entries because the reset phase differs.

### 11.3 UI layout
- FACT: field-stage vertex for authored (x_a, y_a): x = x_a - 0.5; y(even-V screen) = (y_a - 1)/2 - 0.25, odd-V screen +0.5 (XYOFFSET 30984 vs 30976); heights halved. Checked: icon group (32,280) -> 139.25; label bar (0,240) -> 119.25; GARAGE word (32,200) -> 99.25; stats group (24,352) -> 175.25; glyph cell top = box y + 1.
- FACT: with the 2:1 vertical scale, texel row t lands at frame row y_a + t in both fields; untextured shapes cover frame rows [y_a, y_a + h). So no true per-element offset exists. The fitted +0.38 / +0.75 / +0.5 come from native conventions: vertex y = y_a - 1 + ey with GPU centres +0.5 (ey = 1.0 exact even-field sample, 0 exact odd-field, 0.5 bilinear average = L2-optimal for the deinterlace-aware pair metric), sprites get a further +0.5 corner in emit_draw, nearest-sampled glyphs (TEX1 0x340) cannot blend (plausibly the label 0.75). GUESS: header 0.38 is the same effect on gradient shapes. Rule for C++: use the authored package position directly, emit with the field-stage formula, and choose ey per element class (0.5 for linear-sampled, 1.0 or 0 for nearest glyphs); do not add per-element constants.
- FACT: positions come straight from packages: 19501 icon group 3 (32,280), highlight group 2 (32,280), label group 1 (32,280), title bar group 0 (0,240), GARAGE word sprite (32,200) alpha 0.6, label text box (32,249); header 19301; help bar 19241 shared with HOME; help text pen (24,394) with 22x22 cells; money digits y_a 24, x 471..592.
- Stats block: FUN_00222AF0(rec, mode, 0x30e): mode 1 (HOME) = UI id 3 (TOC 19304), mode 0 (GARAGE) = id 4 (TOC 19305), mode 2 = id 5 (TOC 19739). TOC 19305 has 19304's layout authored at the GARAGE position (no instance offset): group (24,352); name boxes (104,352)/(104,368) w210; parts 6/7 x364 (19304: 374), 8/9 468, 10/11 542, 12/13 414 (424), 14/15 508, 16/17 592, 18/19 354 (364), 20/21 448 (458); rows y 352 and 368 (pitch 16). Native should read 19305 directly instead of the (-302,+304) and (0,+273) fits, which miss the -10 x shifts of parts 6,7,12,13,18..21 and the text +1.

### 11.4 CANCEL -> HOME first label
- FACT: CANCEL at tick 3960 (label L3961): fade-out from F3951 (L3962), black from F3990 (L4001 = L3961 + 40); black F3990..4003 (14 frames); first lit frame F4004 = L4015; rises about 8 per frame, steady HOME by F4022 (same 18-step ramp as 11.2). Calls: 222850 x3 (HOME sequence start) appear at tick 4015, after an idle gap in the call trace for ticks 4001..4014.
- Result: first HOME label = press label + 40 + 14 = L3961 + 54 = 4015, i.e. native's fitted +40+14 is correct and decomposes as 40-frame fade-out + 14-frame black. Identical for frames_garage_menu and frames_garage_reenter.
- GUESS: the 14-frame black is the HOME load wait; native may keep it constant.
