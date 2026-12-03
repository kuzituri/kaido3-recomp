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

Status (session 2, superseded by sections 9-14): `native/tools/compose_load2.py` now derives 57% of the draws by rules; the rest is trace-fed (section 13). Original note: `compose_load2.py` rendered nothing from `--game` alone; it exits 2 and lists the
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

## 9. Session 3: the packet pipeline, decompiled (Ghidra, headless)

Tooling: Ghidra 12.1.4 headless (install under `C:\Users\kuzit\tools\craft-anything\0.6.1\...\engines\ghidra`), project
`C:\Users\kuzit\tools\ghidra-ee\projects\kaido3`, scripts `tools/ghidra/KaidoDecomp.java` (decompile at entry) and
`KaidoDecompAt.java`. Command: `analyzeHeadless <projdir> kaido3 -process kaido3.elf -noanalysis -scriptPath <dir with the .java>
-postScript KaidoDecomp.java 0x1a8890 ...` (about 10 s for 4 functions; do not put `;` in the script path, the .bat splits on it;
add `< /dev/null` to avoid the "press any key"). Output is pseudo-C with `FUN_001xxxxx` names.

### 9.1 Function map (addresses are EE virtual)

| Address | Role (verified by reading the pseudo-C and by the RAM dumps) |
|---|---|
| `sub_1A8890` | **Per-vsync frame packer.** Called once per frame. See 9.2. |
| `sub_1A4FF0(chain, layer, parity, field, hdrPtr, hdrTag, flag)` | Builds one layer's DMA chain: calls 1A5550 (always) and 1A51C0 (only if kinds 0x8000/0x10000 or a head tag exists), then ends the chain with a `RET`-like tag (`0x70000000`, VIF code 0x13000000/0x06000000 for layers 0-1, 0 for layers 2-4). |
| `sub_1A5550(chain, buf, layer, noGif)` | For each **kind** block of the layer buffer whose enable bit (word `buf+0x9FE0 \| buf+0x9FE4`) is set, appends a REF tag (`0x30000000 \| qwc`, address `buf+off`, VIF code `0x50000000 \| qwc` = DIRECT on the VIF1 chain, 0 on the GIF chain). A `FLUSHA/DIRECT` 1-qw CNT head (`0x6008000`, `0x50000001`) is emitted before the first REF. Kind table in 9.3. |
| `sub_1A51C0` | Same for the two extra kinds (bit 0x8000 -> block at `buf+0x97A0`, 0x42 qw; bit 0x10000 -> `buf+0x9BC0`) and the caller-supplied tail packet. |
| `sub_1A6160(buf, kind, enable, slotRecord)` | **Slot -> kind block.** Sets/clears the kind's enable bit in `buf+0x9FE4` and, when enabled, rebuilds the block from a 0x48-byte slot record (colour, mode, flags). Kinds 1,7,8,9,10 -> flat-strip blocks (`FUN_0019b480`-style, 0x42 qw); kinds 2-6 -> textured-strip blocks built by `FUN_0019b790` (0xD4 qw) or `FUN_0019bc90` (0x6D qw). |
| `sub_1A6500(buf, layer, field, scale)` | Initialises all kind blocks of one (layer, field, parity) buffer from the layer parameter table at `0x3F87E0 + layer*0x70`: GS setup packet (`FUN_0019C0B0`), 20-strip flat blocks (`FUN_0019B480`), 20-strip textured blocks with the fb0 -> field geometry (`FUN_0019B990` 0xD4 qw / `FUN_0019BE10` 0x6D qw, chosen by `height < table value`). |
| `sub_1A71B0`, `sub_1A7590`, `sub_1A7050` | Fill the layer parameter table (`0x3F87E0`, `0x3F8850`, `0x3F88C0`, `0x3F8930`, `0x3F89A0`: five 0x70-byte records) from the display mode (width/height/field flags): strip width, strip count, half-pixel V offset, sizes `(w/h)` as floats. |
| `FUN_001989A0(pkt, spriteDesc, x, y, idx)` | **Quad emitter** (dynamic packets). Transforms the sprite's corner offsets with the packet-object transform (+0x1C/+0x20 translate, +0x2C/+0x30 scale, +0x34/+0x38 offsets), converts float -> 12.4 fixed with the int/uint trick, and appends the 17-qw A+D block `{TEX0, PRIM(0x154), TEST, ALPHA, TEX1, TEX0(clut), RGBAQ, TEX2, CLAMP, UV/XYZF2 x4}` after the descriptor template `FUN_001A0BA0(...)`. Every sprite is **one CNT packet of 18 qw (`0x5000000C`-style DIRECT)**; `FUN_00197EE0` closes the chain page. |
| `sub_197F70(pkt, nqw, vif0, vif1)`, `sub_197E60` | Packet allocator on a **chain page ring**: appends a CNT (type 1, GIF) or NEXT (type 2) DMA tag in the current page and bumps the page's qw counter (`page[2]`). Page ring state at `0x3F86A0 + 0x10*layer` = {frame counter, page count, ?, page array}; each page record is 0x28 bytes (`+0x18` = tag cursor). The pages are what the doc's "dynamic chain blocks" (0x7B7140, 0x837480, 0x9B9140, 0xA39840...) are. |
| `sub_1980B0`, `sub_1981A0` | Packet-writer object init (`type, parent page, tag, template`) and "begin sprite" (loads the page from the ring: `page = ring[frame % count]`). |
| `sub_1EDC40/1EDE20/1EDF90/1EBB30` | Property setters of the UI object engine (`prop id < 0x12`: per-type table at `0x3C3914`, 8-byte entries select int vs float store; ids >= 0x3C pack bytes into one word). These are the "post-decompression patch" writers of section 5: they write animated values into the object instances inside the 19669/19654 images. |

