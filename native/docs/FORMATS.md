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
  156 sectors long, so the next file starts at `0x10001D` (1,048,733).
- BUILD.DAT is registered at `0x10001D`. The game's LBNs (from BUILD.TOC) are therefore
  `trace_lbn = 0x10001D + toc_lbn`. The mapping was checked on 100 of 106 BUILD.DAT reads in the
  trace; the other reads start mid-entry.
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

Screen A (frames 52-168) is **not** reconstructed. Its draws use a PSMT4 atlas at tbp 10688-10752
with CLUTs at cbp 10656-10684 (one CLUT upload per draw group, many small sprites and tri-strips
with ALPHA 0x44 or other alpha, 238 draws at vsync 100). The trace covers vsync 62-168 only
(vsync 52-61 is not in the logged range). No TIM2 picture matched the static frame **[open]**.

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
| A | 52-168 | 117 | first screen; mean 121.7 static at 83-111; flicker 112-127 | 52-82 (31) | 83-111 (29) | 128-168 (41) | 169-182 (14 black) |
| B | 183-267 | 85 | dim screen, flat mean 22.4 | 183-210 (28) | 211-240 (30) | 241-267 (27) | 268-275 (8) |
| C | 276-358 | 83 | dim screen, flat mean 16.2 | 276-302 (27) | 303-332 (30) | 333-358 (26) | 359-365 (7) |
| D | 366-515 | 150 | mean 98.0 | 366-395 (30) | 396-485 (90) | 486-515 (30) | 516-518 (3) |
| E | 519-668 | 150 | mean 122.9 | 519-548 (30) | 549-638 (90) | 639-668 (30) | 669-671 (3) |
| F | 672-820 | 149 | mean 117.8 | 672-701 (30) | 702-791 (90) | 792-820 (29) | 821-991 (171 black) |
| Opening movie | 992 on | - | `00_OP.PSS`; first `sceCdStRead` right after the vsync-679 reads | - | - | - | - |

Notes:

- Fades are brightness ramps, measured as mean RGB. The mechanism (GS alpha, texture colour or
  a sprite alpha) **[open]**.
- Screens D, E and F each last 150 frames (2.5 s). Screen F is followed by a 171-frame black gap
  (2.85 s) before the movie.
- Each of B-F loads a pair of TIM2 pictures at the vsync given below, consistent with a
  320-pixel left and right half of a 640x448 screen. Placement is **not** verified (see section 7).
- The "first screen" (A) is not explained by a TIM2 read. Its data comes from the reads at vsync
  4-17 and 30-32 (table below): raw TOC 2872 and 2943 (both start with `IECS`), compressed 2869
  and 2870, and the 3101-3139 block. Which of these feeds screen A is **[open]**.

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
- The TOC index is the candidate whose `lbn` equals `trace_lbn - 0x10001D`. `none:` rows start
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
| A (not modelled) | 52-168 | 5.97 | 10.13 | all frames fail |
| B | 180-271 | 62.97 | 77.57 | 183 (63.0) |
| C | 272-364 | 47.16 | 77.83 | 362, 363 (47.2) |
| D | 365-517 | 37.23 | 83.29 | 365, 517 (37.2) |
| E | 518-670 | 38.83 | 82.72 | 518, 670 (38.8) |
| F | 671-823 | 37.83 | 83.31 | 671, 822 (37.8) |

Result: frames 0-51, 169-991 and B-F pass 35 dB (all >= 37.2). **Screen A fails on all 117 frames.**
Frames 988-991 are not zero in the oracle (mean 1.3-1.9, not any TIM2 pair: the opening movie or a
fade not yet identified **[open]**); the zero prediction scores 37-40 dB there.

Earlier "fade PSNR 34-40" numbers in this file are superseded by the table above.

Note on frames 271-275 and 359-365: these are inside the next screen's fade (or the previous
screen's tail), not black. Against the composed model they score 64-72 dB; against a black
prediction they score low, which is the wrong comparison. The residue on frames 271, 273 and 359
(about 1,500-36,000 px at level 1-2) is the near-zero noise of section 4a.

## 8. Next scene: opening movie **[partly fact]**

- The movie list is registered at boot with `sceCdSearchFile`: `\MOV\MV0\00_OP.PSS;1` ... The
  search results are logged as `[KAIDO-SEARCH]` (`out0` = start pseudo-LBN, for 00_OP `0x1D55EA`).
- The stream is read with `sceCdStRead` (the log shows 32-sector requests) starting at
  `lbn=0x1D55EA` and ending at `0x1E4D53`, which is 63,337 sectors = 129,712,132 bytes
  (matches the file size).
- The first stream read is issued after the last TOC read of screen F (vsync 679). The first
  moving frame is 992.
- How the game picks among `00_OP` / `01_TITLE` / `02_CNQOP` and the `03_CRS*` / `05..08` movies
  is **[open]**. The `MOV/MV2/*_D.PSS` and `*_N.PSS` pairs are probably per-character day and
  night clips (guess).
- PSS container: MPEG-2 program stream (pack header `00 00 01 BA`). Video and audio stream
  parsing, the decoder used by the game, and any per-packet headers are **[open]**.

---

## 9. Open questions

1. Meaning of TOC header words 0x04, 0x08 and of record field `flag`.
2. Multi-chunk compressed entries (the chunk header is assumed to repeat).
3. NRV2E end-of-stream marker (5 unread bytes in TOC 1).
4. Screen A: source pictures and draw recipe (PSMT4 atlas at tbp 10688-10752).
5. Field interleave: how DISPFB/PMODE combine fbp 140/210 (result verified, mechanism not traced).
6. Fade mechanism: per-frame CLUT rewrite is likely; not proven. The fade minimum PSNR below 35 dB.
7. Movie selection logic and PSS stream details.
8. Frame timing: frame index = vsync is supported by the trace (draw contents match at the same index) but the presentation rate was not measured directly.
9. `sceCdStRead` (movie streaming) is not covered by FILETRACE.
