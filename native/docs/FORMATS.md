# KAIDO -Touge no Densetsu- (SLPM-66022): disc formats and boot screens

Status legend: **[fact]** = observed in the disc bytes, the ELF code, or the trace of a
run of the recompiled runner. **[guess]** = inferred, not yet verified. **[open]** = unresolved.

All numbers are from the extracted disc in `game/` (not tracked). Generated outputs are in
`build/native_ref/` (gitignored). Tools: `native/tools/kaido_extract.py`.

---

## 1. Disc file list

Source: `build/native_ref/disc_files.csv` (generated). 108 files.

| Path | Files | Bytes | Notes |
|---|---|---|---|
| `BUILD.DAT` | 1 | 1,789,550,592 | All game assets; 873,804 sectors of 2048 bytes |
| `BUILD.TOC` | 1 | 318,128 | Index of BUILD.DAT (section 2) |
| `SLPM_660.22` | 1 | 3,029,296 | Game ELF (entry 0x100008) |
| `SYSTEM.CNF` | 1 | 55 | `BOOT2 = cdrom0:\SLPM_660.22;1`, `VER = 2.00`, `VMODE = NTSC` |
| `IRX/` | 23 | 1,010,887 | IOP modules (CDVDSTM, LIBSD, MCMAN, USBD, ...) and `IOPRP300.IMG` |
| `MOV/MV0/` | 22 | 970,096,728 | Movies: `00_OP.PSS` (opening, 129,712,132 B), `01_TITLE`, `02_CNQOP`, `03_CRS01..11`, `04_CLA01..08` |
| `MOV/MV1/` | 19 | 1,412,972,620 | Stage movies `05_IM01..03`, `06_BOS01..11`, `07_BED01..03`, `08_STF01..02` |
| `MOV/MV2/` | 30 | 422,707,320 | Short per-character clips (`AKAG_D.PSS` ... `URAR_D.PSS`, `_N` variants) |
| `mc0/` | 9 | 368,446 | Memory-card save folders (created by the runtime) |
| `README.md` | 1 | 664 | Layout notes for `game/` |

All `.PSS` files start with `00 00 01 BA` (MPEG-2 program-stream pack header) **[fact]**.

---

## 2. BUILD.TOC / BUILD.DAT format

### 2.1 BUILD.TOC layout **[fact]**

Little-endian. Total 318,128 bytes = 16 + 19,882 x 16.

| Offset | Size | Field | Value / meaning |
|---|---|---|---|
| 0x00 | u32 | record count | 19,882 (0x4DAA) |
| 0x04 | u32 | unknown A | 0x10B92AF7 (not decoded; possibly the checksum the game validates) |
| 0x08 | u32 | unknown B | 0x54ED1D03 (not decoded) |
| 0x0C | u32 | BUILD.DAT size | 1,789,550,592 (matches the file on disk) |
| 0x10 + 16*i | 4 x u32 | record i | `(lbn, packed, unpacked, flag)` |

Record fields:

- `lbn`: first sector of the entry inside BUILD.DAT (byte offset = `lbn * 2048`). Nondecreasing
  across records, except one step (19,880 of 19,881 steps).
- `packed`: bytes on disk. For a stored entry this is the raw size.
- `unpacked`: unpacked size in bytes. **0 means stored uncompressed** (266 raw entries, 4 of
  them TIM2). Compressed entries: 19,616.
- `flag`: nonzero for 13,401 records. Meaning **[open]**.

Each record is a TOC index `i` (0-based). `build/native_ref/toc.csv` lists all 19,882 records.

### 2.2 How the runtime sees the files **[fact]**

- BUILD.TOC is registered by `sceCdSearchFile` at pseudo-LBN `0x100000` (1,048,576) and is
  156 sectors long; BUILD.DAT starts at `0x10009D` (1,048,733) (the earlier text said `0x10001D`, which is numerically
  1,048,605 and does not match the trace).
- BUILD.DAT is registered at `0x10009D` = 1,048,733. The game's LBNs (from BUILD.TOC) are therefore
  `trace_lbn = 0x10009D + toc_lbn` (= 1048733 + toc_lbn). Evidence (build/native_ref/re/r1.err, a run to vsync 8300):
  of 182 BUILD.DAT reads, 174 start exactly on a TOC record with 0x10009D and only 20 with 0x10001D; e.g. the read
  `lbn=1910408 sectors=298` (vsync 8003) is TOC 19297 (lbn 861675, 298 sectors) and `lbn=1910706 sectors=556` is
  TOC 19298 (lbn 861973, 556 sectors). The remaining reads start mid-entry (streams).
- The MOV files are registered the same way, for example `\MOV\MV0\00_OP.PSS;1` starts at
  pseudo-LBN `0x1D55EA`.
- The sync-load path `0x14AD90` (wrapper `kaido3SyncLoad_14ad90`) and the CD thread read
  through `sceCdRead` (`PS2Recomp/ps2xRuntime/src/lib/Kernel/Stubs/CD.cpp`), which maps the
  LBN onto the registered host file. `cdImage` is empty by default **[fact]**.

### 2.3 Compressed entry container **[fact]**

A compressed entry starts with an 8-byte magic, followed by a header in big-endian fields:

| Offset | Size | Field |
|---|---|---|
| 0x00 | 8 | magic `00 E9 55 43 4C FF 01 1A` |
| 0x08 | 4 | zero |
| 0x0C | 2 | `0x072B` in every sampled entry (meaning **[open]**) |
| 0x0E | u32 BE | total unpacked size (= TOC `unpacked`) |
| 0x12 | u32 BE | unpacked size of this chunk |
| 0x16 | u32 BE | packed size of this chunk (data bytes) |
| 0x1A | packed | chunk data |

The chunk loop is in `0x143E20` (disassembled): read the chunk header, decompress with
`0x1447D0` when the packed size is smaller than the unpacked size, otherwise copy the bytes
raw. The chunk header is assumed to repeat for later chunks; every sampled entry was a single
chunk (total == chunk unpacked) **[fact for sampled entries; multi-chunk unverified]**.

---

## 3. Compression: NRV2E (UCL family), LE32 bit buffer

The decompressor at `0x1447D0` is NRV2E **[fact, from the disassembly]**:

- Bits come from a 32-bit little-endian word, read MSB first. A new word is loaded when
  the 32 bits run out (4 bytes; the byte pointer is shared with the literal reader).
- It has a "repeat last offset" case (`m == 2`) and a `+1` length bonus for offsets `>= 0xD00`.
- Initial last offset is 1.

Pseudo-code (this is what `native/tools/kaido_extract.py` implements):

```
last = 1; out = []
while len(out) < unpacked:
    if bit():                               # literal
        out.append(byte()); continue
    m = 1
    loop: m = 2*m + bit(); if bit(): break  # gamma prefix
    if m == 2:
        t3 = last                           # repeat last match offset
    else:
        off = ((m - 3) << 8) + byte()
        t3 = off + 1; last = t3
    ln = 2*bit() + bit()
    if ln == 0:
        ln = 1
        loop: ln = 2*ln + bit(); if bit(): break
        ln += 2
    if t3 >= 0xD01: ln += 1
    ln += 1                                 # the asm copies one byte before the counted loop
    src = len(out) - t3
    repeat ln times: out.append(out[src]); src += 1
```

Verified **[fact]**: decoded output lengths equal the chunk unpacked sizes exactly for entries
1, 3102, 3103, 3106, 0 and 3101; entry 1 decodes to a valid TIM2 header. The number of input
bytes consumed is 5 short of the chunk for entry 1 (5,964 of 5,969), so the end-of-stream
marker is not identified **[open]**.

Stored (`unpacked == 0`) entries are read as raw bytes.

---

## 4. TIM2 as used by KAIDO **[fact unless marked]**

File header (16 bytes): `"TIM2"`, version `0x04`, format `0x00`, u16 picture count, 8 reserved.

Picture header (48 bytes = 0x30) at offset 16. **Data order inside a picture (fact, verified on
TOC 1-10 against the GS VRAM upload and the frame dumps):** the picture header is followed by the
image (`img_size` bytes, linear, row-major, 1 byte per texel for PSMT8), and the CLUT is the
**last** `clut_size` bytes of the picture (`total` = 48 + img + clut). Our first extractor read the
CLUT right after the header; that was wrong and is the cause of the "all-zero CLUT" entries 1-4
(the first 1 KiB of image data was read as CLUT).

| Offset (in picture) | Size | Field | Observed |
|---|---|---|---|
| 0x00 | u32 | total size | 144,432 for a 320x448 PSMT8 picture |
| 0x04 | u32 | CLUT size | 1024 (256 colours x 4) or 64 (16 x 4) |
| 0x08 | u32 | image size | 143,360 |
| 0x0C | u16 | header size | 0x30 |
| 0x0E | u16 | CLUT colours | 256 or 16 |
| 0x10 | u8 | (unknown) | 0 |
| 0x11 | u8 | mip count | 1 |
| 0x12 | u8 | CLUT type | 3 (RGBA32) |
| 0x13 | u8 | image type | 5 (8-bit indexed) observed; 4 for 4-bit **[guess]** |
| 0x14 | u16 | width | 320, 256, 128 |
| 0x16 | u16 | height | 448, 256, 128 |
| 0x18 | u64 | GS TEX0 | PSM = bits 20..25: `0x13` PSMT8, `0x14` PSMT4 |

Image formats seen: PSMT8 (0x13) at 320x448 (TOC 1-10, 11, 16), 256x256 (11, 16), PSMT4 (0x14)
at 128x128 and 256x128 with a 16-colour CLUT (12, 13).

