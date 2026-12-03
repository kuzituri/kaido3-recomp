# KAIDO3 "LOAD SYSTEM DATA" screen: where the GS data comes from

Scope: oracle frames 52-168 (presented frame f = vsync f+11), i.e. the screen of FORMATS.md 4b.
Method: env-gated runtime tracing (below), RAM dumps, byte searches, generated-code call graph.
All numbers are measured in this session unless marked **[hypothesis]**.
Tracked code changes: `ps2_memory.cpp`, `ps2_memory.h`, `gs/gs_frontend.cpp`, `ps2_runtime.h` (all env-gated, off by default).
Game bytes are not reproduced here; only addresses, sizes and hashes.

## 1. Instrumentation added

| Switch | Effect |
|---|---|
| `PS2X_TRACE_DMASRC=1` (+ `PS2X_TRACE_GS_FROM/_TO`) | `DMASRC xfer` (each CHCR start: ch, mode, chcr, madr, qwc, tadr), `DMASRC chain` (each chain tag: tag address, id, qwc, addr, irq), `DMASRC image` (each GIF IMAGE block in a GIF chain or linear transfer: EE address of the first pixel byte, bytes, BITBLTBUF/TRXPOS/TRXREG), `DMASRC trxdir`. Image EE addresses come from a GIF-tag walk of the DMA payload, mapped back to EE addresses through the chain segment list. |
| `PS2X_DUMP_RDRAM_VSYNC=70,100,...` (+ `PS2X_DUMP_RDRAM_DIR`) | Writes 32 MB EE RAM after vblank N to `build/native_ref/ram/rdram_vNNNN.bin`. |
| `PS2X_WATCH_RANGES=lo:hi,...` (up to 8, with `PS2X_TRACE_DMASRC=1`) | Every guest store (WRITE8..WRITE128, bulk range writes) that touches a range logs `WATCH vsync pc addr size value`. `pc` is `ctx->pc`, the storing instruction. Hook is in `ps2TraceGuestWrite` (ps2_runtime.h). |

Build: `scripts/build_release.ps1`, **RC = 0** for both builds (DMASRC, then the watch hook). The runner's
unity build took 14 and 40 minutes because of the large `register_functions.cpp` in the working tree (not touched).

Runs (all `PS2X_GS_BACKEND=gl`, `ps2EntryRunner.exe game\SLPM_660.22`):
- **trace**: DMASRC 55-185, RAM dumps at vsync 70, 100, 130, 160. Output: `build/native_ref/dmasrc/`, `build/native_ref/ram/`.
- **watchA**: DMASRC 0-70, watch on the decompression targets and the payload windows. 1.05 M WATCH lines.
- **watchB**: DMASRC 93-94, watch on 0x4C0000-0x4C4000 and 0x3F87C0. 448 WATCH lines.
- Earlier `trace_f` (existing) gave the disc-read log (`PS2X_TRACE_FILES=1`).

## 2. Address map (EE RAM)

| Region | EE address | Bytes | What is there | Written by (pc) | When |
|---|---|---|---|---|---|
| TOC 19068, decompressed | 0x00DD4E80 | 729,072 | block-0 PSMT4 source, 0x00DD4EB0 is a CLUT row | `sub_1447D0` (NRV2E byte stores, pcs 0x14494C/0x144960/0x144990) | vsync 42-48, 8 chunks |
| TOC 19654, decompressed | 0x00F8E3C0 | 217,552 | PSMT4 picture (10912 and 11424 source), CLUT 10704 | `sub_1447D0` | vsync 55-56, 2 chunks |
| TOC 19669, decompressed | 0x010A2A40 | 55,760 | atlas 10688, CT16 10720, CLUT 10660/10664/10752 | `sub_1447D0` | vsync 62 |
| TOC 19308 picture (same bytes as in 19654) | 0x00FA0E90 for 19308 offset 78,800; rows 172 B apart | 399,184 (whole entry) | dot-grid picture for 10912 | copy inside the 19654 buffer (6 sampled rows equal in dumps 70-160) | - |
| unknown entry A | 0x00D00000 | 27,136 | GIF CNT payload area | `sub_1447D0` | vsync 33 |
| unknown entry B | 0x01000000 | >= 20,480 | GIF REF payload (ch2, 0x10A5xxx region) | `sub_1447D0` | vsync 58 |
| GIF chain head, even vsync | 0x004C0D40 | 4,864-5,390 qw per vsync | GIF DMA chain | `sub_1A5550` / `sub_1A51C0` | every vsync |
| GIF chain head, odd vsync | 0x004C14C0 | same | GIF DMA chain | same | every vsync |
| VIF1 chain heads | 0x004C0A40, 0x004C11C0 | 8k-29k qw per vsync | VIF1 DMA chain (VIF codes + GIF) | same | every vsync |
| chain blocks, dynamic | 0x009B9140, 0x009BFC30, 0x009C0FC0 | - | GIF tags; CNT payloads inline (e.g. 0x009BFC40) | not watched; contents differ between dumps 70/100/130/160 | per vsync **[hypothesis: rebuilt with the heads]** |
| chain block, static | 0x010B1EC0 (+4 KB) | - | GIF tags | identical in dumps 70-160 | static |
| REF payloads (GIF) | 0x0043EA40 (+4 KB, static), 0x0043EF60, 0x00444370, 0x004480E0 (+4 KB, changes) | - | draw data (4xxxxx region) | owner not identified | mixed |
| raw compressed staging | 0x0050A500, 0x00587500, 0x0141FB00 | up to 610,304 | raw TOC reads (`sceCdRead`, ra 0x14A164) | DMA of `sub_149FE0` | per entry |