### 9.2 `sub_1A8890` (pseudo-C, condensed)

```
par   = (iRam3f2698 + 1) & 1;           // chain parity (double buffer)  -> head = 0x4C0A40 + par*0x780 + layer*0x180
fld   = (iRam3f2690 + 1) & 1;           // field parity
if (flags3f87c4 & 1) { FUN_1A8FA0(0x4C2FF0, 1); flags |= 2; }
for (layer = 0..4) for (kind = 0..10)    // slot table 0x4C1940 + layer*800 + kind*0x48, enable mask at +0
    sub_1A6160(buf(layer,fld,par), kind, mask(layer) >> kind & 1, &slot[kind]);   // buf = 0x3F8A40 + layer*0xA000 + fld*0x32000 + par*0x64000
for (layer = 0..4) {                      // scratchpad table 0x70000000, 12 bytes/layer
    sp[layer] = FUN_196AE0(layer, ...);   // head tag of the "dynamic" chain pages for this layer
    sp[layer].tail = sub_1A4FF0(head=0x4C0A40+par*0x780+layer*0x180, layer, par, fld, sp.head, sp.tag, flag);
    // layers 1 and 4 get an extra CNT patch to link 0x4C0BC0 / 0x4C1040 behind the head
}
FUN_152A60(...); ++frame counters at 0x3F86A0 + 0x10*layer; FUN_196C60() x5; ++iRam3f8a10;
```

DMA: ch1 (VIF1) is started at the layer-0 head of the **opposite** parity, ch2 (GIF) at the layer-2 head of the current one
(DMASRC: v100 ch2 `0x4C0D40`, ch1 `0x4C11C0`). **Only layers 0 and 2 are non-empty on this screen**; layers 1, 3, 4 are one end tag.

### 9.3 Layer buffer (0xA000 bytes per layer, x2 fields, x2 parity)

Base `B = 0x3F8A40 + layer*0xA000 + fld*0x32000 + par*0x64000`. Enable word `B+0x9FE0 | B+0x9FE4` (bit set = block sent).

