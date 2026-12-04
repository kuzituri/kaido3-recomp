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

## 6. Camera, lights, turntable (tables, GUESS for interpretation)
Tables at 0x3CAAC0 (camera), 0x3CAB00, 0x3CAB60 (light), 0x3CA970, 0x3CA9C0 (spin); FUN_003658D0 applies the turntable rotation.
Exact projection / FOV / orbit radius values not extracted yet (open).

## 7. VU1
- FACT: microprograms A..F live in the ELF .data and are DMA-loaded with MPG; selected by FUN_00197360(ctx, prog)
  (-> FUN_001973E0 with 0x30000000 flag), from FUN_0019A9A0 (model draw begin, FUN_0019B120), FUN_0019CCC0 (environment, program D via FUN_0019CF70)
  and function 0x382370. FUN_0019AF90 loops sub-parts calling FUN_0019ABD0 with FUN_001A2B50 matrices; FUN_0019B0A0 toggles the
  double buffer (param+0x91) via FUN_00198060; base address 0x4020E0 (FUN_00197A50).
- GUESS: the room uses program D (environment), the car C or E. Main loop (transform, clip, lighting, fog) NOT disassembled.

## 8. 2D overlay
Menu kit via ui_engine.md (same UI engine as HOME): instances of section 2, 9 items, shared state machine FUN_0020B820.
While the 3D layer loads, GUESS: only instances 0x123/0x124 are shown until FUN_00366D10 reports ready.

## 9. Native port notes
1. Implement the 2D menu first (reuse HOME code); 3D can be a placeholder.
2. The 3D layer needs: package loader (FORMATS 10), mesh batches as VBOs (pos, uv, normal), textures from the bank (CLUT swizzle in kaido_extract).
3. Car id -> TOC ids via section 4 (kaido_model.car_toc_ids / car_model_id). Keep the loads asynchronous (several MB of LOD0).
4. Use frames of the oracle (V 11921..11954 load, then the steady turntable) as the acceptance image.

## 10. Open questions and trace requests
- Strip break rule and which VU1 program each draw uses: need a VU1 microcode dump + one GIF packet capture of a car draw after the load.
- Camera/light constants: watch FUN_003658D0 and the tables 0x3CAAC0..0x3CAB60 at runtime.
- Arguments of FUN_001A06E0 / FUN_003235A0 / FUN_0017F120 during GARAGE; mgr+0x8C/0x8D timeline.
- What 2829, 18, 19, 20, 35, 21, 2576, 2579 hold exactly (2829 = 4-part wheel-like meshes of 0.16 size, 2576/2579 many small quads).
- Meaning of sub-part header words and flags 0x11/0x12/0x13/0x14/0x410/0x450.