Static check (dumps 70/100/130/160, MD5 of the window): static are the 0xD00000 payload (27 KB), the 0x1000000 payload (20 KB), the 0x00F00000 64 KB VIF1 area, the 19068 region, and the chain block 0x010B1EC0. Changing: the chain heads 0x4C0D40 / 0x4C14C0 (about 219 of 5390 qw changed between dumps 100 and 130), the blocks 0x9B9140 / 0x9BFC30 / 0x9C0FC0, the REF payload 0x4480E0, and the 19654 and 19669 regions as a whole (small patches, section 5). The windows 0x900000 and 0xA00000 are zero in dump 70: the 0x9xxxxx chain data is at 0x9B9140 and up, not at 0x900000.

## 3. Uploads: source of each blob piece

The earlier note (FORMATS 4b.7) said the 0.34 MB blob "does not appear in any decompressed TOC entry". **That is wrong**: every blob group is a verbatim crop of a decompressed entry in RAM. The table below uses the strict test (a non-flat piece matches exactly one (entry, offset) among the located entries) and the DMASRC EE addresses where the GIF path was logged.

| Blob group (dbp, format) | Pieces / bytes | EE source (DMASRC or byte search) | Transformation |
|---|---|---|---|
| **10688, PSMT4, 32x32 atlas** (largest, 161,792 B) | 316 x 512 B | DMASRC: 0x10A5F10, 0x10A6290, 0x10A6610, 0x10A6910 = TOC 19669 + 13,520, 14,416, 15,312, 16,080 (stride 896 B). A second copy sits in 19503 at offsets 9,568..11,232 (not the DMA source). | none: byte-identical crop. |
| **0, PSMT4, block-0 rows** | 4,313 x 16-64 B (101,264 B) | DMASRC: TOC 19068 at offsets 13,456..16,976 (65 unique (EE, bytes) rows); 0x00DD4EB0 = 19068+48 for a 64 B CLUT row | none: row crops (row-major nibbles). The strict test cannot separate these (16 B pieces). |
| **10704, CT32 CLUT** | 528 x 64 B (33,792 B) | TOC 19654 offset 69,456 = EE 0x00F9F310: the 88 non-flat pieces are all the same 64-byte block (one palette repeated); 440 pieces are flat | none. Upload path not logged (ch1). |
| **10720, CT16 16x16** | 79 x 512 B (40,448 B), flat by the strict test | DMASRC: TOC 19669 + 16,848, 18,384, 19,152 (7 unique rows) | none (equal bytes). |

Note on 10704: the byte search matches 19654 offset 69,456 (EE 0x00F9F310) for all non-flat pieces. Other, flat, pieces match at 58,256 (EE 0x00F9C750) and elsewhere; they carry no information.

Upload paths: 7,449 image blocks were seen in the GIF chain path (`DMASRC image where=chain`, EE addresses above; the native fast path never fired). The VIF1 (ch1) path-2 image data is **not** scanned, so the sources of 10912, 11424, 11936, 10704 (partly), 10752 and 10656 (partly) are known only by byte search: 10912 rows = 19308 picture = 0x00FA0E90-based (section 2), 11424/11936 = 19654 (table `src` chunks).

Whole-table check: 110,716 `src` chunks (20.5 MB) equal the RAM bytes at (TOC base + chunk start) in dump 100. Not located: 19308 and 19298 chunks (5.7 MB), which equal RAM bytes only at the 19308 picture copy above (19298 not searched further).