| Kind (1A6160 case) | Enable bit | Block (qwc word, data) | Content |
|---|---|---|---|
| hdr | always | `B+0x0` (16 qw) | GS context setup (`FUN_0019C0B0`) |
| 1 | 0x2 / 0x4 (two variants) | `B+0x100` / `B+0x520` (0x42 qw) | 20 flat strips (clear) |
| 2..6 | 0x8,0x10,0x20,0x40,0x80 | `B+0x940, 0x1690, 0x23E0, 0x3130, 0x3E80` (qwc word at -0x10: 0xD4 or 0x6D) | 20 textured strips (the fb0 -> field copy and similar) |
| 2..6 secondary | 0x100..0x1000 | `B+0x4BE0, 0x5930, 0x6680, 0x73D0, 0x8120` | same, alternate |
| 7, 8 | 0x2000, 0x4000 | `B+0x8E60, 0x9280` (0x42 qw) | flat strips |
| hdr2 | 0x8000/0x10000 path | `B+0x96A0` (16 qw) | GS setup |
| 9, 10 | 0x8000, 0x10000 | `B+0x97A0, 0x9BC0` (0x42 qw) | flat alpha strips (the **fade**, slot k9 of layer 2 = colour word `0x4C000000` at vsync 70, `0` at 100, `0x40000000` at 160: the byte is the fade A) |

Slot table at v70/100/130/160 (RAM dumps): only layer 2 has mask 0x200 (kind 9) and slot `{colour = A<<24, ... , 1, 0, 0x44}`; the slot is the **only per-vsync input** of the buffer system on this screen. All other draws (picture layers, panel, dots, text) are dynamic packets from the page ring (9.1, `FUN_001989A0`).

## 10. Frame anatomy (what the 126-284 draws per vsync are)

Measured on `table.json`, vsync 62-187. Three stages, in order, every vsync:

**Stage A, fb0 (fbp 0, 640x448, ofy 29184 (+8 on even vsyncs = half pixel)):**
1. `CLEAR0`: 20 flat black strips, 32 px wide (prim 6, scissor `[32i, 32i+31, 0, 448]`, xy `(27648+512i, 29184)-(+512, +7168)`).
2. `BG`: vertical gradient, 2 Gouraud triangles (strip order BR, TR, BL, TL; bottom `(163,163,163,128)`, top `(105,105,105,128)`, ALPHA 0x44, TEST 0x30000, full 640x448 minus the half pixel).
3. Picture layers (textured quads, two triangles each, strip order TL, BL, TR, BR; ALPHA 0x44 with per-quad vertex alpha; CLAMP region per quad; CLUT csa per quad). Each textured quad of 10912/11424/11936 is **followed by a flat "vignette" quad** (RGBA `(0,0,0,0)` bottom / `(0,0,0,38)` top, y -1..135) in some phases.

**Stage B, field buffer (fbp 140 on even vsync, 210 on odd; ofy 30976 + 8 for the 640x224 field):**
4. `FCLEAR`: 20 flat black strips (scissor height 224).
5. `GLOW40`: 40 textured strips sampling **fb0 as a 1024x512 CT32 texture** (tbp0 0, tbw 10, TW 10, TH 9, FST, linear): first 20 with ALPHA `FIX=0x40, 0xA8` = `Cs*0.5`, next 20 with `0x68` = `Cs*0.5 + Cd`. V of the strip top = `9` (even) / `1` (odd) in 1/16 px, second tap `+16`: the field is the **box average of two fb0 rows** (rows `2y+0.56` / `2y+1.56` even, `2y+0.06` / `2y+1.06` odd). This is the interlace field downsample; it is not a glow.
6. Panel / text / dots / ring sprites (varies by phase, section 11).
7. `FADE`: 20 black strips, ALPHA 0x44, vertex colour `(0,0,0,A)`.

Phase table (draws per vsync, structure changes): 62: 142; 63-91: 148; 92: 228; 93-122: 238; 123: 236; 124-138: 284 (panel text line, 78 glyph-dot sprites); 139-140: 159; 141-180: 126; 181: 102; 182-184: 82-80; >=188: 0. (At vsync 65 the oracle trace lacks the first CLEAR0 strip, 147 draws; a trace quirk, not a rule.)

## 11. Animation rules (all verified, exact match unless noted)

