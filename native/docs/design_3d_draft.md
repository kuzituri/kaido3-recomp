# 3D renderer design draft (for merging into DESIGN.md)

Status: DRAFT written 2026-12-05 by the GARAGE study (phase 2). Nothing here is implemented. Tags: **FACT** = verified in
this repository (file or trace), **PROPOSAL** = my design choice, **GUESS** = unverified. Facts about the microcode, the
vertex format and the oracle come from `docs/scenes/garage.md` (sections 5-8), `docs/FORMATS.md` section 10 and
`docs/oracle_3d_audit.md`. Section numbers "DESIGN 2.x" refer to `DESIGN.md`.

## 1. What the original does per frame (FACT, see garage.md)

1. The EE (game code) builds a DMA chain per drawn object: constants (matrices, lights, material, GS state packet), then
   per vertex batch (at most 50 vertices) one `UNPACK` group (bbox header, positions, UV, normals or colours, flags),
   then `MSCAL` / `MSCNT`.
2. One VU1 microprogram (1802 instructions, one image for the whole GARAGE) transforms the batch: object to screen with a
   pre-multiplied 4x4 (vf01-vf04), a second pre-multiplied clip matrix (vf16-vf19), perspective divide (`DIV`), STQ
   output (`s,t * Q`), vertex colour times material, fog factor, CLIP plus backface test, ADC bit for strip restarts, and
   it kicks a GIF packet (`XGKICK`) of `ST, RGBAQ, XYZF2` per vertex.
3. Lit passes add a Lambert term from three directional lights; a second pass (prim 0x27c, alpha blend) adds an
   environment (reflection) texture from the normal. The GS draws triangle strips with Z test and bilinear textures.

The oracle runs exactly this code, so the GS vertices in its trace are the ground truth for the transform stage
(`native/tools/match_vu.py` proves the model below against them, see garage.md section 7.6).

## 2. Layering (follows DESIGN 2.1: GT3-revisited `formats/`, `render/`, `scene/`)

| Layer | New files (PROPOSAL) | Role |
|---|---|---|
| `formats/` | `model_pkg.{h,cpp}` | Parse the model package (FORMATS 10): meshes, sub-parts, VIF batches. Pure data, no GPU. Mirrors `tools/kaido_model.py`. |
| `formats/` | `car_db.{h,cpp}` | Car DB id -> model id -> TOC ids (garage.md section 4). |
| `render/` | `model_gpu.{h,cpp}` | Upload a decoded model once into GPU vertex and index buffers (section 3). |
| `render/` | `lights_camera.h` | Camera, projection, light constants (section 5). |
| `render/` | `shaders/model_vs.hlsl`, `model_ps.hlsl` | Section 4. Built like `gs_vs.hlsl` (DESIGN 2.4, SDL_shadercross). |
| `scenes/` | `garage_scene.{h,cpp}` | Scene state machine for screen 0x0A: 2D menu (reuse UI engine) plus the 3D layer (room, car, turntable). |

The 3D layer is a service owned by the scene manager, like in the original (manager-level 3D object persisting between
HOME and GARAGE, garage.md section 1), not by the individual menu screen.

## 3. Asset path: VIF/VU1 replaced by buffers built once (PROPOSAL)

Do not emulate VIF or VU1 at run time. Decode at load, draw with the GPU.

1. **Decode**: for each sub-part, walk the DMA chain as `kaido_model.py` does. For every batch keep `n` vertices:
   `pos (3 x float)`, `uv (2 x s16 / 4096)`, `normal (3 x s8 / 127)` or `colour (4 x u8)`, plus the batch flag byte(s) and the
   bbox header (w of the min qword is the winding sign, FORMATS 10.3).