**CLUT layout and CSM1 [fact]:** the 1 KiB CLUT is a linear 16x16 block of CT32 colours (4 bytes
RGBA, byte order R,G,B,A). The palette index `e` (0-255) uses the colour at linear position
`swizzle_csm1(e)`, where `swizzle_csm1(i) = (i & ~0x18) | ((i & 0x08) << 1) | ((i & 0x10) >> 1)`.
Checked: `vram_palette[e] == tail_clut[swizzle_csm1(e)]` for all 256 entries of TOC 1 and TOC 2
(the GS VRAM palette was read with the recomp's own CT32 addressing).

CLUT alpha: GS alpha `0x80` = opaque, so `A_out = min(255, A*255/128)` for display. Decoded as
RGBA in `kaido_extract.py`; the frame-match results below use the RGB channels only.

Decoded pictures are written to `build/native_ref/logos/toc%05d_pic%02d.png` (regenerated after the
layout fix).

Texture addressing (GS PSMT8, PSMT4, CT32) is implemented in `build/native_ref/gs_decode.py` with
the tables parsed from `runtime/gs/ps2_gs_psmt8.h`, `ps2_gs_psmt4.h` and `ps2_gs_psmct32.h`.

---

## 4a. GS draw recipe for screens B-F **[fact unless marked]**

Traced with `PS2X_TRACE_GS=1 PS2X_TRACE_GS_DUMPTEX=<dir>` (0-1000 vsync, `PS2X_GS_BACKEND=gl`).
Trace lines: `GSTRACE` (per draw: prim, TME/ABE/FST, TEX0, CLAMP, ALPHA, TEST, FRAME, XYOFFSET,
SCISSOR, vertex XY raw/screen, UV, ST, RGBAQ), `GSTRANS` (image transfers, BITBLTBUF/TRXPOS/TRXREG),
`GSCLUT` (CLUT change by hash), `GSDUMP` (first draw per texture key; raw VRAM slices in
`<dir>/vram_<key>_tex.bin` (1 MiB from tbp0*256) and `_clut.bin` (8 KiB from cbp*256)).
Off by default; with the env vars unset the run produced 0 GS trace lines.

Per screen, each picture is uploaded just before it is drawn:

1. **Image upload**: `GSTRANS dbp=9024 dbw=8 dpsm=19 rrw=320 rrh=448` (PSMT8, host-to-local,
   linear host data). Source = the TOC picture (`TOC 1` for the left half, `TOC 2` for the right).
2. **CLUT upload**: `GSTRANS dbp=8992 dbw=1 dpsm=0 rrw=16 rrh=16`: the 1 KiB CLUT as a 16x16 CT32
   block (`TOC` picture tail, linear).
3. **Left sprite**: PRIM sprite (type 6), TME=1, FST=0, TEX0 tbp0=9024, tw=9 (512), th=9,
   psm=19, tcc=1, cbp=8992, cpsm=0 (CT32), csm=0 (CSM1), csa=0, cld=1 (load CLUT); frame FBP 140
   (field A) or 210 (field B), FBW=10 (640 px), PSM=0 (CT32); XYOFFSET raw (27648, 30984) for
   field A and (27648, 30976) for field B (raw 1/16 px); vertices screen (-0.5,-0.75)-(319.5,223.25)
   (A) and (-0.5,-0.25)-(319.5,223.75) (B); UV raw (0,0)-(5120,7168) = texels (0,0)-(320,448);
   RGBAQ (128,128,128,128); ALPHA 0x44; TEST 0x30000.
4. **Right sprite**: identical except screen x = 319.5-639.5 (i.e. +320) and the same texture
   tbp 9024. The right picture is therefore the second upload into the same address, drawn right
   after the first upload is consumed.
5. Output: texture row `r` of each picture -> output row `r` at x offset 0 (left) and 320 (right).
   The composed frame equals the dump exactly (see section 8). The two fields (fbp 140, 210) each
   cover 224 rows with a 448-row UV range (2 texels per field row); the field-to-row mapping in
   PMODE/DISPFB was **not** traced and the exact result is taken as the reference **[fact: result;
   guess: even/odd field split]**.

Fade (**fact**, verified on every fade frame of B-F with `build/native_ref/fade/track_*.txt`):

- The fade is a GS MODULATE with a per-field factor M, not a CLUT rewrite. Texel colour
  `c` (from the TIM2 picture, final index colour) is written as `out = min(255, (c*M) >> 7)`.
  M = 128 is unfaded. Exact match 97-100 % of channel values on the fade frames; the remaining
  errors are +-1..2 on near-black pixels (see "open" below).
- **The two interlace fields get different M on the same frame** (even rows = field 0, odd rows =
  field 1). This is the reason that a single brightness k(f) fitted poorly (34-40 dB).
- Fade steps: n in 0..30, `M = round(128*n/30)` (integer form `(256*n+30)//60`). Two step
  sequences per screen, Q1 and Q0 (fade-in) or R0 and R1 (fade-out):
  - Fade-in starting at frame S, d = f - S: `Q1 = min(30, 2*floor(d/2)+1)`,
    `Q0 = min(30, 2*ceil(d/2))`. The field whose row parity equals the parity of S uses Q1,
    the other uses Q0.
  - Fade-out starting at frame T, d = f - T: `R0 = max(0, 30 - 2*ceil(d/2))`,
    `R1 = max(0, 29 - 2*floor(d/2))`. The field whose row parity differs from the parity of T
    uses R0, the other uses R1.
  - Static between the fades: n = 30 on both fields (M = 128).
- Window per screen (frame indices, same clock as section 5):

| Screen | TOC pair (L,R) | Fade-in start S | Fade-out start T | Last frame shown | Last frame with unfaded x=639 |
|---|---|---|---|---|---|
| B | 1, 2 | 180 | 241 | 272 | 271 |
| C | 3, 4 | 272 | 333 | 364 | 363 |
| D | 5, 6 | 365 | 486 | 517 | 517 |
| E | 7, 8 | 518 | 639 | 670 | 670 |
| F | 9, 10 | 671 | 792 | 823 | 822 |

  Fade-in lasts 30 frames (S..S+30, ends at n = 30), fade-out 30 frames (T..T+30).
- **Column x = 639 is not faded [fact]**: it stays at M = 128 until the frame listed above.
  This is the rightmost column of the right picture (not affected by the fade).
- Frames outside the windows are black (zero), except the one-column tail above.
- Frame 823 (after F) is fully black; the model gives 99 dB there.

**Open [fact]:** low-level residue. Near-zero fade frames carry +-1..2 noise against the formula
(e.g. frame 515 odd field: spread of 1-2 around `c*4>>7`, no 4x4 phase pattern found). This is
the cause of the 37-41 dB minima on D/E/F transitions (365, 517, 518, 670, 671, 822); not a dither
matrix (checked: no spatial phase). Mechanism **[open]**.

Screen A is **not** a copyright screen and is not part of this recipe. See section 4b.

## 4b. Screen A (frames 52-168): memory-card "LOAD SYSTEM DATA" screen **[fact unless marked]**

Status: rebuilt by `native/tools/compose_load.py` from the disc TOC entries plus a GS replay recipe.
Frames 52-168: **min 56.44 dB, mean 59.58 dB** (table in 4b.10; target >= 40, acceptance >= 35).
The recipe is complete for the picture. The draw list is still a constant table extracted from the
GS trace (4b.8, **[open]** as game logic). 98.7 % of the uploaded bytes (CLUT included) come from disc
entries; the remaining 0.34 MB is a constant blob (4b.7).

Tools and inputs (all untracked, `build/native_ref/`):
- `trace_f`: `PS2X_TRACE_GS=1 PS2X_TRACE_GS_FROM=0 PS2X_TRACE_GS_TO=190 PS2X_TRACE_GS_HOSTDUMP=<dir>
  PS2X_TRACE_FILES=1 PS2X_GS_BACKEND=gl`. Host dump = raw bytes of every host->local chunk
  (`host.bin`, `host_index.txt`: seq vsync dbp dbw dpsm dsax dsay rrw rrh offset size).
- `load/table.json` (+ `blob.bin`): ordered events (uploads, TEX0 writes, draws) generated by
  `load/gen_table.py` from the trace. `load/psnr_table.txt`: output of `compose_load.py --table`.

### 4b.1 Timing and display **[fact]**

- Presented frame f shows the GS state after **vsync v = f + 11**. Found by comparing draw state with
  the oracle: shifts -3..+3 of the vsync around f+10 were tried; +11 is best for every frame tested
  (58-59 dB at +11 against 56 dB at +10). The 1:1 index-to-vsync assumption of section 5 does not hold
  for screen A.
- Each vsync draws one 224-row field, CT32, FBW 10 (640 px): **fbp 140 on even vsyncs, fbp 210 on odd**.
  Output (448 rows): **even output rows = field fbp 210 (row y -> output row 2y), odd output rows =
  field fbp 140 (row y -> output row 2y+1)**. The opposite assignment gives 27 dB (verified).
- Field geometry: the two fields differ by a half-pixel vertical offset (XYOFFSET ofy 30976 vs 30984
  raw; sprite y +0.5). Both fields are drawn each frame with their own parity.
- Frame buffer fbp 0 (448 rows, FBW 10) is also drawn each frame (gradient, glow source). It is **not**
  the displayed image: its 448 rows scored 20 dB against the oracle.
- Frames 0-51 and 169-182: black (no draws). Frame 183 on: not covered here.

### 4b.2 Uploads (host to local) **[fact]**

- 11904 transfers for vsync 62-190, 26.55 MB of host data. Formats: PSMT4 (dpsm 20), PSMT8 (19),
  CT32 (0), CT16 (2). The PSMT8 spinner texture (tbp 11936) is uploaded as CT32 words (dpsm 0,
  120x112 chunks) - the bytes are the raw memory image, so the same bytes are reinterpreted.
- Replay VRAM check: for every texture footprint compared against the GL dump (`trace_*/tex`,
  first draw of each key), the replayed VRAM is byte-identical (1.0 agreement for PSMT4 and PSMT8).
- Byte source of each upload (table entry `chunks`): either `src = [TOC index, start]` with `size`
  (contiguous bytes of the decompressed entry), or `blob = [offset, size]` (constant). Per-row pieces
  are used where a chunk is a 2-D crop of a picture (4b.7).

### 4b.3 CLUT **[fact]**

- A CLUT is loaded **at the TEX0/TEX2 register write** (GSFrontend `GS_REG_TEX0_*`, `GS_REG_TEX2_*`), not
  at the draw. The load uses the TEX0 value being written. CLD semantics (GSGlBackend::MirrorLoadClut):
  cld 0, 6, 7: no load; 1: load; 2 / 3: load and latch cbp into slot 0 / 1; 4 / 5: load only when cbp
  differs from latch slot 0 / 1 (then latch it). Draws with cld 0 reuse the 256-entry cache (by csa
  slot, not by cbp). A load at the draw (cld 1 only) leaves cld 0 draws with an empty palette (black
  glyph borders in the replay); write-time loading is required.
- CT32 CLUT, 4-bit (PSMT4): entry e (0..15) is read from the CT32 pixel at (x, y) of block cbp
  (bw 1, 64-px pages): `s = e with bits 3 and 4 exchanged`, `x = s & 15`, `y = s >> 4`, and stored at
  `(csa & 15) * 16 + e`. 8-bit (PSMT8, CSM1): entries `csa*16 .. 255` from the same mapping (LoadClutUnlocked).
- Lookup: PSMT4 index i -> cache[(csa & 15)*16 + i]. PSMT8 CSM1 -> block = min((i & 0xF0) + csa*16, 240),
  entry = block + (i & 0xF), as LookupCLUT.
- Layout of the palettes in VRAM: 16-entry groups are uploaded as 8x2 CT32 blocks at cbp 10656..10728
  (dsax 0 / 8, dsay 0..6 step 2), so one cbp block holds several palettes.

### 4b.4 Draw rules **[fact; from gs_cpu_backend.cpp, equal to the GL shader for these cases]**

- Sprite (PRIM 6, 2 vertices): screen = xy - XYOFFSET/16. Pixel x covered when ceil(x0) <= x <= ceil(x1)-1
  (same in y), clipped to SCISSOR (inclusive). Colour = vertex 1 (flat). Texture coordinate linear in
  x, y at integer pixel positions (u in 1/16 texel units, interpolated as floats).
- Triangle (PRIM 4, one triangle per record): pixel centres (x+0.5, y+0.5); top-left fill rule with
  exact edge functions in double precision; barycentric weights from the same edge values;
  IIP=1 Gouraud (floor, clamp 0..255), IIP=0 flat (vertex 2); UV interpolated then truncated to 1/16 texel.
- Texture lookup: point sampling, or bilinear when TEX1 selects linear
  (per draw `lin = MMAG | (MMIN == 1) | (MMIN & 4)`, as GSFrontend). Bilinear: sample at (u - 0.5),
  weights `wx = round(256 * frac)` clamped 0..256, four point samples, `(sum + 32768) >> 16`.
- CLAMP wrap modes 0-3 applied per axis (REPEAT mask, CLAMP, REGION_CLAMP, REGION_REPEAT).
- TFX modulate: `c = (t * v) >> 7` clamped; alpha `(ta * va) >> 7` when TCC = 1, else vertex alpha.
  Vertex colour 128 is unity.
- Alpha test (TEST bit 0): ATST/AREF; a failing pixel with AFAIL = 1 (FB_ONLY) still writes colour
  (the zero-colour sprites with TEST 0x31001 do write). Z test is always-pass (ZTST = 1) on these draws.
- ALPHA blend (ABE = 1): `((A - B) * C >> 7) + D`, with A/B/D selecting source (0), dest (1) or 0, and
  C = source alpha (0), dest alpha (1) or FIX (2). Used forms: 0x44 = (Cs - Cd) * As + Cd (normal blend),
  0x40000000a8 and 0x4000000068 = FIX 0x40 blends (glow / darkening).
- Writes are CT32 with the alpha byte of the source (FBA = 0), no DATE, FBMSK = 0.

### 4b.5 Layers **[fact for texture, CLUT and blend; guess for the role names]**

Draw records in `load/table.json` (vsync 0-190): 23 807, of which 17 757 sprites (PRIM 6) and 6 050
triangles (PRIM 4). Per-layer counts below are the textured draws of that table.

| Layer | Draw type | Texture (tbp, psm, tbw, tw x th) | CLUT (cbp, csa) | Notes / role **[guess]** |
|---|---|---|---|---|
| Background gradient | PRIM 4, untextured, IIP 1, ALPHA 0x44 | none | - | Colours 163 (y 447) to 105 (y -1), alpha 128; full screen, both fields and fb0 |
| Dot grid and wave (base) | PRIM 4 + 6 | PSMT4 10912, 320 x 448 used (picture 344 px wide, 4b.7) | 10656, csa 3/4/7 | 948 textured draws |
| Light band (lower wave) | PRIM 4 | PSMT4 11424, 512 x 256 | 10656, csa 5/6 | Curved band (glow/light), 474 draws |
| Progress ring | PRIM 4 / 6 | PSMT8 11936, 256 x 256 (16 segments) | cycles 10688..10728 then 10660..10728, see 4b.6 | Animated ring, 176 draws |
| Panel, title and body text | PRIM 4 / 6 | PSMT4 10688 (128 x 128), 10720 (128 x 64), 10752 (64 x 64) | 10656..10664, csa 0..15 | Rounded panel border, title, body text, 3 000+ draws |
| Glow and darkening | PRIM 6, tme 1, sampling fb0 | CT32 at tbp 0 (fb0), tw 10 th 9 | - | FIX-alpha blends 0x40 (4b.4) |
| Fade overlay | PRIM 6, untextured | none | - | Black (0,0,0,A) strips, 20 per field, 4b.6 |
| Progress dots | PRIM 4 / 6 | as above | - | From vsync 124, 4 draws move each frame (vertex y changes) |

Texture base 0 PSMT4 draws (3730 records, 1x1 texture) read the nibble at block 0 (which is also an upload
target) and are kept as they are in the table.

### 4b.6 Animation and fade rules **[fact]**

- **Fade** is a black overlay, not a palette change. Overlay draws: PRIM 6, untextured, ALPHA 0x44,
  rgbaq (0,0,0,A), 20 strips of 32 px per field. The blend gives `out = Cd + ((-Cd * A) >> 7)` (arithmetic
  shift, i.e. Cd - ceil(Cd * A / 128)). A per vsync v:
  - fade-in, v = 62..80: A = 128, 121, 115, 108, 102, 96, 89, 83, 76, 70, 64, 57, 51, 44, 38, 32, 25, 19, 12
    (= floor(128 - 6.4 * (v - 62)), 19 steps); v = 81..140: A = 0.
  - fade-out, v = 141..180: A = floor(3.2 * (v - 140)) (3, 6, 9, 12, 16, ... 128); after 180 the overlay ends.
  The steps use one value per vsync (the field parity alternates the fbp, not the value).
- **Progress ring**: the PSMT8 texture 11936 is fixed; its CLUT base cbp advances by one 4-block step
  every 4 vsyncs: vsync 93 -> cbp 10688, 94-98 -> 10692, 99-102 -> 10696, ... 132-138 -> 10728, then
  139-141 -> 10660, 142-145 -> 10664, ... 167 -> 10688 (table `spinner` in 4b.8). Each step is a TEX0 write
  with cld 1 (load).
- **Progress dots**: from vsync 124 to 138, 4 draws change their vertex y each frame; all other geometry is
  static from vsync 93 to 122. Their per-frame positions are in the table; the closed form is **[open]**.
- **Static phase** (frames 83-111 = vsync 94-122): no geometry change other than the parity offset.

### 4b.7 Texture sources (disc) **[fact unless marked]**

Entries are TOC indices (kaido_extract `read_entry`). Use by bytes (table, 26.2 MB of upload data):

| TOC | Storage | Used for | Notes |
|---|---|---|---|
| 19654 | NRV2E 12 416 -> 217 552 | 11936 (CT32 spinner, 4.7 MB), 11424 (PSMT4 light band, 6.8 MB), others (about 6.7 MB) | Contains PSMT4 picture rows at byte 76 496, pitch 172 (344 px) |
| 19308 | NRV2E 92 061 -> 399 184 | 10912 (PSMT4 dot-grid and wave, 5.2 MB) | Same picture as 19654 at a different base |
| 19068 | NRV2E 306 715 -> 729 072 | block 0 PSMT4 uploads (1.2 MB) | Feeds the 1x1 texture reads |
| 19669 | NRV2E 13 679 -> 55 760 | 10752 (CT16 and PSMT4), 10720 (CT16) | Text atlas pieces |
| 19298 | stored, 1 138 384 | 10752 PSMT4 (405 KB) and CLUT blocks | Raw |
| 19503 | NRV2E 2 933 -> 16 480 | 10688 PSMT4 atlas (partly), CLUT blocks | Small picture |

- **Crop rule [fact]**: a host chunk is a sub-rectangle of a source picture. For PSMT4 it is row-major
  packed nibbles (low nibble first). Row r of a chunk (rrw/2 bytes, dsax even) is at
  `base + (dsay + r) * pitch + dsax / 2`. The picture of 10912 has base 76 496 and pitch 172 in TOC 19654.
  The 11936 CT32 rows have pitch rrw * 4 in TOC 19654.
- Rows are taken from the entry when they match byte for byte (the resolver anchors on the first non-flat
  row, then checks every row). Unmatched rows go to the blob. Flat rows (one repeated byte) are
  interchangeable.
- **Open**: 0.34 MB remain in the blob: the text atlas 10688 rows (162 KB), block-0 uploads (101 KB),
  CT16 pieces of 10720 (40 KB) and CLUT block 10704 (34 KB). These rows did not match any entry under
  the anchor rule; their TOC source is not identified.

### 4b.8 Recipe for a C++ port

1. Load TOC/BUILD.DAT (sections 2-3) and the frame-by-frame event list (below).
2. Run the events in order. Each event is one of:
   - TRXDIR upload: write bytes (from the disc entry or the blob) to VRAM with the GS address
     function of the format (`ps2_gs_psmt4.h`, `ps2_gs_psmt8.h`, `ps2_gs_psmct32.h`, `ps2_gs_psmct16.h`).
   - TEX0 / TEX2 write: CLUT load with the CLD rules of 4b.3 (uses VRAM at that moment).
   - Draw: rasterise per 4b.4 into the CT32 frame buffer of its FRAME fbp, reading textures from VRAM.
3. At the end of vsync v, output frame f = v - 11: even rows from fbp 210, odd rows from fbp 140 (4b.1).
4. **Event list [open]**: the draw list (about 23 000 records, 117 frames) is a constant table taken from
   the trace (`load/table.json`). The game code that builds these draws (its GS packet builder for
   screen A) is not identified. The per-frame variation is small: fade alpha (4b.6), spinner CLUT (4b.6),
   4 dot draws (4b.6), and the 0.5-px field parity. The draw count changes at vsync 92/93, 123/124,
   139/141 (the phase changes of 4b.9).

Facts vs guesses: TOC layout, formats, CLD, CLUT and ALPHA semantics, field mapping and +11 timing,
fade values and the spinner step are **[fact]** (verified by replay against the oracle). Layer role
names, "progress dots" and "glow" are **[guess]**. The draw table and the 0.34 MB blob are **[open]**.

### 4b.9 Phases (vsync; presented frame = vsync - 11)

| Phase | Vsync | Frames | Draws per vsync | Content |
|---|---|---|---|---|
| Fade-in | 62-80 | 51-69 | 142-148 | Overlay A falls 128 -> 12, then 0 at vsync 81 |
| Static | 93-122 | 82-111 | 238 | Background, text, panel, ring cycling |
| Changes | 123-138 | 112-127 | 236-284 | Panel/text update, 4 dot draws move |
| Fade-out | 141-180 | 130-169 | 126-159 | Overlay A rises 3 -> 128 |

### 4b.10 PSNR of the rebuild against the oracle (`compose_load.py --table`) **[fact]**

Frames 52-168, 117 frames: min 56.44 dB (frame 131), mean 59.58 dB. Groups of eight frames (min / mean):

| Frames | Min | Mean |
|---|---|---|
| 52-59 | 61.2 | 64.3 |
| 60-67 | 59.4 | 60.4 |
| 68-75 | 58.2 | 58.5 |
| 76-83 | 58.3 | 58.3 |
| 84-91 | 58.4 | 58.4 |
| 92-99 | 58.4 | 58.4 |
| 100-107 | 58.4 | 58.4 |
| 108-115 | 58.4 | 58.4 |
| 116-123 | 58.3 | 58.4 |
| 124-131 | 56.4 | 57.9 |
| 132-139 | 56.5 | 57.1 |
| 140-147 | 57.5 | 58.5 |
| 148-155 | 58.8 | 60.2 |
| 156-163 | 61.8 | 62.6 |
| 164-168 | 64.8 | 66.9 |

Sensitivity (replay): skipping the 10912, 11424 and 11936 uploads drops the minimum to 33.8 dB (mean
39.1), so the texture bytes are needed. Skipping the fade overlay was not tested.

---

## 5. Boot-screen timeline

Source: `build/native_ref/frame_stats.csv` (mean RGB, frame-to-frame mean abs diff) from a
`PS2X_GS_BACKEND=gl` run with `PS2X_FRAME_DUMP_EVERY=1`. Output is 640x448 PPM, one per presented
frame (`frames_boot/frame_NNNNN.ppm`, 860,175 bytes each, about 5.2 GB for 6,000 frames).

Time: frame index = presented frame index; at 59.94 Hz, 1 frame = 16.68 ms. The index-to-vsync
relation is assumed to be 1:1 **[guess]**. It is consistent with the TOC reads that precede each
fade-in by 5 to 7 vsyncs (screens B-F).

Classification: black = mean < 2; static = frame diff < 0.05; moving = otherwise.

| Screen | Frames | Length | Content / brightness (mean RGB) | Fade-in | Static | Fade-out | Black after |
|---|---|---|---|---|---|---|---|
| (power-on) | 0-51 | 52 | black | - | - | - | - |
| A (memory card, 4b) | 52-168 | 117 | "LOAD SYSTEM DATA" screen, not a copyright screen; mean 121.7 static at 83-111; flicker 112-127 | 52-82 (31) | 83-111 (29) | 128-168 (41) | 169-182 (14 black) |
| B | 183-267 | 85 | dim screen, flat mean 22.4 | 183-210 (28) | 211-240 (30) | 241-267 (27) | 268-275 (8) |
| C | 276-358 | 83 | dim screen, flat mean 16.2 | 276-302 (27) | 303-332 (30) | 333-358 (26) | 359-365 (7) |
| D | 366-515 | 150 | mean 98.0 | 366-395 (30) | 396-485 (90) | 486-515 (30) | 516-518 (3) |
| E | 519-668 | 150 | mean 122.9 | 519-548 (30) | 549-638 (90) | 639-668 (30) | 669-671 (3) |
| F | 672-820 | 149 | mean 117.8 | 672-701 (30) | 702-791 (90) | 792-820 (29) | 821-991 (171 black) |
| Opening movie | 992 on | - | `00_OP.PSS`; first `sceCdStRead` right after the vsync-679 reads | - | - | - | - |

Notes:

- The mean-RGB brightness ramps in the table are a summary only. The fade is a per-field GS MODULATE
  with a 31-level step sequence, not a single linear brightness ramp (section 4a) **[fact]**.
- Screens D, E and F each last 150 frames (2.5 s). Screen F is followed by a 171-frame black gap
  (2.85 s) before the movie.
- Each of B-F loads a pair of TIM2 pictures at the vsync given below, consistent with a
  320-pixel left and right half of a 640x448 screen. Placement is **not** verified (see section 7).
- Screen A (52-168) is the memory-card screen of section 4b, not a copyright screen. Its atlas
  source is **[open]**. The reads at vsync 4-17 and 30-32 (table below), raw TOC 2872 and 2943
  (both start with `IECS`), compressed 2869 and 2870, and the 3101-3139 block, were candidates; superseded by section 4b.7.

---

## 6. TOC entries read in the boot window (vsync <= 700)

Source: trace run with `PS2X_TRACE_FILES=1`. One FILETRACE line per `sceCdRead`:
`FILETRACE sceCdRead lbn=<pseudo> sectors=<n> bytes=<n> dst=<addr> ra=<addr> pc=<addr>
vsync=<tick> ok=<0|1> backing=<file key> args=<regs>`.

- `ra` is the return address of the caller of `sceCdRead`. `0x14A164` is a caller in the sync-load
  path (name not identified **[open]**). `0x1A0A44` is in the boot routine around `0x1A0890`,
  next to the code that loads `\BUILD.TOC;1` (string `0x3D4F78`, call at `0x1A0974`) and
  `\BUILD.DAT;1` (string `0x3D4F88`, at `0x1A0A04`).
- `vsync` is the scheduler's VSync tick (`runtime->eeScheduler().currentVSyncTick()`).
- The TOC index is the candidate whose `lbn` equals `trace_lbn - 0x10009D` (1048733; the tables below were generated with an older constant, check before reuse). `none:` rows start
  mid-entry.

Summary of the boot-window reads (full table with 107 rows in the appendix, generated):

| TOC index | Packed/unpacked | First vsync | Use |
|---|---|---|---|
| TOC (BUILD.TOC) | 319,488 bytes read | 4 | BUILD.TOC is validated at boot |
| 3026 | 6,144 read | 4 | small read at `0x6533C0` |
| 2872, 2943 | raw (stored) | 8-17 | start `IECS`; purpose **[open]** |
| 2869 | 2,049 / 7,128 | 17 | compressed, not decoded |
| 2870 | 202,384 / 1,892,352 | 17 | compressed, not decoded |
| 3101-3139 | 2-24 KB reads | 30-32 | block of compressed entries, not decoded |
| 0 | 7,316 / 27,806 | 62 | **not TIM2**; start `00 00 01 00 01 00 00 00` (purpose **[open]**) |
| 1, 2 | 5,999 / 144,448; 5,719 / 144,448 | 189 | TIM2 320x448 PSMT8; entry 1 CLUT all zero |
| 3, 4 | 6,604 / 144,448; 6,009 / 144,448 | 281 | TIM2 320x448 PSMT8 (CLUT not checked) |
| 5, 6 | 70,249 / 144,448 and 54,261 / 144,448 | 373 | TIM2 320x448 PSMT8 |
| 7, 8 | 72,782 / 144,448 and 65,138 / 144,448 | 526 | TIM2 320x448 PSMT8 |
| 9, 10 | 58,168 / 144,448 and 61,076 / 144,448 | 679 | TIM2 320x448 PSMT8 |
| 19074, 19075, 19067-19069, 19072, 19073 | 2-300 KB reads | 32-42 | compressed, not decoded |
| 19382-19385 | 2-4 KB reads | 7-8 | compressed, not decoded |

Full read table (generated, 107 rows):

| TOC index (first candidate) | rel LBN | sectors read (bytes) | reads | vsync first..last | ra (reader) | dst |
|---|---|---|---|---|---|---|
| TOC | 1048576 | 319488 | 1 | 4..4 | 0x1a0a44 | 0x604580 |
| 3026 | 188025 | 6144 | 1 | 4..4 | 0x14a164 | 0x6533c0 |
| 19385 | 864108 | 2048 | 1 | 7..7 | 0x14a164 | 0x50a500 |
| 19382 | 864103 | 4096 | 1 | 7..7 | 0x14a164 | 0x587500 |
| 19383 | 864105 | 2048 | 1 | 7..7 | 0x14a164 | 0x50a500 |
| 19384 | 864106 | 4096 | 1 | 8..8 | 0x14a164 | 0x587500 |
| 2872 | 183003 | 4096 | 1 | 8..8 | 0x14a164 | 0x6d4bc0 |
| 2943 | 183075 | 65536 | 1 | 11..11 | 0x14a164 | 0x6d4bc0 |
| none:1231840 | 183107 | 65536 | 1 | 17..17 | 0x14a164 | 0x6d4bc0 |
| 2870 | 182779 | 202752 | 1 | 17..17 | 0x14a164 | 0x50a500 |
| 2869 | 182777 | 4096 | 1 | 17..17 | 0x14a164 | 0x587500 |
| 3101 | 728004 | 24576 | 1 | 30..30 | 0x14a164 | 0x50a500 |
| 3126 | 728040 | 2048 | 1 | 30..30 | 0x14a164 | 0x587500 |
| 3102 | 728016 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3103 | 728017 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3104 | 728018 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3125 | 728039 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3105 | 728019 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3106 | 728020 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3107 | 728021 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3108 | 728022 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3109 | 728023 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3112 | 728026 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3110 | 728024 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3111 | 728025 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3113 | 728027 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3114 | 728028 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3115 | 728029 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3116 | 728030 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3117 | 728031 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3118 | 728032 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3119 | 728033 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3120 | 728034 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3121 | 728035 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3122 | 728036 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3123 | 728037 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3124 | 728038 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3127 | 728041 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3128 | 728042 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3129 | 728043 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3130 | 728044 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3131 | 728045 | 2048 | 1 | 32..32 | 0x14a164 | 0xcc4300 |
| 3132 | 728046 | 2048 | 1 | 32..32 | 0x14a164 | 0xcc4b00 |
| 3133 | 728047 | 2048 | 1 | 32..32 | 0x14a164 | 0xcc5300 |
| 3135 | 728049 | 16384 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3136 | 728057 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3134 | 728048 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3137 | 728058 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 3138 | 728059 | 2048 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 3139 | 728060 | 2048 | 1 | 32..32 | 0x14a164 | 0x587500 |
| none:1231872 | 183139 | 65536 | 1 | 32..32 | 0x14a164 | 0x6d4bc0 |
| 19074 | 860581 | 4096 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 19075 | 860583 | 208896 | 1 | 32..32 | 0x14a164 | 0x587500 |
| 19072 | 860576 | 8192 | 1 | 32..32 | 0x14a164 | 0x50a500 |
| 19067 | 860288 | 6144 | 1 | 39..39 | 0x14a164 | 0x587500 |
| 19069 | 860441 | 182272 | 1 | 39..39 | 0x14a164 | 0x50a500 |
| 19068 | 860291 | 307200 | 1 | 39..39 | 0x14a164 | 0x587500 |
| 19073 | 860580 | 2048 | 1 | 42..42 | 0x14a164 | 0x50a500 |
| 19297 | 861675 | 610304 | 1 | 48..48 | 0x14a164 | 0x141fb00 |
| 19301 | 862534 | 81920 | 1 | 48..48 | 0x14a164 | 0x587500 |
| 19302 | 862574 | 4096 | 1 | 48..48 | 0x14a164 | 0x50a500 |
| 19303 | 862576 | 4096 | 1 | 49..49 | 0x14a164 | 0x587500 |
| 19304 | 862578 | 4096 | 1 | 49..49 | 0x14a164 | 0x50a500 |
| 19305 | 862580 | 4096 | 1 | 49..49 | 0x14a164 | 0x587500 |
| 19739 | 872151 | 4096 | 1 | 50..50 | 0x14a164 | 0x50a500 |
| 19306 | 862582 | 2048 | 1 | 50..50 | 0x14a164 | 0x587500 |
| 19307 | 862583 | 4096 | 1 | 50..50 | 0x14a164 | 0x50a500 |
| 19580 | 867986 | 8192 | 1 | 50..50 | 0x14a164 | 0x587500 |
| 19614 | 868371 | 2048 | 1 | 50..50 | 0x14a164 | 0x50a500 |
| 19425 | 864522 | 6144 | 1 | 50..50 | 0x14a164 | 0x587500 |
| 19426 | 864525 | 10240 | 1 | 51..51 | 0x14a164 | 0x50a500 |
| 19484 | 867246 | 6144 | 1 | 51..51 | 0x14a164 | 0x587500 |
| 19435 | 864555 | 16384 | 1 | 51..51 | 0x14a164 | 0x50a500 |
| 19429 | 864533 | 16384 | 1 | 52..52 | 0x14a164 | 0x587500 |
| 19430 | 864541 | 2048 | 1 | 52..52 | 0x14a164 | 0x50a500 |
| 19431 | 864542 | 10240 | 1 | 52..52 | 0x14a164 | 0x587500 |
| 19432 | 864547 | 2048 | 1 | 52..52 | 0x14a164 | 0x50a500 |
| 19433 | 864548 | 10240 | 1 | 53..53 | 0x14a164 | 0x587500 |
| 19434 | 864553 | 4096 | 1 | 53..53 | 0x14a164 | 0x50a500 |
| 19513 | 867403 | 79872 | 1 | 53..53 | 0x14a164 | 0x587500 |
| 19654 | 869712 | 14336 | 1 | 53..53 | 0x14a164 | 0x50a500 |
| 19655 | 869719 | 10240 | 1 | 55..55 | 0x14a164 | 0x587500 |
| 19656 | 869724 | 67584 | 1 | 56..56 | 0x14a164 | 0x50a500 |
| 19657 | 869757 | 14336 | 1 | 56..56 | 0x14a164 | 0x587500 |
| 19658 | 869764 | 4096 | 1 | 58..58 | 0x14a164 | 0x50a500 |
| 19659 | 869766 | 4096 | 1 | 58..58 | 0x14a164 | 0x587500 |
| 19660 | 869768 | 116736 | 1 | 58..58 | 0x14a164 | 0x50a500 |
| 19661 | 869825 | 26624 | 1 | 58..58 | 0x14a164 | 0x587500 |
| 19662 | 869838 | 69632 | 1 | 60..60 | 0x14a164 | 0x50a500 |
| 19663 | 869872 | 14336 | 1 | 60..60 | 0x14a164 | 0x587500 |
| 19669 | 869901 | 14336 | 1 | 61..61 | 0x14a164 | 0x50a500 |
| 19735 | 872141 | 2048 | 1 | 62..62 | 0x14a164 | 0x587500 |
| none:1231904 | 183171 | 65536 | 1 | 62..62 | 0x14a164 | 0x6d4bc0 |
| 0 | 0 | 8192 | 1 | 62..62 | 0x14a164 | 0x50a500 |
| none:1231936 | 183203 | 65536 | 1 | 66..66 | 0x14a164 | 0x6d4bc0 |
| none:1231968 | 183235 | 65536 | 1 | 71..71 | 0x14a164 | 0x6d4bc0 |
| none:1232000 | 183267 | 65536 | 1 | 76..76 | 0x14a164 | 0x6d4bc0 |
| 1 | 4 | 6144 | 1 | 189..189 | 0x14a164 | 0x587500 |
| 2 | 7 | 6144 | 1 | 189..189 | 0x14a164 | 0x50a500 |
| 3 | 10 | 8192 | 1 | 281..281 | 0x14a164 | 0x587500 |
| 4 | 14 | 6144 | 1 | 281..281 | 0x14a164 | 0x50a500 |
| 5 | 17 | 71680 | 1 | 373..373 | 0x14a164 | 0x587500 |
| 6 | 52 | 55296 | 1 | 373..373 | 0x14a164 | 0x50a500 |
| 7 | 79 | 73728 | 1 | 526..526 | 0x14a164 | 0x587500 |
| 8 | 115 | 65536 | 1 | 526..526 | 0x14a164 | 0x50a500 |
| 9 | 147 | 59392 | 1 | 679..679 | 0x14a164 | 0x587500 |
| 10 | 176 | 61440 | 1 | 679..679 | 0x14a164 | 0x50a500 |

---

## 7. Verification: composed boot screens vs frame dumps **[fact]**

Tool: `native/tools/compose_boot.py` (TOC pictures via `kaido_extract.py`, placed at x=0 and x=320,
fade by the per-field MODULATE of section 4a). Command:
`python -I native/tools/compose_boot.py --game game --frames build/native_ref/frames_boot --table --all`

Measured on **every frame 0-991** (not sampled). PSNR over 640x448x3 samples; 99 = bit exact.

| Screen | Frames | min PSNR | mean PSNR | Worst frames |
|---|---|---|---|---|
| black (0-51, 169-182, 824-991 gaps) | 0-991 | 37.25 | 94.10 | 991 (37.2), 990, 989, 988 (39.7) |
| A (memory card, 4b; not modelled) | 52-168 | 5.97 | 10.13 | all frames fail (expected: not a copyright screen) |
| B | 180-271 | 62.97 | 77.57 | 183 (63.0) |
| C | 272-364 | 47.16 | 77.83 | 362, 363 (47.2) |
| D | 365-517 | 37.23 | 83.29 | 365, 517 (37.2) |
| E | 518-670 | 38.83 | 82.72 | 518, 670 (38.8) |
| F | 671-823 | 37.83 | 83.31 | 671, 822 (37.8) |

Result: frames 0-51, 169-991 and B-F pass 35 dB (all >= 37.2). Screen A (memory-card screen, 4b)
fails on all 117 frames because `compose_boot.py` does not model it; the rebuild is in `compose_load.py` (section 4b, 56-70 dB).

### 7a. Copyright milestone result (native boot scene, 2026-12-03) **[fact]**

Native output of `kaido_native` (the `BootScene`) is pixel-identical to `compose_boot.py` on every
frame; the PSNR below is therefore the model's PSNR against the oracle. Static frames are bit-exact
(99 dB). Live run at 60 fps: see DESIGN.md section 11 (measured numbers there).

| Screen | Frames (window) | Frames scored | Min PSNR (dB) | Mean PSNR (dB) |
|---|---|---|---|---|
| B (Genki logo) | 180-271 | 92 | 62.97 | 77.57 |
| C (Genki Racing Project logo) | 272-364 | 93 | 47.16 | 77.83 |
| D (Japanese legal notice) | 365-517 | 153 | 37.23 | 83.29 |
| E (English trademark notice 1) | 518-670 | 153 | 38.83 | 82.72 |
| F (English trademark notice 2) | 671-823 | 153 | 37.83 | 83.31 |

Acceptance: every frame of B-F is at or above 37.2 dB, the 35 dB bar of DESIGN.md section 7. The
lowest frames are fade transitions (183 for B; 362-363 for C; 365, 517 for D; 518, 670 for E; 671,
822 for F), where the near-black +-1..2 residue of section 4a sits.

Commands (run from the repository root; the oracle dumps are in `build/native_ref/frames_boot`:
`frame_00000.ppm` to `frame_05999.ppm`, plus 114 `ring_*.ppm` files that are not used here):

```
build/native/Release/kaido_native.exe --game game --fixed-step --frames 992 --capture-dir <out_dir>
python -I native/tools/compare_native.py --native <out_dir> --oracle build/native_ref/frames_boot --from 0 --to 991 --csv <out_dir>/compare.csv
python -I native/tools/compose_boot.py --game game --frames build/native_ref/frames_boot --table --all
```

`--fixed-step` renders one logic tick per frame with no vsync wait, so frame N of the capture is
tick N and is compared with oracle frame N (offset 0).
Frames 988-991 are not zero in the oracle (mean 1.3-1.9, not any TIM2 pair: the opening movie or a
fade not yet identified **[open]**); the zero prediction scores 37-40 dB there.

Earlier "fade PSNR 34-40" numbers in this file are superseded by the table above.

Note on frames 271-275 and 359-365: these are inside the next screen's fade (or the previous
screen's tail), not black. Against the composed model they score 64-72 dB; against a black
prediction they score low, which is the wrong comparison. The residue on frames 271, 273 and 359
(about 1,500-36,000 px at level 1-2) is the near-zero noise of section 4a.

## 8. Opening movie (`MOV\MV0\00_OP.PSS`) **[fact unless marked]**

Measured on the oracle frame dumps (`build/native_ref/frames_movie/`, GL backend) and on the disc
file. Timeline and C++ recipe: `native/docs/scenes/opening_movie.md`. Prototype:
`native/tools/compose_movie.py`. FFmpeg: `native/tools/fetch_ffmpeg.ps1`.

### 8.1 Movie files, `game\MOV\` **[fact]** (sizes in bytes; 71 files)

| Group | Files | Total | Files and sizes |
|---|---|---|---|
| `MV0` | 22 | 970,096,728 | `00_OP` 129,712,132 (opening); `01_TITLE` 37,584,900; `02_CNQOP` 154,664,964; `03_CRS01`-`03_CRS11` 46,481,412 each; `04_CLA01`-`04_CLA08` 17,104,900 each |
| `MV1` | 19 | 1,412,972,620 | `05_IM01` 66,977,796; `05_IM02` 67,026,948; `05_IM03` 99,024,900; `06_BOS01`-`06_BOS11` 44.2-76.6 MB (BOS01 76,644,356; BOS02 52,461,572; BOS03 57,278,468; BOS04 60,227,588; BOS05 44,204,036; BOS06 58,048,516; BOS07 75,235,332; BOS08 72,597,508; BOS09 53,837,828; BOS10 61,554,692; BOS11 75,579,396); `07_BED01` 39,272,452; `07_BED02` 62,128,132; `07_BED03` 39,272,452; `08_STF01` 213,237,764; `08_STF02` 138,362,884 |
| `MV2` | 30 | 422,707,320 | all 14,090,244 each: `AKAG`, `ASOO`, `HAKO`, `HAPP`, `HARU`, `HIRO`, `HOKK`, `IROH`, `KIRI`, `KUSA`, `MYOU`, `OHNI`, `OHRU`, `ROKK`, `TOUK`, `URAR`, `USUI`, `YOKO`, `ZAOO` with `_D` or `_N` suffix (288x400, 30 fps, mux 500,000 B/s; no BD audio in the first 128 KiB) |

Boot-time `sceCdSearchFile` results (`[sceCdSearchFile:ok]`) give the start LBN of each file, for
example `00_OP` lsn 0x1D55EA, size 0x7BB4004.

### 8.2 PSS container (`00_OP.PSS`) **[fact]**

- MPEG-2 program stream. Packs start at multiples of 0x4000 (7,917 packs; file size
  7,917 x 16,384 + 4 = 129,712,132). The last 8 bytes are `FF FF FF FF 00 00 01 B9`.
- Pack header `00 00 01 BA`, program_mux_rate 23,840 (x 50 = 1,192,000 B/s). System header once.
- Video: stream `E0`, 26,524 PES packets, 108,041,143 bytes of elementary stream. PTS on 3,238
  packets (one per picture).
- Audio: private stream 1 (`BD`), 5,143 PES packets, PTS on every packet, 4-byte sub-header
  `FF A0 00 00` at the start of each payload (section 8.3).
- Padding: `BE` packets. No other stream ids. The system header lists only the video stream.
- `ffprobe` reports only the video stream. The audio needs our own demux (`compose_movie.py`,
  `iter_pes`).

### 8.3 Audio **[fact unless marked]**

Audio payloads with the 4-byte sub-header removed, concatenated, form an `SShd` / `SSbd` container:

| Offset | Value | Meaning |
|---|---|---|
| 0x00 | `SShd` | magic |
| 0x08 | 1 | codec: 16-bit PCM, little-endian (see the check below) |
| 0x0C | 48,000 | sample rate |
| 0x10 | 2 | channels |
| 0x14 | 0x200 | interleave: 512 bytes per channel per block |
| 0x20 | `SSbd` | body magic |
| 0x24 | 20,928,512 | body size; body starts at 0x28 |

- Body: 1024-byte blocks `[512 bytes ch0][512 bytes ch1]`, 20,438 blocks, 5,232,128 samples per
  channel = 109.0 s.
- **Layout check (measured):** mean jump across block edges divided by the mean jump elsewhere is
  0.98 for the 512-byte interleave, 17.5 for 256 and 18.9 for 1024. The 512-byte layout is correct.
- Channel order: ch0 = L **[guess]** (the data does not show it).
- Codec 1 is read as int16 LE. The waveform is smooth (mean |sample difference| 347 in the first 10
  s, RMS 5,923); PS-ADPCM would look different. Codec 0x10 (PS-ADPCM) is not used by KAIDO.
- Not GT3's format: GT3 used PS-ADPCM at 44.1 kHz with interleave 0x400.

### 8.4 Video **[fact unless marked]**

- Sequence header: 640 x 448; frame_rate_code 4 (30000/1001 = 29.97 fps); progressive sequence,
  Main@Main, 4:2:0. FFmpeg (`mpeg2video`, pinned LGPL n8.1.4) decodes all 3,238 pictures as
  yuv420p, `tv` range, BT.601 (`smpte170m`).
- The 448-row picture is progressive. The seam at rows 223/224 seen earlier is picture content, not a
  field or half-frame boundary. An earlier note saying "two stacked 224-row halves" is wrong.
- First picture PTS 0.042044 s (90 kHz: 3784). Last picture 108.04 s.
- Pictures 0-15 are black or nearly black (picture means 0.0-1.1 on 0-14 even indices), so the
  movie fades in from black.

### 8.5 Presentation: picture to vsync **[fact]**

Measured on every movie vsync from 992 to 7356 (6,365 frames, search over picture indices, oracle
frame vs predicted picture):

- `k = (f - 960) // 2` (integer). Picture `k` is shown from vsync `960 + 2k`. Every frame 992-7356
  matches this index; no drift, no skipped or repeated picture.
- **Even** vsync: the output is picture `k`.
- **Odd** vsync: output row `y` comes from picture `k` if `y` is even and from picture `k + 1` if `y`
  is odd (a row weave of two consecutive pictures). On odd frames, picture `k` alone gives 34 dB,
  a 50/50 blend of `k` and `k + 1` gives 37 dB, the row weave gives 45 dB (four samples: 3601, 3603,
  3605, 3619). The mechanism (field presentation at 60 Hz) is **[guess]**, not traced.
- Start: frame 960 = picture 0 (black). Content visible from 972 (picture 6).
- End: frame 7357 is a half-brightness transition; black from vsync 7358. Pictures 3199-3237 are not shown (see section 8.6).

### 8.6 Movie end and next screen **[fact unless marked]**

- Stream reads of `00_OP`: first at vsync 834, the last sector at vsync 7366 (FILETRACE
  `sceCdStRead`; the file's last sector is lbn 0x1E4D53).
- Frame 7357 is half brightness (mean 88, vs 176 before); black from vsync 7358 onwards. The cut happens before the file read ends (7366), so the
  remaining pictures are dropped by the game or by the stub, not by the stream end. **[open]** cause.
- The next stream read is `01_TITLE` (lbn 0x1E4D54) from vsync 7448.
- `01_TITLE` shows content from vsync ~7578 (picture 2 matches oracle frame 7578 at a few pixels
  of error, mean 0.6 luma then rising). **[guess]** it runs at the same 2-vsync cadence, from about
  vsync 7574.
- Skip by button: no input path in `MPEG.cpp`. Not tested.

### 8.7 Colour conversion **[fact]**

Compared with a fixed kernel on oracle frame 1000:

| Conversion | PSNR (dB) |
|---|---|
| FFmpeg `rgb24` (bilinear chroma, BT.601 limited) | 53.9 |
| numpy BT.601 limited, nearest chroma | 46.7 |
| numpy BT.709 limited, nearest chroma | 46.5 |
| numpy BT.601 full range, nearest chroma | 24.0 |

So: limited range, BT.601 matrix (the BT.709 variant is close), bilinear chroma upsampling (about
7 dB from nearest). No dither was found. Per-channel cross-matrix terms add about 1 dB, so the output
is effectively the identity across channels.

### 8.8 Spatial kernel **[fact; mechanism open]**

A 4x4 linear kernel on RGB (taps dy = -1..2, dx = -1..2) plus bias fits all movie frames. The dominant
taps are dx = +1 (one-pixel horizontal offset) and three rows, weights 0.39 / 0.43 / 0.19, with small
negative lobes. Kernel and bias are in `compose_movie.py` (KERNEL, KERNEL_BIAS). The mechanism is not
identified (GS filter, offset sampling, or the game's own resample). Per-frame fits give 40-55 dB,
so the kernel is not the limit at 35 dB.

### 8.9 PSNR of the prototype against the oracle **[fact]**

`python -I native/tools/compose_movie.py --ffmpeg <ffmpeg.exe> --table`
(interior 10 px margin, RGB, all frames 960-7439; frames 7357+ compared with black):

| Frames | n | min (dB) | mean (dB) | below 35 dB |
|---|---|---|---|---|
| Movie, 960-7356 | 6,397 | 36.59 (frame 2960) | 45.86 | 0 |
| Frame 7357 (half-brightness transition, mean 88 vs 176 before and 0 after) | 1 | 4.54 | - | 1 |
| Black, 7358-7439 | 82 | (all match black) | | 0 |

Per 600-frame block (min / mean, dB): 960-1559 42.0/48.7; 1560-2159 37.5/43.1; 2160-2759 37.4/44.3;
2760-3359 36.6/45.9; 3360-3959 40.4/44.9; 3960-4559 41.3/45.1; 4560-5159 41.0/46.2; 5160-5759 40.2/46.2;
5760-6359 43.7/47.0; 6360-6959 47.4/51.5.

Command: `python -I native/tools/compose_movie.py --ffmpeg <ffmpeg.exe> --table` (about 5 minutes).
Frame 7357 is the one frame the rule does not reproduce: the oracle shows a half-brightness
transition there, which this model does not generate.

### 8.10 What the recomp does with the movie **[fact]**

- `MPEG.cpp` decodes the video with FFmpeg (`mpeg2video`) and hands audio PES payloads, with the
  sub-header, to the game through two stream callbacks (`kMpegStrPCM` and `kMpegStrADPCM`). The game's
  own IOP/SPU code plays the audio. The native port has to decode it itself (section 8.3).
- The movie bytes come from `sceCdStRead` (`PS2Recomp/ps2xRuntime/src/lib/Kernel/Stubs/CD.cpp`).
- The recomp's FFmpeg is the LGPL shared prebuilt from `PS2Recomp/ps2xRuntime/CMakeLists.txt`.
  The system `ffmpeg` on PATH is a GPL full build and is not used for the native port.

### 8.11 Open **[open]**

1. Why the oracle stops at picture 3198 (vsync 7357-7358), and what frame 7357 is.
2. The spatial kernel mechanism.
3. Shader CSC vs swscale (not measured; the reference uses swscale).
4. Button skip (not traced).
5. Channel order of the audio.
6. The next screen after `01_TITLE`. **[resolved]** The title is followed by a restart of `00_OP` (see 8.12).

### 8.12 Title screen (`01_TITLE.PSS`), pointer

Full analysis, timeline and PSNR table: `native/docs/scenes/title.md`; reference `native/tools/compose_title.py`.
Summary: title picture `k` at vsync 7574 + 2k (odd rows one vsync behind), logo overlay fades in 7658-7810,
the title is cut at 9328 and `00_OP` restarts at vsync 9552 (picture 0 slot), so the attract loop is 00_OP -> title -> 00_OP.

---

## 8b. Save data (read-only) **[fact unless marked]**

Scope: the host memory card the runner uses and the part of it the HOME screen displays. Nothing is written by the oracle
in the boot -> title -> select -> CONQUEST -> CONTINUE -> HOME path (file mtimes unchanged, SHA-256 identical before/after,
see `scenes/home.md` 8.1). No game or save bytes are stored in the repo; values below are examples in prose only.

**Files** (`game/mc0/` = runtime `mc0:` root; each save is a folder with the same name as its data file):

| folder / file | size | role |
|---|---|---|
| `BISLPM-66022-SYS.00/BISLPM-66022-SYS.00` | 138,808 | system / conquest save: the only file loaded in the oracle path (`*(0x4FFA58)` struct `sys`) |
| `BISLPM-66022-RCQ.00/BISLPM-66022-RCQ.00`, `...-RTA.00/...-RTA.00` | 71,664 each | RCQ = replays of CONQUEST MODE, see `scenes/replay.md`; RTA = replays of a time attack **[guess]**; not read in the whole boot -> HOME run |
| each folder: `icon.sys` (964), `icon.00` (27,806) | | standard PS2 save icon pair, not read by the game in this path |

**File layout** (SYS.00): 16-byte header, then the payload; file size = 16 + payload size.

| offset | type | meaning |
|---|---|---|
| 0x00 | u32 | size of the preview part at the start of the payload: 0 (SYS), 0xFB0 (RCQ/RTA) **[fact]** |
| 0x04 | u32 | CRC-16/CCITT (poly 0x1021, start 0xFFFF, high bit first) of the preview part; 0xFFFF when it is empty **[fact, all three files]** |
| 0x08 | u32 | payload size = 0x21E28 (138,792) for SYS (0x117E0 = 71,648 for RCQ/RTA) **[fact: equals file size - 16 in all three]** |
| 0x0C | u32 | the same CRC over the whole payload **[fact, all three files]** |
| 0x10.. | payload | copied verbatim to `sys` |

**Load path** (oracle, boot "LOAD SYSTEM DATA" screen, FACT by call trace of the sceMc* wrappers `0x125488` Open, `0x125838` Read,
`0x1255E8` Close and `0x143840` memcpy):
* vsync 82: `sceMcOpen("/BISLPM-66022-SYS.00/BISLPM-66022-SYS.00")` + `sceMcRead(16)` + close (header probe, buffer `0x14BC080`).
* vsync 93..98: open again, `sceMcRead(16)` (header, buffer `0x14BC0F0`), `sceMcRead(0x21E28)` into the staging buffer `0x14BC150`, close.
* vsync 120..136: the save manager (`FUN_0033D024`, state object offsets +0x494/+0x498/+0x49C = done/dest/remaining counters) copies the
  staging buffer to `sys = 0x00759320` with `memcpy(dst, src, 0x2000)` once per vsync (17 chunks, the last one 0x1E28 bytes). This is
  the progress of the LOAD SYSTEM DATA screen. Plain copy: after the load the 138,792 payload bytes equal the file bytes except
  the last 4 bytes (`sys+0x21E24`, the file holds a small value that is replaced at run time **[unknown meaning]**). No decompression,
  no byte swapping, no table lookup was observed. No checksum validation was found in the traced path **[not proven: the header word 0x0C
  may be checked inside code that was not decompiled]**. From then on `sys` is read in place by the game; no further memory-card reads
  occur through HOME (the 0x125BE8 GetInfo / 0x125AC8 Sync polls at vsync 64..131 are the card presence poll).
* `sys` address: `FUN_00313B20(n)` = `*(0x4FFA58 + 4n)`; for n = 0 the value is the constant `0x00759320` (a static buffer, not heap).

**Fields HOME shows** (offsets into `sys` = payload offset = file offset - 16; all little-endian; "example" = value in the reference save):

| sys offset | type | meaning | where used |
|---|---|---|---|
| +0x00 | u32 | 1 = a usable save exists (example 1); gates CONTINUE and bit 4 of the sub-menu mask | select screen `FUN_0023DD80` |
| +0x04 | u32 | unlock flag A (example 0); with +0xCD4 bit 2 selects the 8-icon HOME and shows ADVANCE NEW GAME | select ctor, HOME ctor |
| +0x08 | u32 | set by a button-sequence matcher on HOME-type screens (cue 5); 1 unlocks every number plate kind (example 0) | `FUN_00229A70`, `FUN_002454B0` |
| +0x0C | char[8+] | player name (example: the user's login, ASCII, 0-terminated); not drawn by HOME | **[guess]** |
| +0x17 | u8 | car nickname word 1: message id `0x650 + n` (n = 4 -> 4 kana) | HOME cmd 0x1D text, `FUN_00319FF0` |
| +0x18 | u8 | car nickname word 2: message id `0x688 + n` (n = 5 -> 4 kana) | HOME cmd 0x1D text, `FUN_00319FE0` |
| +0xC88 + 4k | u32[21] | per-category flag words (k = `FUN_0023B8D0`, example 5 -> word 0) tested for the marker sprite cmd 0x1C | HOME |
| +0xCD4 | u32 | flag word (example 7); bit 2 (value 4) with +0x04 selects the 8-icon HOME variant | HOME ctor, select ctor |
| +0xCD8 | u8 | weather kind (0..3); the header DOLL mark depends on +0xCE0, not on this | `FUN_00327900` |
| +0xCE0 | u8 | GARAGE DOLL in use, 4 = NONE; 4 hides the header DOLL mark, cmd 10 (example 0: shown); the next day / night advance takes its weather | `FUN_00227C50` |
| +0xD10 | s32 | day counter (example 140); header shows min(n, 999) as 3 digits, month = ((n-1)/28) % 12 + 1 (5), week = ((n-1)/7) & 3 + 1 (4), weekday = (n-1) % 7 | `FUN_00227C50` |
| +0xD14 | u8 | 0 = day, 1 = night (example 1): panel picture NIGHT/DAY (frame 0x12 + n), icon frames, BGM; CONTINUE goes to 0x0D if non-zero else 0x0C | header, select, `FUN_00239940` |
| +0xD18.. | s32[24] | day-counter history (starts 140, 1, 140, 140, 134 ...) **[unknown use]** | - |
| +0xD6C | u32 | FAN count (example 2391) | HOME cmd 0x1E, message 0x326 |
| +0xD70 | s32 | CP in units of 1,000 (example 963498 shown as "963,498,000 CP": the header formats `n % 1000`, `n / 1000 % 1000` ... through messages 0x322/0x323/0x324 and the literal ",000") | `FUN_00227C50` |
| +0xD0B8 | container | event queue walked by `FUN_00353110(sys+0xD0B8, type)`; types 9 and 10 return 0 for the reference save (no popup, no ticker) | HOME |
| +0xE40 | s16 | head index of the owned-car list (example 0) | HOME car panel |
| +0xD74 + 4i, +0xD76 + 4i | s16, s16 | list node i: next node, car record index | HOME car panel |
| +0xE48 + 0xD8 r | record[ ] | car records, 216 bytes each | HOME car panel |
| +0x387C | s32 | -1 = use the record at +0x3880 as the displayed car (example -1); otherwise follow the list index | HOME car panel |
| +0x3880 | record | "current" car record (216 B) | HOME car panel |

Car record (216 = 0xD8 bytes, only the fields HOME uses; `FUN_00222AF0` copies it as 27 u64): `+0x08` s16 = car model id
(example 247). The panel text comes from the model id: short name message id = `0x142 + id` ("RIV322"), full name message id = `0x16 + id`
("RIVAL CAR 322"), performance numbers from the car database `FUN_00185C10(id)` (+0x288.. floats: weight, power, rpm, torque, displacement, drive/turbo
flags at +0x2C5/+0x2F5/+0x2F6). So "322" on screen is part of the car's name string, not a stored value (`sys+0x64` also holds 322 but it is
not read by HOME **[unrelated: unknown]**). Other record fields (tuning, paint, damage) are not mapped.

HOME also reads the fixed table of the car database and the message tables 19074 / 19075 (TOC), not the save.

## 9. Open questions

1. Meaning of TOC header words 0x04, 0x08 and of record field `flag`.
2. Multi-chunk compressed entries (the chunk header is assumed to repeat).
3. NRV2E end-of-stream marker (5 unread bytes in TOC 1).
4. Screen A (memory-card screen, 4b): picture sources resolved (4b.7); still open: the draw list as game logic and 0.34 MB of atlas rows (tbp 10688).
5. Field interleave: how DISPFB/PMODE combine fbp 140/210 (result verified, mechanism not traced).
6. Fade residue: the per-field MODULATE is verified (4a). The +-1..2 residue near black remains
   unexplained; it limits D/E/F transitions to 37-41 dB, above the 35 dB bar.
7. Cause of the oracle cut at vsync 7357 (section 8.6) and the spatial kernel mechanism (8.8).
8. Frame timing: frame index = vsync is supported by the trace (draw contents match at the same index).
   The movie's picture cadence is a guess (8.5).
9. `sceCdStRead` (movie streaming, CD.cpp line ~878) is not covered by FILETRACE.

## 10. 3D model package (cars, rooms, wheels, props) **[fact unless marked]**

Added by the GARAGE study (native/docs/scenes/garage.md). Reference decoder: `native/tools/kaido_model.py`
(`python -I native/tools/kaido_model.py --toc N` or `--car <car db id>`). Loader code: FUN_001A26B0 (parse),
FUN_001A2C40 (mesh size walk), FUN_001A2D60.

### 10.1 Package container
```
+0x00 u32 count            (2 for car LOD / room packages, 3..5 for wheels / props with extra chunks)
+0x04 u32 offset[count]    chunk offsets from the package start; chunk 0 starts right after (0x20 or 0x30)
chunk 0 = geometry ("model chunk"), chunk 1 = texture bank, further chunks = extra texture banks (GUESS)
```
Example TOC 1405 (car shared package): count 2, offsets 0x20 / 0x15040, 90976 bytes. TOC 2857 (room, day):
count 2, offsets 0x20 / 0x8B20, 102240 bytes.

### 10.2 Model chunk (chunk 0)
```
+0x00 8 bytes  "0IVX00.1"        +0x10 16 bytes "LDMX00.1MRON00.1"   (tags, byte-reversed "XVI0" "XMDL" "NORM")
+0x20 u32 nrec  u32 nmesh  u32 ?  u32 slot_bytes        (slot_bytes: 0x10 room/LOD3, 0x100 body, 0xB0 LOD0 ...)
+0x30 slot table: slot_bytes bytes, then nrec*0x30 record bytes (nrec = 1 in every file seen)
then nmesh meshes back to back (FUN_001A2C40 gives the size of each)
```
Mesh (variable size, starts at `p`):
```
+0x00 u32 flags     bit 0x10 = has geometry (0x00 = empty mesh, size 0x50 only); 0x20/0x40 seen (GUESS: LOD / kind)
+0x04 u32 id/index  (GUESS: slot reference)
+0x5C u32 nsub      number of sub-parts            (only if flags & 0x10)
+0x60 f32[3] bbox min   +0x70 f32[3] bbox max      (all 40 non-empty meshes of TOC 1395 match the decoded vertices within 0.02)
+0x80 first sub-part ... then 0x30 trailing bytes
```
Sub-part at `q`:
```
+0x00 u32 flags     bit 0x10000 = extended header: u32 ex at +0xA0, data DD = q + ex + 0xB0
                    low bits seen: 0x11/0x12/0x13/0x14/0x50/0x51/0x410/0x450 (GUESS: material / program kind)
+0x04 ..0x9F        header (GS register values for the draw: GUESS, not decoded)
DD = q + 0xA0       (or the extended position)
DD+0x08 u32 n       DMA chain length - 1; chain = (n+1) qwords at DD, followed by 0x30 bytes
size = header + (n+1)*0x10 + 0x30
```
Worked example, TOC 2857 mesh 0 (sky dome): nmesh 1, flags 0x50, 1 sub-part (flags 0x100014), 2195 qwords,
38 batches, 1785 vertices, bbox (-10,-10,0.001)..(10,10,10.001).

### 10.3 Vertex data: VIF1 stream in the DMA chain
The chain is plain PS2 DMA (VIF1 path): each qword = DMA tag (QWC, ID) + 2 VIF words; payload follows.
VIF codes: `0x60|m<<4|vn<<2|vl` = UNPACK, addr = low 10 bits of the immediate, bit 15 = FLG (add TOPS).
A vertex batch (what the VU1 program consumes) is:
```
STCYCL CL=4 WL=1                          (4 qword vertex slots, stride 4 qwords)
UNPACK V4-32 x2 at addr 0,1               batch header: bbox min / max (xyz + w), w of qword0 low bits = count, |0x8000
UNPACK V3-32 at addr 2+4k                 position (float x,y,z)
UNPACK V2-16 / V4-16 at addr 3+4k         UV: s16 / 4096 (V4-16 = u,v + 2 extra values)
UNPACK V3-8  at addr 4+4k                 normal, s8 / 127  (room batches use V3-16 here: GUESS vertex colour / normal)
UNPACK S-8 / V4-8 at addr 5+4k            per-vertex flag byte(s): 255 = strip start (no kick), 254 = kicked vertex (see 10.5)
MSCAL / MSCNT                             run the VU1 program on the batch
```
Layouts seen in TOC 1395: `V4-32,V3-32,V4-16,V3-8,S-8`; `V4-32,V3-32,V4-8`; `V4-32,V3-32,V2-16,S-8`; the room
(TOC 2857) uses `V4-32,V3-32,V3-16` (35 batches) and the same plus `S-8` (2 batches).

### 10.4 Texture bank (chunk 1)
Rooms: a normal TIM2 file (see section 3), e.g. TOC 2857: 1 picture 256x256 PSMT8, 0x10430 bytes.
Cars: no TIM2 file header; a headerless sequence of TIM2 picture blocks:
```
+0x00 u32 total   +0x04 u32 clut_bytes  +0x08 u32 image_bytes  +0x0C u16 header_size (0x30)  +0x0E u16 clut_colours
+0x11 u8 mips  +0x12 u8 clut_type  +0x13 u8 image_type  +0x14 u16 w  u16 h  +0x18 u64 GS TEX0
image at +header_size, CLUT = last clut_bytes of the block, 256-colour CLUTs use the CSM1 swizzle (section 3)
```
Blocks with image_bytes = 0 (total 0x30) are TEX0-only references to a texture that lives in another block.
Example TOC 1395 (car 247 LOD, 763920 bytes, chunk 1 at 0x63980): 7 blocks: 512x512 PSMT8 (total 0x40480, the body
atlas), 2 reference-only blocks, 128x128 PSMT8, 256x256 PSMT8, 1 reference, 128x128 PSMT4.

### 10.5 Strip topology **[GUESS]**
Where an S-8 flag slot exists and contains 254, vertices with 254 kick a triangle (255 = first two vertices of a strip).
Batches with no flag slot are decoded as one strip (rendering of the body as a recognisable sedan is the check; the
real rule lives in the VU1 microcode, not yet disassembled). Skinned / animated parts: not decoded.

### 10.6 Additions from the VU1 replay (phase 2) **[fact]**
- Strip topology (supersedes the guess in 10.5): the microcode sets the GIF ADC bit of a vertex when it is the strip start, when the CLIP history of the last three
  vertices is non-zero, when the triangle is back facing, or when the strip flag of the vertex is set. The flag is the S-8 / V4-8 byte (bit 0) where the batch has one,
  and the least significant bit of the position Y float in the V3-32-only layout. A batch with `w = -1.0` in the min qword of its bbox header flips the winding.
- Vertex slot: qw TOP+2+4k position, +3 UV (two s16, `ITOF12` = /4096), +4 normal (three s8, `ITOF0` then x 1/127 in the lit programs), +5 flag or colour. S-8 UNPACK writes the byte to all four lanes.
- Disc batches equal the traced UNPACK data except for a constant offset the EE adds (car Y -0.1756, wheel part Z -0.0635) and wheels, which are re-oriented per frame.
- Reference tools: `native/tools/vu1_disasm.py`, `native/tools/match_vu.py` (objects / replay / proto).

### 10.7 Additions from the second trace (phase 3, V 9120..9121) **[fact]**
- All 399 distinct vertex batches of the GARAGE state are car or wheel data (TOC 2474/2475/2479 and duplicates 2180/2181/2185, 262..265, wheels 2576..2582/2780/2829). No batch
  of TOC 2857/2858 (mesh 0 = sky dome, 1785 vertices) is uploaded; the room premise of 10.3 (V3-16 layout) is unverified for GARAGE and TOC 19/20/21/35 are not 0IVX model packages.
- Wheel batches: class `transformed` batches are not affine images of the disc batch (fit error 0.02..0.04); the EE rewrites tyre vertices per car. Plain projection of the oracle's
  batch data with the vf01..04 of the XGKICK matches the GS vertices exactly except hub-axis vertices (x = y = 0).
- Another vertex layout accepted by `kaido_model.parse_model`: UV as `V4-16` (4,1) at addr%4 == 3 (first two s16 are the UV).
- Programs are labelled by (start PC, vi09) in garage.md 7.4.

## 10.8 Sub-part header and materials (2026-12-06)

Source: Ghidra (private copy `projects_material`) of the EE code + the fixed-oracle VU trace `trace_garage_gt1`. Reference decoder and checker: `native/tools/model_material.py`
(`--check build/native_ref/car3d/submat_car247.txt` reproduces **27 of 27** rows: vi09, qw54, qw56, qw53.w; `--check-trace` compares the A+D packets of the trace).
Code map: load fix-up `FUN_001A2D60`; mesh stage flags `FUN_001A26B0`; paint `FUN_0017C970` (called by `FUN_00178500`); constants reset `FUN_00178C60`; window fade `FUN_00181C00`
(case 0x16, car draw loop); draw `FUN_0019ABD0` (mesh) -> `FUN_0019A4B0` (visibility/stage) -> `FUN_00199F50` (GS packet) -> `FUN_00199700` (VU constants qw53..58 + GIF tags) +
`FUN_00199B50` (A+D list, texture).

### 10.8.1 Sub-part header (the 0xA0 bytes at `q`; the extended part, flag 0x10000, follows at `q+0xA0` and is the tyre rewrite flag array of audit 12.2)
| Offset | Type | Meaning | Values seen / use |
|---|---|---|---|
| +0x00 | u32 | flags | low 16 bits = VU program selector: `vi09 = ((flags') & 0xFFFF) | 0x800` where `flags'` = flags after the load fix-up (`if flags&0x400: flags &= ~5, elif flags&0x100: flags |= 1`; 0x11/0x12/0x13/0x1B/0x50/0x51/0x410/0x450 seen). 0x100000 or 0x4000000 (and not 0x2000000) = alpha stage, else opaque stage. 0x10000 = extended header. 0x80000000 is set by the loader (UV scale path) |
| +0x04 | u32 | slot mask | 1,2,4,8 = body paint A..D; 0x10 / 0x20 = lamp colour/state; 0x40 / 0x80 = window tint A/B; 0x100 = tint C (mesh 13); 0x200 = clear coat (mesh 0 sub 1); 0x400 = keep rgb, 0x800 = keep reflection, 0x1000 = keep alpha |
| +0x08 | u32 | run-time state (0 on disc) | bit 0 hidden, bits 1/2 = side restriction, 8 / 0x10 = second texture / state flags set by `FUN_00178500` |
| +0x0C | f32 | reflection strength = **qw53.w** (after paint) | 0, 0.3922, 0.3765, 0.6667 |
| +0x10 | f32[4] | **qw56** (ambient factor) | disc 0 / 0.2 / 1.0, but `FUN_00178C60` sets xyz = 1.0 for every sub-part of every mesh table before drawing (trace: qw56 = 1.0 everywhere); 0.5 only for the wheel part 2576/56, set by wheel code |
| +0x20 | f32[4] | **qw54** (material rgba) | disc default (1,1,1,1) or (0,0,0,1); paint overwrites rgb (unless mask 0x400), reflection (+0x0C, unless 0x800) and alpha (+0x2C, unless 0x1000) |
| +0x30 | f32[4] | qw55 | zeros (w = 16 for wheel rims, set by `FUN_00176BB0`) |
| +0x40 | u32 | draw flags | 0x800000 = TEX1.MMAG linear; 0x400000 clear -> CLD of the second TEX0; 0x8000000 = FRAME FBMSK alpha byte = 0xFF; the rest 0x40 |
| +0x44 | u8,u8,u16 | flags, **bank**, **block** | texture = block `block` of texture bank `bank`: bank 0 = shared package (2479), 1 = LOD0 package (2474), 2 = LOD1 (2475), n = LOD n-1. Block index into chunk 1 of that package (10.4); reference-only blocks (image_bytes 0) alias the pixels of another block |
| +0x48 | u64 | GIF PRIM | 0x2C untextured Gouraud + fog, 0x3C + TME, 0x6C + ABE (+TME 0x7C); the EE builds the GIF tags (prim<<47 | 0x3000400000008000, REGS 0x412) from it; reflection variant = prim | 0x250 (0x27C) |
| +0x50 | u64 | ALPHA_1 | 0x0A opaque (Cs), 0x44 normal blend, 0x48 additive; goes unchanged to ALPHA_1 (A+D 0x42); FOGCOL (0x3D) = scene fog (black for 0x48 / 0x42 variants) |
| +0x58 | u64 | CLAMP_1 template | low nibble WMS/WMT: 2 = REGION_CLAMP, 3 = REPEAT-region; MINU/MAXU/MINV/MAXV are filled from the texture block width/height (`FUN_00199B50`) |
| +0x60 | u64 | TEST_1 | 0x50000 (ZTE, ZGEQUAL), 0x51001 (ATE NEVER, AFAIL=FB_ONLY: the depth-only "shadow/silhouette" subs), 0x5080d / 0x5040d (alpha-key GREATER, AREF 0x80 / 0x40) |
| +0x70.. | | second texture record (same layout as +0x40..+0x5F) | used when the sub-part has the 0x80 draw state (flag 0x80 in ctx+0xD4) |

VU packet (`FUN_00199700`): qw53 = (vi09 | EE state bits, 0, 0, +0x0C), qw54 = +0x20, qw55 = +0x30, qw56 = +0x10, qw57 = (1,1), qw58 = (0.5,0.5) (reflection UV offset/scale), qw59..63 = GIF tags,
qw64 = A+D list of 9: FRAME(0x4C, scene frame reg), TEX1 (0x14: texture-entry word, MMAG from +0x40, K from the scene), TEX0 (6) x2 (the second with CLD), TEXA (0x3B = 0x8000000000),
TEST (0x47 = +0x60), CLAMP (8), ALPHA (0x42 = +0x50), FOGCOL (0x3D). TBP0 / CBP of TEX0 are **run-time VRAM allocations** (not on disc): only PSM / size / CLUT come from the block.
Checked on the trace: ALPHA_1 matches the header on 548 of 554 draw runs, PRIM on 528, vi09 on 512, TEST on 514 (see 10.8.5 for the exceptions; the others are runs whose A+D list belongs to a state-only run).

### 10.8.2 Material derivation (all rows of submat_car247.txt reproduced)
```
vi09  = (load_fixup(flags) & 0xFFFF) | 0x800                                  disc
qw56  = 1.0                                                                    FUN_00178C60 (all sub-parts)
qw54  = +0x20 (rgb), +0x2C (a)  -> paint(slot mask) -> window fade             see below
qw53w = +0x0C -> paint reflection
paint(mask): for the slot records of the car description (6 bytes: u16 hue*6 deg, u8 sat, u8 value, u8 reflection/255, u8 alpha/255; HSV->RGB, sat 0 = grey = value):
    rgb  <- record (unless +0x04 & 0x400)   reflection <- record.b4/255 (unless 0x800)   alpha <- record.b5/255 (unless 0x1000)
fade (FUN_00181C00 case 0x16, only on the mesh table being drawn in that call): mask 0x40: alpha = 1-(1-f)*0.3333333; mask 0x80: alpha = 1-(1-f)*0.1372549; f = 0 in the GARAGE
```
Paint values of the GARAGE car 247 (the only non-disc inputs): slot 0x1 = grey 220/255, refl 0, alpha 1 (matches car DB record 2870/247 @0x1AF4 = `00 00 00 DC`); slot 0x200 = 20/255, refl 100/255;
slots 0x40 / 0x80 / 0x100 = rgb 0, refl 170/255, alpha 1. Where the 0x200 / 0x40 / 0x80 / 0x100 records come from (car description at ctx+0x7C..+0xBA, not just DB bytes) is open.
Why LOD0 (2474) mesh 11 has alpha 0.6667 / 0.8627 and LOD1 (2475) mesh 11 alpha 1.0 while both have reflection 0.6667: the fade is written only into the table that `FUN_00181C00` draws in that
call (LOD0, upright); the LOD1 table drawn for the mirror pass keeps the paint alpha (1.0).
Run-time exception: the ground shadow quad 2479/0/0 is drawn with vi09 0x81B (disc 0x813: bit 0x8 added) and alpha 0.8 by shadow code that was not located (`RUNTIME` in the tool).

### 10.8.3 Texture rule
`(bank, block)` of +0x44: bank 0 = shared 2479, 1 = LOD0 2474, 2 = LOD1 2475; block = index in that package's chunk 1. Seen on the trace (TBP0, CBP are VRAM addresses of the oracle upload):
2474/2475 block 0 (512x512 PSMT8 body atlas) = TBP 14528 / CBP 13062 for mesh 0 subs 0,2,5, meshes 14, 15/0 in both LODs; LOD1 bank 2 block 0 is the same VRAM atlas (the loader copies LOD0's entry
when a LOD lacks a block, `FUN_0017AD80` end); 2474 block 4 (256x256 PSMT8) = TBP 13504 / CBP 13066 = glass mesh 8; shared bank block 2 (128x64 PSMT4) = TBP 13152 / CBP 13056 = mesh 7.
Untextured sub-parts (prim without TME, 0x2C / 0x6C) carry bank/block 0 and use no texture. Reference-only blocks (2474 blocks 1, 2, 5) alias the real block; not used by a traced draw.

### 10.8.4 Passes, stages, LOD
- Mesh flags (+0x00 of the mesh, set by `FUN_001A26B0`): 0x20 = has an opaque-stage sub-part, 0x40 = has an alpha-stage sub-part (rule of 10.8.1). 0x70 = both (mesh 0), 0x30 = opaque only (7, 8, 12, 14), 0x50 = alpha only (1, 2, 3, 11, 13).
  `FUN_0019ABD0` collects the sub-parts into two DMA lists (stage 0 opaque, stage 1 alpha, a draw-state byte ctx+0x91 can force one stage); the opaque list is flushed first, so inside one object
  all opaque sub-parts precede the alpha ones (matches audit 11.2 order).
- Per sub-part skip (`FUN_0019A4B0`): returns "not drawn" when (+0x08 & ~ctx mask) bit 0 is set, or the sub-part bbox (DD+0x10) fails the frustum test with the object matrix.
- Car draw loop `FUN_00181C00`: fixed slot order `DAT_003D42D0` = 8,9,10,11,19,12,13,14,15,16,17,18,20,21,22,7,3,4,5,6,23..27,0,1,2 (slots 0..7 = shared package 2479 table, 8..27 = table entry slot-8 of the LOD
  being drawn; entry n of a table is NOT mesh id n for n >= 11, e.g. mesh 11 is the entry the fade code addresses as slot 0x16). Optional slots are gated by option bits (slots 0xC, 0xD, 0xE: bits 4, 0x100, 0x200 of the layer flags; slot 9 by state bit 8).
- Observed passes of the GARAGE car 247 (trace, geometry-unique runs): **upright** = LOD0 2474 meshes 0 (subs 0..5), 7, 8, 11, 12, 13, 14, 15 + shared 2479 mesh 0 (shadow, own setup) and 6 (subs 0, 1) + wheels;
  **mirror (floor reflection)** = LOD1 2475 meshes 0 (subs 0..5), 11, 13, 14, 15 + the geometry-identical small parts 0/3, 7, 8, 15/1 (LOD0 and LOD1 hold identical batches for these; the audit reads them as LOD0) + shared 2479/6; **not in the mirror**: mesh 12 (interior) and the shadow.
  Package LOD choice is therefore per pass: the pass that has the lit reflection uses LOD1 for the big lit meshes, everything else LOD0.
- Meshes 1, 2, 3 (flags 0x100051 -> vi09 0x851, alpha stage, texture bank 1 block 3 = 128x128 PSMT8, 4 / 23 / 23 vertices: front plate and two side strips; bbox of mesh 1 = bbox of mesh 7): **no run with vi09 0x851 exists
  in the 1932 runs of the trace**, so the oracle never emits them. The draw loop reaches slots 9, 10, 11 in normal order; a sub-part is dropped by the +0x08 hidden bit or the frustum test (not proven which; GUESS: lamp-state parts, hidden while lamps are off).
- Mesh 7 (flags 0x50, vi09 0x850, 4 vertices, plane x = -2.056, texture bank 0 block 2 = 128x64 PSMT4, TBP 13152): **the oracle does emit it** in both the upright and the mirror pass (prim 0x3C, 4 vertices), but all four
  vertices carry the ADC bit (w = 0x8FF0): both triangles are back-facing (or clipped), so the GS rasterises nothing. A native draw that shows this quad has no oracle counterpart because the VU back-face test (audit 11.7) culls it.

### 10.8.5 Cause of the remaining native RGBA differences (63..86): vertex colour of batches without a V4-8 colour slot
Not a material problem. The trace shows that for lit/unlit-vertex-colour programs the VU reads the **colour lane qw TOP+5 of the batch**. When the batch has an `S-8` flag slot, the UNPACK broadcasts the flag byte to all
four lanes (observed lane values: 254 or 255 in all four lanes, 214 runs of vi09 0x811, 8 of 0x801, 360 of 0x850), and when the batch has no slot 5 at all (e.g. the 21-vertex last batch of mesh 8) the lane still holds the last
value written (255 in every traced case). Native used 0x80 for such batches. Effects, all in the failing rows: alpha lane `trunc(va*128/255*qw54.a)` = 128 (127 for flag 254), not 64 (2474/0 sub 4, 2475/0 sub 4, 2474/12: dRGBA 63); mesh 8 (vi09 0x850, lit x vcol): rgb about
twice as bright (163 vs 81: dRGBA 82..86). Fix: vcol = (flag, flag, flag, flag) for batches with an S-8 slot, 255 for batches with neither V4-8 nor S-8. No per-batch material exists: the header material is constant per sub-part (all runs of a sub-part agree).
Remaining header-vs-trace exceptions: mesh 8 TEST: disc 0x5080d (AREF 0x80), oracle 0x5040d (AREF 0x40), writer not found, use the oracle value; a few state-only runs report TEST of the neighbouring draw (not a sub-part property).