## 4. Draw packets

- **Two DMA chains per vsync**: GIF (ch2) and VIF1 (ch1), both built from tags in the 0x004C0Axx-0x004C15xx area each frame.
- **Double buffer**: GIF head 0x004C0D40 on even vsyncs and 0x004C14C0 on odd (e.g. vsync 62 even, 63 odd, 93 odd, 94 even, 100 even, 101 odd). VIF1 uses 0x004C0A40 and 0x004C11C0 (two slots, parity not clean).
- **Per-vsync volume** (traced): vsync 100: GIF 609 tags, 4,862 qw; VIF1 142 tags, 10,312 qw. Vsync 93: GIF 611 tags / 4,864 qw, VIF1 252 tags / 21,927 qw.
- **Sources of the payload**: REF tags point to 0x0043xxxx-0x0044xxxx (static), to 0x010A5xxx (19669 images), and to 0x00D0xxxx (27 KB entry A). CNT tags carry their payload inline in the chain blocks at 0x009B9140 and up (these change between vsyncs). VIF1 payload addresses are only known to lie in the 0x00F00000 1-MiB bucket (the 19654 buffer area, static); exact addresses not listed.
- **Writers, per frame**: watchB logged 448 runtime stores at 0x4C0A40..0x4C1520 from `sub_1A5550`, `sub_1A51C0`, `sub_1A4FF0` (vsync 93-94). Static write-site counts: `sub_1A5550` 195, `sub_1A51C0` 54, `sub_1A4FF0` 19, `sub_1A8890` 47 (`lui 0x4C; addiu 0xA40` at pc 0x1A89C8-0x1A89D0 gives 0x004C0A40). `sub_1A8890` computes the chain bases and calls `sub_1A4FF0`.

## 5. Writers and call chain

Chain (from `jal` edges of the generated code, `callgraph.py`; indirect calls are not listed):

```
sub_100008 (thread entry)           -> sub_131D20 -> sub_161B60 (contains the main loop 0x161C20)
  -> sub_162560 -> sub_1A8890 (chain bases, 0x4C0A40 / 0x4C14C0) -> sub_1A4FF0
       -> sub_1A5550 (195 stores), sub_1A51C0 (54 stores)  [per-frame tag and packet writers]
```

Decompression and loading:

```
loader sub_149FE0 (sceCdRead of raw entries into 0x0050A500 / 0x00587500, ra 0x14A164)
  -> sub_143E20 (NRV2E wrapper, pc 0x14A230)
     -> sub_1447D0 (NRV2E byte stores: WRITE8 at pcs 0x14494C, 0x144960, 0x144990)
        writes 0xD00000 (vsync 33), 0xDD4E80 (vsync 42-48), 0xF8E3C0 (55-56),
               0x1000000 (58), 0x10A2A40 (62)
```

Who calls `sub_149FE0` is not resolved (no direct `jal`; table or pointer call).

Post-decompression patches (WRITE16/32/64 into the same buffers, vsync 56-70):
- vsync 56, tail of 19654 (0x00FC35C0-0x00FC3690): `sub_151020`, `sub_1516D0`, `sub_1AC470`.
  - `sub_1AC470` is called from `sub_176860`, `sub_1FDD60`, `sub_205830` (from `sub_204FE0`).
  - `sub_1516D0` is called from `sub_1A0C10` <- `sub_1A0E90` <- `sub_207F70`.
- vsync 62-70, 19654 header and 19669 (0x010A4150-0x010A44EC, 0x00F8E55C-0x00F8E95C): `sub_1EDF90` (194 stores), `sub_1EDE20`, `sub_1EDC40` (<- `sub_1ED860` <- `sub_1EBBA0` <- `sub_1EC420`), `sub_1EBB30`, `sub_201960` (<- `sub_2193C0` <- `sub_274530`), `sub_201900`.
- These patches are **[hypothesis]** not yet tied to a blob piece. None of their addresses lies in the DMA source ranges of section 3 (19669 offsets 13,520 and up).

## 6. Next steps