2. **Strip to list**: the oracle replay shows how the microcode decides strips (garage.md 7.4, FACT from the replay):
   per vertex the ADC bit is set when (a) the vertex is one of the first two of the strip (counter), (b) the CLIP history of
   the last three vertices is non-zero, (c) the strip flag is set (LSB of position Y in the V3-32 layout, or the S-8 / V4-8
   byte), or (d) the triangle is back facing (cross product sign times the batch winding). Convert each strip of a batch
   to an index list with the same rule: triangle `(i-2, i-1, i)` for every `i >= 2` whose flag says kicked; alternate the
   winding with `i & 1`. Do the clip rule on the GPU (hardware clipping) and the backface rule with the GPU cull state.
   Keep both winding variants if the batch winding sign is -1.
3. **Vertex buffer**: one static buffer per package: `float3 pos, float2 uv, uint rgba or snorm normal`. One draw call
   per sub-part (a sub-part is one material). Interleaved 32 bytes per vertex is enough.
4. **Y offset**: the EE adds a constant offset to some vertices before upload (car lowered by `-0.1756`, one wheel
   part `-0.0635` in Z; match_vu.py `objects`). Treat it as a per-object translation in the model matrix, not as a data
   patch. The origin of those numbers (car record field) is open (garage.md section 10).
5. **Wheels** are re-oriented by the EE every frame (match_vu.py classifies them as `transformed`); keep one model matrix
   per wheel, upload as a uniform.
6. **Textures**: decode the bank once (kaido_extract / kaido_model: raw TIM2 blocks and TIM2, CSM1 CLUT swizzle) into RGBA8
   GPU textures with mip level 0 only (the GS trace has `TEX1.MXL = 0`, audit section 5). Sampler: bilinear, repeat or
   clamp from the GS `CLAMP` register stored in the sub-part header (not decoded yet, garage.md section 10).

## 4. Shaders (PROPOSAL; HLSL, built through SDL_shadercross like `gs_vs.hlsl`, DESIGN section 4.2)

Vertex shader inputs: position, uv, rgba or normal. Uniforms (per object): `float4x4 mvp` (the microcode's vf01-vf04 transposed
for column vectors), `float4x4 model_view_clip` (for the same clip test the microcode uses: not needed when the GPU clips),
`float4 material`, `float3 light_dir[3]`, `float3 light_col[3]`, `float3 ambient`, `float2 fog`, `float winding`.

Per-vertex work, exactly what the microcode does (garage.md 7.3):

```
clip   = mvp * float4(pos,1)            // x,y,z,w with the screen scale folded in: x_scr = 2048 + fx*X/W (garage.md 7.5)
q      = 1.0 / clip.w
stq    = float3(uv * q, q)              // PS: sample at stq.xy / stq.z (perspective correct)
colour = vertex_rgba * material * (1/255)
lit    = ambient + sum_i light_col[i] * max(0, dot(normal_obj, light_dir_obj[i]))   // lit program only
fog    = clamp(255 * (clip.w - fog_z0), 0, 255)                                      // 255 = no fog in GARAGE (garage.md 7.5)
```

Pixel shader: texture * colour (the GS "modulate" TFX = 0, double the result for the 0x80 = 1.0 convention: a texel times
a vertex colour of 0x80 is the texel), alpha test and blend as in the GS registers of the draw (`ALPHA`, `TEST`, from the
sub-part header / the A+D packet at VU address 64, garage.md 7.2). The second car pass (prim 0x27c) is a separate draw with
sphere-map UVs derived from the view-space normal and alpha blend; implement it second.

Do not copy the microcode literally: the double-precision and fixed-point details (`FTOI4`, 12.4 coordinates, Z as an
integer) only matter when comparing vertices (section 6). On the GPU use float clip space and a normal depth buffer.

## 5. Per-frame data flow (PROPOSAL)

```
GarageScene::update(dt)        turntable angle, camera (constants in garage.md section 8), selected car
GarageScene::render(frame)
   room  : model matrix = identity; draw sub-parts (day/night package 2857/2858)
   car   : model matrix = rotY(angle) * translate(0,-0.1756,0); draw body LOD by distance (LOD0 / LOD1 as in the trace)
   wheels: four model matrices (per-wheel position and spin), draw
   2D UI overlay: existing sprite path (menu kit)
```