* Scene timeline starts at vsync 62 (`t = v - 62`).
* **Slide-in**: `x(v) = round(a + (b-a) * S(clamp((v-62)/40)))`, `S(t) = t*t*(3-2t)` (smoothstep), duration 40 vsyncs, error 0-1 unit over 119 vsyncs. Applies to the 4 dot-grid quads (10912, csa 7: x 32760->37880, 27640->32760... per quad, +5120 each) and the 11424 csa 6 quad (22520 -> 27640): i.e. three 320-px tiles slide 320 px to the right.
* **Alpha-in**: vertex alpha `= a*S((v-62)/30)` toward 77 (10912 csa 3), 38 (11424 csa 5, 10912 csa 4; these two also move y 34805 -> 33784 and 37365 -> 36344 with the same curve), 51 (11936 ring, starts 92), 26 (10752 bokeh sprites, start 92). Fit error 3-5 units over 118 samples (the game's float path differs slightly in rounding; not exact).
* **Bokeh sprites** (4 x 48x48 quads, tex 10752 csa 0, alpha 26): travel `x` from `26872` (-48.5 px, parked) to ~37864 (~640 px) with smoothstep legs of ~10-25 vsyncs, 4 different phases, restarting (x series 26872 -> ... -> 26872) with period not yet derived **[open]**.
* **Fade-in** `A = 128,121,115,108,102,96,89,83,76,70,64,57,51,44,38,32,25,19,12` for v 62..80, 0 for 81..140; **fade-out** `A = min(128, floor(3.2*(v-140)))` for 141..180, 0 for 181+. The in-curve is linear-ish but the integer steps are not floor/round of a linear ramp (kept as table).
* **Field parity**: field buffer `fbp = 140` if `v` even else `210`; GLOW V offset `9/25` even, `1/17` odd; fb0-stage `ofy = 29192` even / `29184` odd for BG.
* **CLUT ring step**: the progress ring (PSMT8 tbp 11936) CLUT block base `cbp` advances 10660 -> 10728 in steps of 4 every 4 vsyncs at v 93-138 (FORMATS 4b), one `tex0` CLUT-load event per step (trace-fed here).
* **Dots / text**: `22x22`-pixel sprites at an 11-px pitch (3 rows of ~12, `y = 75.75 + 11 r`, then a second block) use a **1x1 texture at block 0** whose single texel is rewritten by a tiny upload (`dbp 0`, 16-64 B, 85 per vsync) before each sprite: each dot's colour is set by an upload, so the dots/text are *pre-rendered into the block-0 texture row by row* from 19068 (offsets 13,456-16,976; section 3). The row picking logic (which glyph rows, string table) is **not derived**; the string switch "checking" -> "loading" is the state read by the dot-selection code (not located).

## 12. Layout data

* UI object engine data: TOC 19669 (decompressed 55,760 B at EE `0x10A2A40`). Header words `{0x0C, 0x24C4, 0xB500, 0x1C, 0x27, 0x13, 7, 4}`; from `+0x20`, **28 UV-frame records of 5 dwords** `{index, u0, v0, u1, v1}` (floats 0/1: flips and slices of a unit square, so the quads are 9-slice/flip templates), ending at `+0x250`; then 3-dword index triples (`{0,3,1}, {1,1,2}, ...`) which look like sprite -> frame -> clut bindings **[hypothesis]**; **object instances of 0x48 bytes at file `+0x1710`** (EE `0x10A4150`): `{type 8, id, 0,0, x(f), y(f), ..., w 0xA0, h 0x20/0x40, 0x80000000, ..., scale 1.0}`; these are what the property setters of 9.1 overwrite every frame (positions such as 32.0, 8.0, 240.0, 296.0 as floats).
* The picture-layer rectangles and animation endpoints of section 11 (x `32760/37880/43000`, y `33784/34805`, alpha `77/38/51/26`) are **not yet located** in these tables. They are constants of this port (`compose_load2.py` carries only the derived classes), until the instance-record fields are mapped. Proposed next step: dump `0x10A4150 + k*0x48` at vsyncs 62/80/100 and match to the section 11 numbers.

## 13. Status per layer

| Layer / content | Draws (62-187) | Status | Code / data |
|---|---|---|---|
| CLEAR0, FCLEAR, GLOW40, FADE, BG | 12,677 of 22,201 (57.1%) | **derived, exact** (12,658 identical; 19 = oracle quirk at v65) | `sub_1A6500` strip geometry, parity rules (9.2, 10), fade curve (11) |
| Picture layers (10912, 11424, 11936) quads, vignette quads | ~20 per vsync | **rules found, not coded**: smoothstep slide (40) and alpha (30), endpoints are layout constants | 19669 instance records (12), emitter `FUN_001989A0` |
| Bokeh sprites 10752 | 4 | **partly** (path shape known, period open) | same |
| Panel (9-slice, 10688/10720), progress dots (1x1 texture), text | 100-190 | **trace-dependent** | `FUN_001989A0`; sprite descriptors from `FUN_001A0BA0`; 19669 instances |
| Uploads (`tran`: dbp, rect, chunk list) | 11,951 events | **trace-dependent** | static chains `0x10B1EC0` (CNT/REF into 19669), dynamic page ring at `0x3F86A0`; upload content is a verbatim crop (section 3) |
| CLUT loads (`tex0` with CLD) | 5,350 | **trace-dependent** | TEX0 with CLD in the 17-qw sprite packets (CLUT cbp per sprite) |

`compose_load2.py --trace build/native_ref/load/table.json --match`: CLEAR0 99.2% (the 19 misses are v65), BG 100%, FCLEAR 100%, GLOW40 100%, FADE 100%.
`--table` (hybrid: derived classes generated, everything else, including uploads, from the trace): **min 56.44 dB, mean 59.58 dB** over frames 52-168 (compose_load.py full replay: >= 56 dB). The 35 dB bar is met only in this hybrid sense. (Superseded by section 17: without `--trace` the script now renders the screen trace-free.)

## 14. C++ recipe (SDL_GPU)

1. Per frame `v` (screen timeline `t = v - 62`): render **fb0** (640x448 RGBA8 render target, sampled later): clear to black; draw the BG gradient quad with alpha-blend `Cs*As + Cd*(1-As)` (As = 128/128 so it is opaque); draw picture layers as textured quads in listed order with vertex colour `(128,128,128,A)` modulate (TFX 0) and the same blend, texture = PSMT4/PSMT8 picture decoded through its 16/256-entry CLUT (palette bank = csa) with **region clamp** (CLAMP `MINU/MAXU/MINV/MAXV`, mode REGION_CLAMP=3) and bilinear (`lin`) filtering.
2. **Field target** (640x224): clear black; copy fb0 with the two-tap box filter: sample fb0 at `y = 2*row + off` and `+1` where `off = 0.5625 + 0.0625*...`: even field taps at `v = 9/16` and `25/16` px, odd at `1/16` and `17/16` (plus the 0.5 px sprite bias), output `0.5*s0 + 0.5*s1`; or equivalently average rows `2y`, `2y+1` (the oracle's interlace downsample). Present even rows from field 210 and odd rows from 140 (FORMATS 4b: frame f = state after vsync f+11), or simply draw the 448-line progressive image if the host display is progressive.
3. Draw the panel (9-slice from the 10688/10720 atlas), the 1x1-texture dot sprites (a flat colour per dot: skip the texture trick, use the CLUT entry colour directly) and the text, in the order of the stage-B list.
4. Fade: draw a full-screen black quad with alpha `A/128`: `A` from section 11.
5. Parity/field and the half-pixel offsets (`ofy +8` on even vsyncs) only matter if the exact oracle frames must be reproduced; a native renderer can use pixel centres directly.

## 15. Facts vs guesses

Facts (this session): chain heads and parity, kind buffer layout and enable bits, slot table content at 4 vsyncs, the REF/CNT structure of both chains, the 17-qw sprite packet format, smoothstep/alpha parameters, fade tables, GLOW40 geometry, exact-match results above.
Guesses: the meaning of 9.1's page-ring fields beyond what the code shows, the 19669 triple tables, that the dots are pre-rendered text, the exact owner of slot k9 (the fade controller was not located: it writes `A << 24` into `0x4C1940 + 2*800 + 8 + 9*0x48 = 0x4C2210`; find the store with the `PS2X_WATCH_RANGES` hook on `0x4C2210..0x4C2217` for the next session).

## 16. Session 4: upload/texture-binding model and what blocks a trace-free run

(Status at the time of writing; section 17 supersedes it: trace-free now.) Measured facts that bound the remaining work (all on `table.json`, vsync 62-187):

* **Texture binding is a fixed 4-step macro** emitted before every textured quad: `U` image rows -> `U` CLUT row(s) (8x2 CT32 at `cbp 10656/10660/10664`, 64 B or 2x32 B) -> `TEX0 cld=1 psm=19` (load CLUT bank 0 from `cbp`) -> `TEX0 cld=0 psm=20` (select `csa`) -> draw. This is the 17-qw packet of `FUN_001989A0` (TEX0, TEX0(clut), CLAMP...). The VRAM slot `dbp 10912` is **reused by several images inside one frame** (344x256 picture, 160x80 pieces, 320x56 strip), so uploads cannot be hoisted out of the frame; the ordering is part of the item list.
* **All upload sources are contiguous crops with a constant row stride** (63 descriptors in total): e.g. picture 10912 = TOC 19308 +78800, 256 rows x 172 B; 11424 = 19654 +172496, 200 rows x 160 B; ring 11936 = 19654 +4176, 112 rows x 480 B; 16 CLUT blocks 10660..10728 = 19654 +57936 (+1024 each); atlas cells 10688/10720 = 19669 +14416/15312/16080/19152/16848/18384/17616/20688 and 19503 +8672; pieces the trace table stores as `blob` are crops of these (resolved by search: the 4 per-vsync blob cells equal 19669 +14416..20688). The one dynamic source is the ring CLUT `dbp 10704` (chunk base moves by 8 B per vsync: palette rotation, 88 distinct contents).
* **Text**: the 80 (or 78) "dot" sprites are **glyphs**: each is preceded by a 32x22 PSMT4 upload at block 0 (`dbp 0`, one chunk) taken from TOC 19068 at glyph offsets that are multiples of 352 B from `+13456` (font page; glyph index = (off-13456)/352), drawn as a 22x22 sprite at an 11-px pitch (3 lines). The glyph list is constant inside a phase (identical at vsync 100/101/102); only the phase changes the string. Mapping glyph -> character and the string table were not located.
* **Draw items**: the 22,201 draws collapse into 139 items (single quads, glyph sprites, and the 5 strip classes of section 13). Their order is globally consistent (no ordering violation over 126 vsyncs). Per item the only time-varying things are the slide/alpha tracks of section 11 (about 700 scalars before parity folding), the ring `cbp` step, the moving tab sprites of vsync 124-138 and the fade.
* **Ceiling experiments** (replay with parts removed, PSNR frames 52-168 min/mean): without glyph sprites + their uploads 22.5 / 44.9; without atlas uploads (panel) 16.5 / 33.5; stage A + derived classes only (no panel/glyph/ring-field items) 20.2 / 37.2. So the panel (10688/10720) and the text are mandatory for 35 dB on every frame; pictures alone reach a 37 dB mean but not the bar.
* Compressing the event stream into a literal inside the repo was **not done on purpose**: it would be a re-encoding of `table.json`, which the task forbids. The remaining honest work is the object engine: the 139 items correspond to 0x48-byte instances of TOC 19669 (section 12), animated by the property setters; their field map and the string/glyph table are the next RE target. Static facts needed for it: instance array at EE `0x10A4150` (+0x1710 in the entry), UV-frame table `+0x20..+0x250`.

Ghidra hygiene note: run `analyzeHeadless` with a timeout and a verified script directory without `;`; the earlier hang came from a malformed `-scriptPath`.

## 17. Session 5: UI object engine decoded, screen reproduced trace-free

Full write-up: `native/docs/ui_engine.md`. Tools: `native/tools/kaido_ui.py` (package / font / message reader),
`native/tools/kaido_ui_scene.py` (scene model, `UiComposer`), `native/tools/compose_load2.py` (driver).

Result of `python -I native/tools/compose_load2.py --game game` (no table.json, no blob.bin): frames 52-168 **min 51.91 dB,
mean 57.78 dB** (worst 116, 117, 115, 125, 114). Hybrid mode with the trace stays available (`--trace ... --match/--table`).

Answers to the open questions of sections 12-16:

* The "63 upload sources" are whole TIM2 pictures of the packages 19654 / 19669 / 19503 / 19308 (a picture is uploaded as
  PSMT4 rows when header byte +0x10 is clear, as CT16/CT32 words when bit 4 is set: the data is stored GS-swizzled).
* The "139 items" are the object tree of the packages (groups -> parts, drawn in reverse order); the 0x48-byte records of
  section 12 are groups (19 of them at +0x1564, not +0x1710), sprites are 0x68-byte records at +0x58C; the 28 UV-frame
  records `{picture, u0, v0, u1, v1}` select the picture and its flip; the 69 cmd triples are the property-setter id space.
* Text: glyph code = cell index (cells of 352 B from font offset 0x1B0), strings = u16 code messages in TOC 19075
  (messages 334 "checking", 347 "LOAD in progress", prefix 365), layout centred in the type-3 text box (56,142,528,132), 22 px lines,
  advance 11/22 px. Text colour = font CLUT bank 0 (black).
* Animation: group 18 scale S(t/15), alpha-ins S(t/30), tile slides S(t/40) and S(t/30), bubbles S((v-123)/10); the 0.549934 seen in the
  vsync-70 RAM dump is exactly S(8/15). The tweens are measured, the script code and the fade slot 0x4C2210 owner are not located.
* Per-layer status (frames 52-168):

| Layer | Source | Status |
|---|---|---|
| CLEAR0, BG, FCLEAR, GLOW40, FADE | sections 9-11 (code facts) | derived, exact |
| backdrop pictures, tiles, ring, vignette | TOC 19654 objects + tracks | derived (tracks measured); ring CLUT bank steps table measured |
| panel (frame, shadow, flat fill, title) | TOC 19669 objects, scale track | derived |
| text (5 + 4 lines) | TOC 19068 / 19075 + layout rule | derived |
| progress bubbles (vsync 124-138) | TOC 19669 group 15 + shapes | derived (colour mix table measured) |
| bokeh sprites (4) | TOC 19654 group 0 | derived (objects from file; leg start/duration FITTED, section 18) |
| uploads, CLUT loads, VRAM slots | - | not needed: textures are bound directly |

## 18. Bokeh sprites (the faint ">>" at lower right), trace-free

* **Objects [fact, file]**: TOC 19654 group 0 (backdrop part 9, drawn last of the backdrop) = sprites 0-3, 48x48, UV frame 0 (picture 10752), alpha 0.2, anchor (-24,-24), at (24, 24/32/64/80) in the group at (0,312): rows y = 312, 320, 352, 368 px. Drawn in reverse (3,2,1,0), fb0 stage, vertex alpha `26 * S((v-92)/30)` (visible from v93).
* **Motion [fitted, rms 0.3 of 1/16 px over 6 legs]**: sprite left edge `-48 + 688*S((v-s)/d)` (S = smoothstep), parked at -48 otherwise. Legs (s, d): sprite 0 (62,40), (172,30); sprite 1 (72,25), (122,30); sprite 2 (82,30); sprite 3 (97,45). The starts/durations are not in the package (no cmd triples for group 0); they come from the script that issues the tweens (not located), so they stay a measured table (`Scene.BOKEH_LEGS`). Legs after v180 are unobserved.
* Result (trace-free, frames 52-168): min 51.91 -> 54.52 dB, mean 57.78 -> 59.20; frames 95-135 min 51.91 -> 56.43, mean 54.30 -> 57.94 (gain +1.5..+6.4 dB per frame, largest at 116).