1. Identify the TOC indices of entry A (0xD00000, 27,136 B) and entry B (0x01000000): read the arguments of `sub_143E20` at its call site in `sub_149FE0` (or log the dst and TOC index in a `PS2X_WATCH` run on the read path).
2. Add a DMASRC scan to the VIF1 path-2 image feed (`feedVif1Path2Direct`) to log the EE addresses of 10912, 11424, 11936, 10704, 10752 uploads.
3. Find the caller of `sub_149FE0` (indirect call, probably via the function table). Its state (scene object) drives which entries are loaded.
4. Read `sub_1A5550` and `sub_1A51C0` for what they write (tags vs packet data) and which state word selects the parity and the dynamic draws (fade, spinner, dots). The watch on 0x3F87C0 was silent in vsync 93-94; try the scene byte 0x3F3028 and state byte 0x3B1B60.
5. Check that the patch functions of section 5 do not modify the decompressed bytes used by uploads (compare dumps before and after vsync 62 at the 19669 upload offsets).
6. Confirm the static payload owner of 0x0043EA40 and 0x00444370 (watch that range from vsync 0).

## 7. Open

- Identity of TOC entries A and B (section 2).
- Owner of the static REF payloads at 0x0043xxxx.
- Which function decides the draw list per vsync (the packet builder is known, its inputs are not).
- Whether the post-decompression patches change any uploaded byte.

## 8. Session 2: draw-list structure and status of the derivation (partial)

Status: **not derived yet.** `native/tools/compose_load2.py` renders nothing from `--game` alone; it exits 2 and lists the
blocking layers. Sections 8.1-8.2 are measurements on `build/native_ref/load/table.json` (the trace stream), made to decide
what the derivation must explain. Nothing was built or run (a Release build was active).

### 8.1 Per-vsync draw list (measured on table.json)

- 41,108 events: 23,807 `draw`, 11,951 `tran` (uploads), 5,350 `tex0` (CLUT/texture state). Draw counts per vsync:
  79 at vsync 8, 238 at vsync 100 and 120, 159 at 140, 126 at 160-180.
- Draw records are GS register states plus vertices. Most (prim 6 sprites, textured or flat) repeat:
  the draw multiset of vsync v matches v-2 for **82.6%** of records (vsyncs 60-169), v-4 for 78.9%, v-1 for only 7.6%.
  This is the even/odd GIF double buffer (section 4): the list is built in two alternating slots.
- The records that differ between v and v-2 are few. At vsync 100: 18 of 238. They are triangles (prim 4) with
  `alpha` 68 (0x44, the black fade overlay of 4b.4) and vertices that change, with colours such as (128,128,128,9),
  (0,0,0,38), (0,0,0,0). Vertex x/y are 1/16 px values with a .5 fraction (e.g. 26488 = -72.5 px after the 1728 px
  offset), so these are computed (fixed point or float), not copied integers. Their coordinates are not layout
  records in the disc entries (checked by the arithmetic above; no byte search was run on the decompressed entries).

### 8.2 Experiment: lag-2 substitution (compose_load2 `--lag2`)

Uploads kept as in the trace, the draw list of vsync v replaced by the list of v-2:
mean **22 dB** over frames 52-168 (min 12.3). Frames 52-76 and 132-164 are 25-35 dB; frames 84-124 stay near 12.8 dB.
So a repeated list is not enough: the uploads (`tran`, e.g. the 10912 wave, the 10704 CLUT, the 11424/11936 picture)
change in that range and the copies then sample the wrong texels, or the changing draws there are not the 18 above.
The proper baseline is still `compose_load.py` (56 dB).

### 8.3 Layers still trace-dependent, with the code that would resolve them

| Layer | Status | Resolved by |
|---|---|---|
| Upload descriptors (dbp, dsax, dsay, rrw, rrh, chunk list) | trace (`tran`) | the per-frame builder `sub_1A5550` / `sub_1A51C0` (VIF1 image packets); decode their call arguments and the state they read |
| Upload sources (TOC index, offset) | trace, but the sources are verified (section 3) | a per-entry table or the scene object; find who calls `sub_149FE0` (table/pointer call, unresolved) |
| Draw records: which of the 238 draws exist in vsync v | trace | the scene's update function (not identified; candidates: the dispatcher near `0x19FFD0`, scene byte 0x3F3028) and `sub_1A8890` (47 writes) |
| Dynamic triangles (fade alpha 68, light band, wave) | computed, formulas not derived | the code that writes the triangle vertices (inside `sub_1A5550`); needs the frame counter and the memory-card state word |
| Text (glyph sprites, string table) | not studied | the string-drawing routine (not located) |

### 8.4 Next steps

1. In `sub_1A8890`, find which store/argument selects the upload set and the parity; log its arguments with a
   WATCH run on 0x3F3028 and the state byte 0x3B1B60 (the Release oracle must be idle first).
2. Locate the scene update function (who writes the triangle vertices and alpha 68) and record its formulas per vsync.
3. Then move the 238-record list and the uploads into derived code and compare with `compose_load2 --lag2` style runs.