Camera for the garage (FACT, tables 0x3CAB00 / 0x3CAB30): eye `(0, 1.65, 10)`, target `(0, 0.53, 0)` (or `0.45` for the second
preset), horizontal FOV 33 degrees (40 for the second preset), viewport 640 x 448 with the GS 2048 offset. Lights:
three directional lights and an ambient `0.53` (garage.md section 8).

## 6. Comparing with the oracle (PROPOSAL, after audit sections 3 and 6)

Stage the comparison; do not start with pixels.

1. **Object space** (`match_vu.py objects`): FACT already, 337 of 399 distinct batches of the trace are the disc vertices
   up to a constant offset (334 same+offset, 3 identical; 59 wheel batches rewritten by the EE; 3 without a disc match). Native check: our decoded buffers equal those, vertex for vertex.
2. **Transform stage** (`match_vu.py proto`, native C++ unit test with the same numbers): for the batches in the trace, our
   `mvp * pos` divided by w, times 16, must equal the oracle XYZ2 within 1 unit in X/Y and a few units in Z; ST within
   1e-6 relative. Stored as a golden file under `build/`, never in tracked paths (game data).
3. **GS state** (`GSTRACE` with ZBUF, TEX0, ALPHA, TEST): our per-draw state matches (audit section 6).
4. **Pixels**: PSNR >= 35 dB on masked regions only (audit section 3: erode triangle edges by 1 pixel, ignore Z fight,
   ignore `x = 639`), with the field-aware time matching of the memory note on interlace.

Tools: `native/tools/match_vu.py` (stages 1-2), `native/tools/vu1_disasm.py` (reading the microcode), the existing PSNR tool
for stage 4.

## 7. Milestones (PROPOSAL)

1. `model_pkg` + unit test: decode TOC 2474 and TOC 2858 and compare against `kaido_model.py` JSON output (counts, bbox).
2. `model_gpu` + one draw: the car body LOD0, flat colour, camera from section 5, turntable angle fixed. Look at it.
3. Textures and vertex colour: body atlas (512x512 PSMT8), wheels, mirrors. Stage 2 comparison (match_vu proto numbers).
4. Backdrop and bloom: the traced GARAGE state has no 3D room. The backdrop is 2D art drawn into the 3D target before the car (garage.md 7.4, draws 40..47), then the 3D target is composited as a texture with an additive fixed-alpha pass and a bloom chain. The sky dome TOC 2857/2858 (V3-32/V3-16 layout) is not drawn in V 9120..9121; implement it only if a later trace shows it. Reproduce the 2D backdrop with the existing sprite path.
5. Lighting and the reflection pass; fog off.
6. Camera spin: turntable angle as a function of time (the spin tables 0x3CA970/0x3CA9C0 and the angles `+-1.5708` at 0x3CAB80),
   compared per frame with the oracle (stage 4).
7. Integrate with the 2D menu of screen 0x0A (garage.md section 9).

## 8. Open questions

- Z handling: the oracle Z is the VU product `Z/W * 16` as an integer with a huge matrix scale; confirm the depth range
  and `ZBUF` format of the GARAGE frame before choosing the GPU depth format.
- Origin of the `-0.1756` car Y offset (suspension / ride height field?).
- Room/dome: absent from V 9078..9083 and V 9120..9121 (garage.md 7.4, 10). The shadow is a flat quad of the shared package (2479 mesh 0, program vi09 2075, prim 0x6C), GUESS.
- Wheels: per-car tyre vertex rewrite by the EE (`transformed` batches, not affine) is not decoded; with the per-XGKICK matrix the plain projection of the oracle batch data matches the GS exactly (dXY 0, dZ 0) except 112 hub-axis vertices.
- Matrices: use the vf01..04 at the vertex loop, not the run-start values (garage.md 7.7).
