# Oracle 3D trust audit (VIF1 / VU1 / GIF / GS)

Scope: how far the oracle (recompiled KAIDO3 + its own VIF1 / VU1 / GIF / GS emulation) can be trusted as ground truth
for 3D scenes (GARAGE screen 0x0A first, races later). Static code reading only; nothing was run or built.
Tags: **FACT** = read in code (file:line), **GUESS** = inference or hardware knowledge not verified here.
All paths are relative to `PS2Recomp/ps2xRuntime/src/lib/` unless stated. Line numbers are from the working tree of
2026-12-04 (branch native-port).

Short answer (FACT + GUESS): the front half (DMA -> VIF1 -> VU1 -> GIF) is a careful, cycle-aware, complete implementation and is the
best ground truth for the native 3D port. The back half (GS raster) has been validated only on 2D content (sprites,
axis-aligned quads), several 3D-relevant GS features are stored but never used, and in the oracle configuration
(`PS2X_GS_BACKEND=gl`) almost every 3D textured draw is rendered by the CPU rasteriser anyway. So: compare against
screen-space vertices + GS state (stage c/d), and use oracle pixels only with masks (section 3).

---------------------------------------------------------------------------------------------------------------------

## 1. Trust table by stage

Status: implemented / partial / missing. Trust: HIGH / MED / LOW for use as ground truth in a 3D scene.

### (a) DMA / VIF1 input (UNPACK data landing in VU1 memory) - implemented, trust HIGH with 3 caveats

- FACT: DMA kick is processed synchronously at the CHCR write (`ps2_memory.cpp:1709-1714` calls `processPendingTransfers`;
  VIF1 data goes through `processVIF1Data` at `ps2_memory.cpp:1971-2027`). The whole DMA chain is first copied into one
  buffer (`ps2_memory.cpp:1475-1700`, chain modes 0..7 incl. CALL/RET, TTE tag upper half sent for VIF at 1526-1544, max 4096
  tags per kick). So the data seen by VIF1 is a snapshot taken at kick time.
- FACT: UNPACK (`ps2_vif1_interpreter.cpp:615-873`): all 13 formats S/V2/V3/V4 x 32/16/8 and V4-5 (formats at 619-639 and 794-803),
  USN (`:669`), FLG/TOPS add (`:665-667`), STCYCL CL/WL both CL>=WL (skip write) and CL<WL (fill write) (`:644-700`),
  STMOD mode 0/1/2 (offset / difference, `:841-847`, V4-5 excluded at `:817`), STMASK masks with the 4-row clamp (`:822-863`),
  STROW/STCOL (`:549-564`), NUM=0 means 256 (`:642`), destination wrap at 1024 qw (`:683-690`).
- FACT: OFFSET/BASE/MSCAL/MSCNT double-buffer logic (TOP/TOPS/DBF/ITOP) at `:456-470, :501-538`; matches the documented hardware
  sequence (TOP latched from TOPS at start, then TOPS flips). GUESS: correct (matches my knowledge of VIF1 double buffering).
- FACT: EE can also write VU1 data/code memory directly (`ps2_memory.cpp:638-673, :990-1000`, code-modified generation bump
  `ps2_memory.h:450`), and write VIF1_FIFO (`ps2_memory.cpp:1202-1207`).
- Caveat A (FACT, silent): an UNPACK / MPG / STMASK / STROW / STCOL whose payload is not fully inside the current
  `processVIF1Data` call is dropped silently: UNPACK `:671` (no `else`), then `:868-871` advances `pos` and breaks; MPG
  `:575` (copy skipped, no log); STMASK/STROW/STCOL `:541, :551, :559` break and lose the VIFcode. Only DIRECT/DIRECTHL
  keeps continuation state (`m_vif1PendingDirectQwc`, `:417-430, :594-613`). Risk: a split across two DMA kicks
  or across 16-byte VIF1_FIFO writes (`ps2_memory.cpp:1202`) loses the upload with no message. Within one chain buffer it is fine.
- Caveat B (GUESS, probably harmless): V2 / V3 leave the unwritten lanes at their OLD value (`:700, :743-750` start from
  `lanes`). Hardware behaviour for the unused W (V3) / Z,W (V2) lane is documented as undefined/zero depending on source; PCSX2 behaviour not
  re-checked. Only matters if a microprogram reads those lanes.
- Caveat C (FACT): MPG `imm*8 >= 16 KB` is ignored (`:570`), hardware wraps; VIF IRQ/stall bit is only latched (`:444-445`), no
  stall; FLUSH/FLUSHE/FLUSHA are no-ops (`:497`) - fine only because VU1 runs synchronously at MSCAL (see c).
- Source check (7.1, 2026-12-05): rating CONFIRMED for transport. The UNPACK payload is a byte-exact copy of EE RAM at the DMA source; VIF1/DMA do not corrupt it. EE-built VU1 inputs: NOT TRUSTED for GARAGE (their contents are already garbage in EE RAM, see 7.1).
- Trace to verify: log UNPACK header + source bytes + final VU address (hook 4.1) and diff against PCSX2's VIF dump or the
  native renderer's own copy of the model data. Specific check: V2/V3 lane contents after UNPACK if the microcode reads them.

### (b) VU1 data memory after upload - implemented, trust HIGH

- FACT: plain 16 KB array `m_vu1Data` written only by UNPACK, EE direct writes, and VU1 stores (SQ/SQI/SQD/ISW/ISWR, queued
  with 1-cycle latency `ps2_vu1_core.cpp:655-670, 785-801`). Matrices / lights / per-object constants therefore reach the
  microcode exactly as the game wrote them (EE stores through the recompiled code, or VIF UNPACK).
- FACT: MSCAL runs the whole microprogram inline during VIF1 parsing (`ps2_runtime.cpp:915-932` -> `VU1Interpreter::execute`), so
  VU1 memory seen by the microprogram is exactly the state after all earlier VIFcodes of the chain. No async race.
- Risk (GUESS): none structural. A game that relies on VU1 running concurrently with EE direct writes (EE writing VU1 memory
  while a program runs) would be serialised differently; unlikely for GT-style engines.
- Trace to verify: snapshot of the 16 KB (or hashes of the regions used) at each MSCAL/MSCNT (hook 4.3); the native port can
  diff its own per-object constants against it.

### (c) VU1 microcode execution and output (XGKICK packets) - implemented, trust HIGH (one known wrong instruction family)

- FACT: complete ISA. Upper: all 48 ops 0x00-0x2F plus the 0x3C-0x3F special group incl. ITOF/FTOI 0/4/12/15, ABS, CLIP, OPMULA/OPMSUB,
  ADDA..MSUBA (`ps2_vu1_upper.cpp:51-505`). Lower: LQ/SQ/ILW/ISW, IADDIU/ISUBIU, IADD/ISUB/IADDI/IAND/IOR, all branches B/BAL/JR/JALR/IBEQ/IBNE/IBLTZ/IBGTZ/IBLEZ/IBGEZ, all F* flag ops (FCAND..FSOR, FMEQ/FMAND/FMOR, FCGET),
  LQI/SQI/LQD/SQD, MOVE/MR32/MFIR/MTIR/ILWR/ISWR, DIV/SQRT/RSQRT/WAITQ, RNEXT/RGET/RINIT/RXOR, MFP/WAITP, XTOP/XITOP/XGKICK, E-series (`ps2_vu1_lower.cpp:82-788`).
  Anything undecoded -> `reportReservedInstruction` (RUNTIME_ERROR + stop, `ps2_vu1_core.cpp:1575-1585, 1643-1647`): loud, not silent.
- FACT: cycle-aware scheduling with FMAC latency 4, Q/DIV 7 (SQRT 7, RSQRT 13), EFU latencies 11/12/18/24/29/44/54, LSU 4,
  per-lane VF/ACC/VI ready times and pipelined writes (`ps2_vu1_core.cpp:745-841, 989-1076, 1159-1508`; `ps2_vu1.h:194-195`).
  Q and P are read stale until their ready cycle (no interlock for upper ops, as on hardware, GUESS), WAITQ/WAITP stall.
  Branch delay slot = 1 instruction (`ps2_vu1_lower.cpp:263-383`), integer-register branch read of the pre-write value
  (`ps2_vu1_core.cpp:159-178, 1767-1768`), I/E/M/D/T bits handled (`:1693-1699, 1794-1820`).
- FACT: arithmetic model: rounding set to toward-zero for the run (`:1632-1633`), denormal operands/results flushed to signed zero,
  exponent 0xFF clamped to +-max (no inf/NaN) (`:109-152, 197-430`), MAC/status/sticky/clip flags via a 4-stage flag pipeline
  (`:491-541, 745-766`), CLIP uses |w| ordered-int compare (`ps2_vu1_upper.cpp:385-416`), FTOI truncates and saturates (`:10-19`).
- FACT: XGKICK copies PATH1 data from VU1 memory progressively at 1 qw per 2 cycles (`:843-915`, issue cycle counts) into a
  64 KB buffer and submits `Path1` on EOP, draining immediately (`:917-927`; `ps2_memory.cpp:2113-2137`). Remaining pipelines are flushed when the program ends
  (`:1827-1830`), so a packet always completes before the next VIFcode. Packet > 64 KB or illegal FLG -> loud error.
- WRONG (FACT code, GUESS hardware identity): `EATAN`, `EATANxy`, `EATANxz` compute `pi/4 + t*poly(t^2)` with t = x or y/x
  (`ps2_vu1_lower.cpp:13-31, 704-717, 763-768`). The hardware routine computes atan(x) as `pi/4 + atan((x-1)/(x+1))`; the code omits the
  `(x-1)/(x+1)` step, so e.g. EATAN(0) returns 0.785 instead of 0. Silent wrong result. Only matters if a microprogram uses EATAN
  (rare in 3D transform code; angle-from-vector effects). Check by scanning the uploaded microcode for lower special2 ops 0x74/0x75/0x7C.
- Suspicious but minor (GUESS): MAX/MINI compare as float, hardware compares as sign-magnitude integers (differs for +-0, denormals) (`ps2_vu1_upper.cpp:97-118, 205-231`);
  OPMSUB/OPMULA write w=0 only through the dest mask; branch inside a branch delay slot is not modelled (`ps2_vu1_lower.cpp:263-383`
  overwrites `branchPending`); `LQ/SQ` addresses wrap into data memory instead of hitting the VU register window (`:91, 108`).
- Silent truncation (FACT): per-MSCAL budget of 65536 cycles (`ps2_runtime.cpp:928, 946`; loop at `ps2_vu1_core.cpp:1634-1660`) and
  `pc + 8 > codeSize` (`:1639-1640`) end the run with no log. A truncated program yields partial geometry. `resume()` (MSCNT) does not clear
  `m_stopRequested` after an error (`:1611-1621`), so after one reserved-instruction error later MSCNT runs silently do nothing
  until the next MSCAL.
- D/T-bit stops set VPU_STAT bits (`ps2_runtime.cpp:927-931`) but no VIF1/INTC interrupt is raised (GUESS: none found; grep not exhaustive).
- Trace to verify: XGKICK packet dump (hook 4.5) per MSCAL; compare vertex count, XYZ2 values, Q, ST, RGBA to the native projection.
  The strongest check is a native reimplementation of the transform vs the dumped packet: both sides are deterministic.

### (d) GIF / GS register state and primitive setup - implemented, trust MED-HIGH

- FACT: GIF tag parsing for PACKED / REGLIST / IMAGE / FLG=3 and PRE (`gs_frontend.cpp:1054-1151`); packed register decode
  for PRIM, RGBAQ, ST(+Q), UV, XYZF2/XYZ2 with ADC, FOG, XYZF3/XYZ3, A+D (`:1299-1481`; bit positions match the GS packed format, GUESS from memory).
- FACT: vertex queue and topology: POINT, LINE, LINESTRIP, TRIANGLE, TRISTRIP, TRIFAN, SPRITE; ADC (XYZ2 with bit 111 / XYZ3) suppresses the
  draw but still shifts the strip/fan queue (`gs_frontend.cpp:1965-2048`). PRIM write resets the queue (`:1576-1577`). PRMODE / PRMODECONT
  switching (`:1713-1731`). Context select via PRIM.CTXT (`:2154`). All register groups for contexts 1/2 are kept separately.
- Deviations (FACT): `m_curQ = 1.0f` at the start of every GIF tag (`:1091, 1171`), and Q==0 is replaced by 1.0 for RGBAQ/packed ST (`:1320-1321, 1588-1589`).
  GUESS: hardware keeps Q across tags and Q=0 is a degenerate perspective case. Harmless when every vertex carries ST+Q (the usual VU1 output).
- FACT: XYOFFSET keeps the 12.4 value but the triangle path (CPU and GL) and lines use `ofx >> 4`, i.e. drop the fractional part
  (`gs_cpu_backend.cpp:1572-1573, 1765-1766`; `gs_gl_backend.cpp:4465`), while sprites use the exact `ofx/16` (`gs_cpu_backend.cpp:1451-1452`; GL `:217, 283`). A 3D scene with fractional OFX/OFY (e.g. 0.5) renders triangles up to 15/16 pixel off versus sprites. The
  oracle's own GSTRACE shows ofx/ofy raw (e.g. 27648 = 1728.0, integer), so check the 3D scene's values.
- FACT: `TEX1` (LCM, MXL, MMAG, MMIN, K, L), `MIPTBP1/2`, `CLAMP` are stored raw (`:1670-1686, 1868-1881`); only CLAMP is consumed by the
  rasteriser (see e). The per-draw filter flag is a single bit from MMAG|MMIN (`:2168-2171`).
- Trace to verify: GSTRACE already prints most state per draw (`gs_frontend.cpp:76-115`) but NOT ZBUF, FBA, TEXA.TA1, PABE, FOGCOL, DTHE, COLCLAMP,
  MIPTBP, and prints floats with default 6 significant digits (no `setprecision`: Z of 24 bits, e.g. 8388607, is printed in e-notation and loses
  ~3 digits; x/y with OFX are recoverable by rounding to 1/16). See hook 4.7.

### (e) GS rasterisation - mixed; CPU raster is the reference; trust LOW-MED for pixel-exact 3D, MED for interiors

Note (section 7): for GARAGE the oracle shows no car because the EE-supplied object matrix (VU1 qw 41..44) is garbage, not because of GS rasterisation.

Which backend: FACT `PS2X_GS_BACKEND` default is cpu; `gl` selects the OpenGL backend (`ps2_runtime.cpp:875-893`). The GL backend owns a
GSCpuBackend whose VRAM is the source of truth and sends only a subset of draws to the GPU; everything else is rasterised by the
CPU code (`gs_gl_backend.cpp:4240-4320, 5233-5260`). FACT, reject reasons (draws that go to CPU): STQ textures (`:4212`), Z32 buffers (`:4177`), non-integer / out-of-range Z (`:4186`),
DATE (`:4260`), FBA (`:4257`), FBMSK != 0 (`:4254`), frame PSM != CT32 (`:4252`), alpha test with Z write (`:4274`), lines / points (`:4290`),
texture AFAIL=RGB_ONLY (`:4303`), untextured alpha-test with non-uniform alpha (`:4312`). Perspective-textured 3D geometry (FST=0) is therefore
CPU-rasterised in the oracle; notes of 2026-11-30 count ~220k CPU-fallback draws in the GARAGE (memory `gs-gl-backend-status`, FACT from notes).
`PS2X_GS_GL_SHADOW=1` compares GL vs CPU VRAM (`:4684-4691, 5615-5640`) and reported 0 mismatches (FACT from notes) - this proves GL == CPU on the draws the
GL path accepts, NOT that CPU == hardware. There is no PCSX2 / hardware comparison for 3D (the project explicitly dropped PCSX2 as an acceptance reference, memory `text-region-acceptance`).

| Feature | Status | Evidence | 3D risk |
|---|---|---|---|
| Triangle / strip / fan | implemented | `gs_cpu_backend.cpp:1564-1741` | edge coverage convention unverified for fractional vertices (below) |
| Coverage / fill rule | partial | exact double-precision edge test, top-left rule, sample point at pixel centre x+0.5 (`:1613-1669`); sprites use [ceil(X0), ceil(X1)) i.e. centre at integer (`:1493-1496`) | FACT: the two conventions are not equivalent for non-integer vertices. GUESS: one of them is half a pixel off versus hardware. Edge pixels of 3D triangles are not trustworthy. |
| Gouraud (IIP) / flat | implemented | linear screen-space barycentric, flat = last vertex (`:1678-1691`) | OK (GS is linear in screen space); int truncation instead of rounding of colour (`:1680`), up to 1 LSB |
| FST (UV) | implemented | `:1697-1704, 1376-1380` | OK; UV interpolated and truncated to uint16 |
| STQ perspective | implemented in CPU only | S,T,Q interpolated linearly then divided per pixel (`:1706-1713, 1383-1385`) | correct form. Point sampling truncates toward zero (`:1420` `static_cast<int>`), wrong for negative S/Q coordinates under REPEAT (should floor). |
| Z test / Z write | partial | ZTST NEVER/ALWAYS/GEQUAL/GREATER, ZMSK (`:1214-1237, 1311`); Z32/Z24/Z16/Z16S addresses (`:793-805`); Z interpolated in double and rounded (`:1675, 1738`) | hardware interpolates Z in fixed point: coplanar / z-fighting pixels can flip; ZTE bit ignored (GUESS harmless); 32-bit Z compared unmasked against 16-bit buffer values |
| Depth-order of tests | implemented | scissor -> alpha test -> DATE -> Z (`:1154-1237`), AFAIL KEEP/FB_ONLY/ZB_ONLY/RGB_ONLY (`:320-343`) | OK |
| Alpha test / DATE / DATM | implemented (CPU), GL falls back | `:272-365` | OK |
| FBA | implemented (CPU) | `:1285-1288` | FBMSK is applied in 8888 space even for 16-bit frames (`:1292-1306`, minor) |
| Fog (FGE/FOG/FOGCOL) | implemented | `(F*C + (255-F)*FOGCOL) >> 8`, F linear in screen space (`:1157-1168, 1737`) | OK (GUESS same as hardware) |
| Alpha blend / PABE | implemented | `((A-B)*C >> 7) + D`, Cd from frame, 0x80 for CT24 (`:1245-1283`) | OK |
| COLCLAMP | MISSING | stored `gs_frontend.cpp:1865`; not read by any backend (grep over gs/ finds no consumer) | always clamps; wrap mode (COLCLAMP=0) wrong |
| DTHE / DIMX | MISSING | stored `:1859-1863`; no consumer | no dithering; only matters for 16-bit frame buffers |
| AA1 | MISSING | decoded `:164`; no consumer; lines drawn with plain Bresenham, no AA, no texture, no sub-pixel (`gs_cpu_backend.cpp:1743-1808`) | edge AA lines wrong if used |
| SCANMSK | MISSING | stored `:1856-1858` | field-mask rendering ignored |
| Texture filter | partial | nearest / bilinear (8-bit weights) chosen by one flag from MMAG|MMIN (`gs_frontend.cpp:2168-2171`; `gs_cpu_backend.cpp:1418-1437`) | no separate magnify vs minify decision, no LOD |
| Mipmaps (LCM/MXL/K/L/MIPTBP) | MISSING | TEX1 / MIPTBP only stored; no consumer | base level always used; any mipmapped 3D texture differs from hardware |
| CLAMP (REPEAT/CLAMP/REGION_CLAMP/REGION_REPEAT) | implemented | `:251-270, 1368-1391`; GL mirrors it (`gs_gl_backend.cpp:1127`) | OK |
| TEXA / AEM / TFX / TCC | implemented | `:199-227, 375-423` | OK |
| CLUT (CSM1/CSM2, CSA, CPSM) | implemented | `:1317-1358` | OK |
| Scissor | implemented, inclusive bounds | `:1154` | OK |
| Triangle clip / guard band | GS has none; VU clip flags in microcode | bbox clamped to scissor (`:1587-1590`) | OK |

Trace to verify (e): per draw, dump VRAM rectangle of the draw bounding box before/after for a few suspect draws; native port compares its
own rasteriser on identical GS state (trace) -> isolates raster differences from geometry differences.

### (f) Display output - implemented for 2D, partly uncertain for 3D

- FACT: field handling: interlaced output built from field-height buffers (height <= 256) is captured per field and woven
  (`gs_frontend.cpp:685-730`; `gs_cpu_backend.cpp:649-715`); full-height frame buffers in interlaced mode are read as a whole frame (`CopyFrameToHostRgba`, `gs_cpu_backend.cpp:2115-2215`, display
  read origin from DISPFB DBX/DBY `:590-595`). GUESS: the GARAGE (GT-style FRAME-mode, 640x448 buffer) takes the second path, so the
  oracle shows one rendered frame per vsync with no field offset; the native port can therefore compare frame-for-frame. Verify via DISPFB/DISPLAY/SMODE2 of a garage frame.
- FACT (documented): column x = 639 is black in oracle frames where the game's DISPFB has DBX = 1 (title screen: "column 639 and rows >= 448 read black",
  `native/docs/scenes/title.md:76`; dropped from every PSNR, `native/docs/DESIGN.md:589-600`). GUESS on the code cause: with source origin x = 1 and width 640
  the last column reads x = 640, beyond FBW*64 (`gs_cpu_backend.cpp:2133-2162`); real hardware would show the next buffer row's data or garbage, the oracle shows black. If the garage uses DBX = 0 the column is not black;
  keep dropping it until checked.
- FACT: presentation latch, GS thread (MTGS) and frame dump path are pure post-processing and do not touch rendering results (`ps2_runtime.cpp`, `gs_command_sink.cpp`; async latch noted in memory).

---------------------------------------------------------------------------------------------------------------------

## 2. Unimplemented or suspicious items (one list)

"Silent" = can produce wrong output without any log; "loud" = RUNTIME_ERROR / crash / visible stop.

| # | Item | Where | Kind | Notes |
|---|---|---|---|---|
| 1 | EATAN / EATANxy / EATANxz missing the (x-1)/(x+1) reduction | `ps2_vu1_lower.cpp:13-31, 704-717, 763-768` | silent wrong value | FACT code; GUESS identity. Rare in transform code. |
| 2 | UNPACK / MPG / STMASK / STROW / STCOL dropped when split across calls (DMA kicks, FIFO writes) | `ps2_vif1_interpreter.cpp:575, 671, 541, 551, 559, 868-871` | silent loss of data | no continuation state except DIRECT |
| 3 | VU1 run budget 65536 cycles, `pc+8>size` | `ps2_vu1_core.cpp:1634-1660, 1639` | silent truncation | add a log in the trace (hook 4.4) |
| 4 | `m_stopRequested` not cleared by `resume()` | `ps2_vu1_core.cpp:1611-1621, 1636` | silent no-op MSCNT after an error | |
| 5 | Mipmapping (LCM/MXL/K/L, MIPTBP) not implemented; MMAG/MMIN collapsed into one flag | `gs_frontend.cpp:2168-2171`, no consumer | silent | base level always sampled |
| 6 | COLCLAMP, DTHE, DIMX, SCANMSK stored, never used | `gs_frontend.cpp:1856-1866` | silent | |
| 7 | AA1, textured lines, textured points; lines with integer ofx and integer endpoints | `gs_cpu_backend.cpp:1138-1145, 1743-1808` | silent | |
| 8 | Triangle path (CPU+GL) uses integer part of XYOFFSET; sprites use full precision | `gs_cpu_backend.cpp:1572`, `gs_gl_backend.cpp:4465` vs `gs_cpu_backend.cpp:1451` | silent, up to 15/16 px | check OFX/OFY of the garage scene |
| 9 | Pixel-centre convention differs between triangle (x+0.5) and sprite (integer) paths | `gs_cpu_backend.cpp:1628, 1661` vs `:1493` | silent, sub-pixel edges | |
| 10 | Point sampling truncates toward zero for STQ | `gs_cpu_backend.cpp:1420` | silent at texture repeat seams | |
| 11 | Q reset to 1.0 per GIF tag; Q==0 -> 1.0 | `gs_frontend.cpp:1091, 1171, 1320, 1588` | silent for odd packets | |
| 12 | V2/V3 UNPACK leaves old lanes; MAX/MINI float compare; branch-in-delay-slot; VU register window aliasing | see (a)/(c) | silent, minor | GUESS |
| 13 | ZTE bit ignored; Z32 stored vs z compare unmasked for 16-bit buffers; Z interpolated in double | `gs_cpu_backend.cpp:1182-1232, 1675` | silent, z-fighting only | |
| 14 | FBMSK applied in 8888 space for 16-bit frames | `gs_cpu_backend.cpp:1292-1306` | silent, minor | |
| 15 | GL path sends only a subset of draws to the GPU; shadow check validates only GL==CPU | `gs_gl_backend.cpp:4240-4320`, `PS2X_GS_GL_SHADOW` | not a gap, a limit of the evidence | 3D STQ draws are CPU-rasterised in the oracle |
| 16 | GSTRACE lacks ZBUF/FBA/TA1/PABE/FOGCOL/DTHE/COLCLAMP/MIPTBP and truncates float precision | `gs_frontend.cpp:76-115` | trace gap | fix when hooking |
| 17 | Reserved/unknown VU opcodes, packet > 64 KB, bad FLG in XGKICK | `ps2_vu1_core.cpp:1575, 852-894` | loud | RUNTIME_ERROR |
| 18 | Unknown VIFcodes (opcode not in the table) are skipped one word at a time | `ps2_vif1_interpreter.cpp:874-877` | silent | |

---------------------------------------------------------------------------------------------------------------------

## 3. Recommendation

1. Primary ground truth for the native 3D renderer = stage (c)/(d): the XGKICK packet stream (post-VU1, pre-GS), i.e. per draw the GS
   state (PRIM, TEX0/1, CLAMP, ALPHA, TEST, FRAME, ZBUF, XYOFFSET, SCISSOR, FOG...) and the vertices (XYZ2 12.4 coordinates, Z, ST+Q or UV, RGBA, FOG, ADC bits).
   Rationale: the VU1 interpreter is complete and cycle-aware, the VIF1 path is deterministic, there is no asynchronous behaviour. The only
   known wrong VU1 family is EATAN*, which can be excluded by scanning the uploaded microcode.
2. Intermediate checks (to localise errors): stage (a)/(b) object-space vertex data + matrices from UNPACK dumps and VU1 memory at MSCAL.
   The native port compares its own model data / matrices against these, then its own projection against the XGKICK packet (tolerance: 1/16 pixel for XY,
   exact for Z if it implements the same fixed-point range, 1 LSB for colour). Use this to separate "geometry is wrong" from "raster is different".
3. Oracle frame pixels (PSNR): trust only masked regions. Use pixels of surfaces that are opaque (or blended with known state), texture sampled at the base level
   (check TEX1.MXL/LCM in the trace; if any garage draw has MXL>0 or MMIN in 2..5, mask or accept lower PSNR for that draw), interior of triangles (erode the
   mask by 1 pixel around all triangle edges because of the unverified coverage convention, items 8/9), and not within a Z-fight neighbourhood (items 13). Exclude: x = 639 (known),
   lines/points/AA1 content, 16-bit frame buffer dithering regions (DTHE unimplemented), any draw with COLCLAMP=0 or SCANMSK != 0 (trace shows), text-like glyph regions as already decided (`text-region-acceptance`).
   Depth-sensitive overlaps (intersecting surfaces) are only reliable if the native port reproduces the same Z numbers; if Z is derived by the native renderer with floating point
   expect +-1 Z flips -> exclude intersections.
4. Do not treat the oracle's perspective-textured 3D output as hardware truth beyond what (c)/(d) state supports: the CPU rasteriser was validated on 2D content only.
   A one-off independent check against real hardware or PCSX2 for a single garage frame (read-only reference, not used for acceptance) would turn items 5-9 from GUESS to FACT; this is a
   decision for the owner.
5. Before relying on any frame, run the trace-based audit from section 4 for the garage vsync window and assert: no "VU1 reserved" error, no budget-exhausted event, no dropped UNPACK/MPG,
   no EATAN op in the active microcode, OFX/OFY integer, TEX1.MXL == 0.

---------------------------------------------------------------------------------------------------------------------

## 4. Suggested env-gated trace hook points (specification only, nothing implemented)

Design rules (FACT-based pattern already in the code): one config struct read once with `static const` from `getenv` (see `GsTraceConfig`, `gs_frontend.cpp:25-56`),
checked as a single bool in the hot path; window by vsync with `ps2DmaSrcVsync()` (`gs_frontend.cpp:743`, already declared in `ps2_memory.cpp:29`); output to a file or stderr
with a line prefix per record. Suggested variable: `PS2X_TRACE_VU=1` plus `PS2X_TRACE_GS_FROM/_TO` (reuse), `PS2X_TRACE_VU_DIR=<dir>` for binary dumps. Off by default, no
allocation when off.

| # | Hook | File:function:line | Record |
|---|---|---|---|
| 4.1 | VIF1 UNPACK | `ps2_vif1_interpreter.cpp:processVIF1Data`, UNPACK branch just after `vuAddr`/`zeroExtend` are known (`:665-669`) and again after the write loop (`:868`) | vsync, vif1 code word, vn/vl/usn/flg/m, NUM, CL/WL, mode, MASK, ROW, COL, TOPS/BASE/OFST/DBF, final VU1 qw address (post-TOPS), totalBytes, hash of the payload (FNV-1a), optionally the raw payload (cap per record); and a `DROPPED` record when the `pos + totalBytes <= sizeBytes` test at `:671` fails |
| 4.2 | VIF1 MPG | same function, MPG branch (`:565-585`) | destAddr, instruction count, hash of the microcode bytes, `DROPPED` if `:575` fails; also log code generation (`m_vu1CodeGeneration`, `ps2_memory.h:450`) so EE-direct code writes are visible (`ps2_memory.cpp:990-1112`) |
| 4.3 | MSCAL / MSCNT | `ps2_vif1_interpreter.cpp:processVIF1Data` (`:501-538`) for start PC, TOP/TOPS/ITOP; snapshot at the callbacks `ps2_runtime.cpp` MSCAL lambda (`:915-932`) and MSCNT lambda (`:933-949`), right before `m_vu1->execute/resume` | startPC (MSCAL only), top, itop, vu1_fbrst D/T enable, hash of full 16 KB data memory, optional raw 16 KB dump (cap: first N per vsync), hash of the 16 KB code memory (once per generation) |
| 4.4 | VU1 run end | `ps2_vu1_core.cpp:VU1Interpreter::run`, after the loop (`:1827-1838`) and at loop exit by budget (`:1636, 1660`) | cycles used, programEnded, stoppedByD/T, budget exhausted (new, currently silent), `pc+8>codeSize` exit (`:1639`), reserved-instruction events (already RUNTIME_ERROR, `:1575`); count of lower ops with special2 0x74/0x75/0x7C (EATAN) executed |
| 4.5 | XGKICK | `ps2_vu1_core.cpp:finishXgkick` (`:917-927`) | vsync, issue cycle (`m_xgkick.issueCycle`), source qw address (`m_xgkick.sourceAddress / 16`), totalBytes, hash and raw packet bytes (`m_xgkick.packet`), parsed GIFtag list (NLOOP/FLG/NREG/REGS/PRE/PRIM) |
| 4.6 | GIF submit | `ps2_memory.cpp:submitGifPacket` (`:2113-2137`) | path id (1/2/3), size, hash; used to prove PATH1 vs PATH2 ordering and that no 3D draw arrives via PATH3 |
| 4.7 | GS draw | extend `gs_frontend.cpp:traceGsDraw` (`:76-115`) and `GS::vertexKick` ADC branch (`:2013-2021`) | add ZBUF (zbp, psm, zmsk), FBA, TEXA full, PABE, FOGCOL, DTHE, DIMX, COLCLAMP, SCANMSK, TEX1 decoded (LCM/MXL/MMAG/MMIN/K/L), MIPTBP1/2, raw XYOFFSET, prim type incl. strip/fan index, ADC-suppressed vertex count; print floats with `setprecision(9)` or as hex bits; add a per-draw backend tag (GPU or CPU fallback + reject reason, `gs_gl_backend.cpp:5233-5360` / `RejectGpu`) so it is visible which draws were rasterised by CPU |
| 4.8 | DMA source map | `ps2_memory.cpp` chain walk near the end of the tag loop (`:1494-1496, 1686`, `dmaSegs`) for channel 0x10009000 | stream offset -> EE address map for VIF1 chains (today `dmaSrcScanGif` covers only GIF/PATH3, `ps2_memory.cpp:48-110`) so UNPACK data can be traced back to the game's source buffers in RDRAM |
| 4.9 | RDRAM dump | existing `PS2X_DUMP_RDRAM_VSYNC` (`gs_frontend.cpp` `dumpRdramIfRequested`, `gs_frontend.cpp:748`) | reuse: dump EE RAM at a garage vsync to read model data / matrices from game memory next to the VU1 snapshot |

Existing traces to reuse (FACT): `PS2X_TRACE_GS` (+ `_FROM/_TO/_DUMPTEX/_HOSTDUMP`), `PS2X_TRACE_DMASRC`, `PS2X_DUMP_RDRAM_VSYNC`, `PS2X_GS_GL_STATS`,
`PS2X_GS_GL_MMDBG`, parser `build/native_ref/hr/gsparse.py` (does not know the fields listed in 4.7).

---------------------------------------------------------------------------------------------------------------------

## 5. Open questions that need a trace or the other agents' results

- Does the garage microcode use EATAN, mipmapping (TEX1.MXL), fractional OFX/OFY, COLCLAMP=0, DTHE, AA1, SCANMSK, FBMSK, Z32? (all checkable from one GSTRACE window + microcode scan)
- Is the garage display FRAME-mode full-height (no field offset) or field-height (woven)? Does DISPFB use DBX = 1 (x = 639 black)?
- Which half-pixel / coverage convention is right for 3D triangles (GUESS: affects item 8/9 only at triangle edges).
- Whether any UNPACK/MPG is split across DMA kicks or FIFO writes in the garage (4.1 `DROPPED` records answer this).

---------------------------------------------------------------------------------------------------------------------

## 6. Implemented trace PS2X_TRACE_VU (2026-12-04)

Note: section 5 above is the open-questions list, so the implemented trace is numbered 6.

**Env vars** (all read once at static init; off by default; hot paths test one bool `g_ps2VuTraceOn`):
- `PS2X_TRACE_VU=1` enables the trace.
- `PS2X_TRACE_VU_FILE=<path>` text records (default stderr).
- `PS2X_TRACE_VU_DIR=<dir>` binary data (default `.`).
- `PS2X_TRACE_VU_FROM` / `PS2X_TRACE_VU_TO` guest vsync window, inclusive (default 0..all).
- `PS2X_TRACE_VU_MEMSNAP=N` copies the 16 KB VU1 data memory of the first N MSCAL/MSCNT per vsync (default 0 = off).
- The GS side uses the existing `PS2X_TRACE_GS*` variables (see below).

**Code**: `lib/ps2_vif1_interpreter.cpp` (trace module, UNPACK / MPG / MSCAL / MSCNT / DROPPED hooks, XGKICK and VU1-run
writers), `lib/vu/ps2_vu1_core.cpp` (EATAN count and the RUN record in `VU1Interpreter::run`, XGKICK hook in `finishXgkick`),
`lib/gs/gs_frontend.cpp` (GSTRACE header extension and `setprecision(9)` on the trace stream only). No change to
`ps2_runtime.cpp` or `ps2_memory.cpp`: the MSCAL snapshot is taken in the VIF branch right before the same callback.

**Text records** (one per line, prefix `VUTRACE`):
- `UNPACK vsync vifcode op num addr flg usn m vn vl bpv cl wl mode tops dest_qw srcvec total payload`. The payload is
  inline `hex:` when under 256 bytes, else `blob:unpack.bin:off=N:len=N`.
- `MPG vsync vifcode dest count bytes codegen hash`, then `MICRO ... file=micro_<fnv1a64>.bin` once per distinct hash.
- `MSCAL vsync kind(MSCAL|MSCALF|MSCNT) startpc top itop tops_after dbf_before codegen codehash memsnap=off:N:len`.
- `XGKICK vsync src srcqw bytes issue_cycle tag0=(nloop,eop,pre,prim,flg,nreg) payload` (blob `xgkick.bin`).
- `RUN vsync startpc cycles budget exhausted eatan end stopD stopT`; `end` is end|stopreq|budget|pcend|reserved.
- `DROPPED kind=UNPACK|MPG reason=split|novudata|range`: the UNPACK drop is the `pos + totalBytes > sizeBytes` path, the MPG drop the same test on the microcode.

**Binary**: `unpack.bin`, `xgkick.bin`, `memsnap.bin` are appended (not one file per record; off/len in the text). `micro_<hash>.bin`
is written once per distinct microprogram. Deviation from "one blob per record": a single appended file per kind keeps the
file count low at 17k draws per vsync.

**GSTRACE** (only with `PS2X_TRACE_GS=1`): appended after `n=`: `zbuf zbp zpsm zmsk`, `fba`, `pabe dthe colclamp scanmsk
dimx fogcol(R,G,B)`, `miptbp1 miptbp2`. TEST, TEX1 (full 64-bit) and CLAMP were already printed. Floats use
`setprecision(9)`. The existing `gsparse.py` HDR regex uses `match`, so the appended segments do not break it.
Not implemented (not in the requested set): 4.6 GIF submit path, 4.8 DMA source map, 4.9 RDRAM dump (reuse
`PS2X_DUMP_RDRAM_VSYNC`), full GIFtag list per XGKICK (only the first tag is decoded).

**Zero-cost check** (trace env unset, GL backend, no input script, `PS2X_FRAME_DUMP_EVERY=1`, `LIMIT=2001`, exit V 2100):
2001 of 2001 frames F 0..2000 byte-identical to `build/native_ref/frames_boot`; SAVE_OK before and after. Release build RC=0.
F 0..2000 is the 2D boot range, so this proves no change there; the 3D path is guarded by the same bool and was
checked only by the matching draw counts above (no separate frame-identity run with the trace off in the 3D window).

**GARAGE trace run** (`build/native_ref/vu_garage/`, `hr/vu_garage1.*`; not committed):
- Script `132:start:150,140:cross:150,145:cross:150,150:cross:150`, exit V 9090, `PS2X_TRACE_CALLS=273FF0,20B7D0`.
- Discovery (`hr/vu_disc1.*`, same script, exit V 9130, GS trace V 9040..9130): 20B7D0 with a1=0x0A at V 9000,
  0x0A ctor 273FF0 at V 9053 (+53, same as the long run). First 3D vsync (9900 draws, depth triangles with valid q) at V 9080
  (+27, same as the long run). Window = 9078..9083.
- Trace run: `PS2X_TRACE_VU=1 FROM=9078 TO=9083 MEMSNAP=4`, plus `PS2X_TRACE_GS=1` on the same window with `DUMPTEX`
  (`vu_garage/gs_tex/`, 92 files). SAVE_OK before and after.
- Sizes: `vu_trace.txt` 12 MB (47771 records), `xgkick.bin` 18 MB, `unpack.bin` 2.9 MB, `memsnap.bin` 384 KB, `gs_tex` 43 MB.
  The full GS stderr (GSTRACE + CALLTRACE, 0x0A ctor proof at V 9053) is copied to `vu_garage/gs_trace.txt` (54 MB).
- Trace on vs off: the discovery run (VU trace off, same binary) and the trace run give the same GSTRACE draw counts per
  vsync for V 9078..9083 (296, 296, 9900, 17753, 17753, 17771), so enabling the trace did not perturb the 3D path.
  The oracle-trace data is about 76 MB (the 1.7 GB in `vu_garage/` is the zero-cost frame set `frames_zc/`).

Summary (per vsync; MSCALF = MSCAL opcode 0x15, MSCNT = 0x17; no 0x14 MSCAL occurred):

| vsync | UNPACK | MPG | MSCALF | MSCNT | XGKICK | GSTRACE draws |
|---|---|---|---|---|---|---|
| 9078 | 355 | 48 | 5 | 83 | 324 | 296 |
| 9079 | 393 | 0 | 19 | 102 | 348 | 296 |
| 9080 | 3748 | 64 | 198 | 967 | 2657 | 9900 |
| 9081 | 6562 | 160 | 326 | 1684 | 4786 | 17753 |
| 9082 | 6031 | 96 | 307 | 1555 | 4388 | 17753 |
| 9083 | 3090 | 64 | 155 | 794 | 2259 | 17771 |

- One code image, not eight microprograms: all 6195 MSCAL/MSCALF/MSCNT records carry the same `codehash`
  (FNV-1a of the 16 KB VU1 code memory at the call) = 0x97de35690434486e, so the code did not change in the window.
  The 8 MICRO records are the 8 MPG chunks of that image: dest 0x0000..0x3850 is contiguous (seven 2048-byte chunks of
  256 instructions, then an 80-byte tail; 0x3850 bytes = 1802 instructions). The image is reloaded 54 times in the
  6 vsyncs (MPG counts per vsync 48, 0, 64, 160, 96, 64).
- Entry points: MSCALF startpc 0x001C0 (697 calls) and 0x00000 (313); MSCNT resume 5185 (`startpc=resume`).
- RUN start PCs (all 6195 runs): 0x00000 313, 0x00110 313, 0x001C0 697, 0x00240 671, 0x006D0 52, 0x00D88 35,
  0x00FD0 1216, 0x01188 7, 0x01CB8 2891.
- DROPPED: 0 (the split-UNPACK and MPG drop paths were not hit in this window; they are untested).
- VU1 runs: 6195, all `end=end`; budget-exhausted: 0. EATAN ops executed: 266.
- XGKICK packets: 14762, 32..2416 bytes each.

## 6.x Extension (runmem, vi09) (2026-12-05)

**Env (new):** `PS2X_TRACE_VU_RUNMEM=1` (needs `PS2X_TRACE_VU=1`; same vsync window and `PS2X_TRACE_VU_DIR`).
- `VUTRACE RUNSTART vsync startpc vi09 vf01=x,y,z,w vf02=.. vf03=.. vf04=.. runmem=off:N:len|none` is emitted at each
  VU1 run start (`VU1Interpreter::run`, guarded by the same `traceVu` local). vf values use `%.9g`.
- The existing `VUTRACE RUN` record gains `vi09end=N` (VU1 integer register 9 at run end).
- `runmem.bin` (appended): VU1 data qw 0..127 (2048 bytes) at each run start, `off`/`len` in the RUNSTART record.

**Code:** `lib/ps2_vif1_interpreter.cpp` (RUNSTART writer, runmem blob, RUN signature), `lib/vu/ps2_vu1_core.cpp`
(two calls in `run()`). `register_functions.cpp` untouched.

**Checks:**
- Release build RC=0.
- Zero-cost (trace env unset, GL, no input script, `PS2X_FRAME_DUMP_EVERY=1`, `LIMIT=2001`, exit V 2100): frames
  F 0..2000 byte-identical to `build/native_ref/frames_boot` (0 mismatches of 2001); SAVE_OK before and after.
- Hook/offset self-check: all 3842 RUNSTART records have vf01..vf04 equal to runmem qw 84..87 (1344..1407 bytes)
  within relative 1e-8 (the %.9g rounding). So the hook reads the right state and the runmem offsets line up. The
  first runs of V 9120 show ±FLT_MAX in vf values; these are the stored values (they equal runmem), not a read error.

**Window choice (GS counts, `hr/vu_disc2_counts.txt`; same script; GS trace V 9080..9205, trace off, exit 9212):**
- Draws per vsync: 9080 9900 (first 3D), 9081..9083 17753..17771, 9090 17785, 9102 17777, 9112..9205 17769 constant
  with 16 texture bases from 9112 onward. No later jump in draw count or texture set up to 9205.
- Chosen: V 9120..9121 (first full static pair after 9112). Exit 9128 (TO+7). An earlier run with exit 9123 had V 9121
  truncated (17432 draws vs 17769 full); it is discarded.
- **Room NOT confirmed.** In V 9120..9121 there is no UNPACK with vn=2 vl=1 (V3-16), only S-8, V2-16, V3-32, V3-8, V4-32
  and V4-8 forms. The garage.md assumption (room = V3-16) therefore has no support in these windows or in V 9078..9083.
  The frames_garage PPMs (frames 09063, 09064, 09080, 09104; mapping frame = vsync - 16 from `garage_a1.err`, not
  verified for this set) show only the 2D HOME UI, with no visible 3D change, so the mapping or the 3D visibility is
  unresolved.

**Trace run** (`build/native_ref/vu_garage2/`, `hr/vu2.*`; not committed): script
`132:start:150,140:cross:150,145:cross:150,150:cross:150`, exit V 9128, `PS2X_TRACE_VU=1 FROM=9120 TO=9121 MEMSNAP=4
RUNMEM=1`, `PS2X_TRACE_GS=1 GS_FROM=9120 GS_TO=9121 DUMPTEX`. SAVE_OK before and after.
- Sizes: `vu_trace.txt` 8.5 MB (33576 lines), `xgkick.bin` 11.3 MB, `runmem.bin` 7.9 MB (3841 x 2048), `unpack.bin`
  1.8 MB, `memsnap.bin` 128 KB, 8 `micro_*.bin`, `gs_tex` 36 MB. The zero-cost frames `frames_zc` are 1.7 GB. Total
  about 1.8 GB.
- Trace-on vs off: GSTRACE draws per vsync 17769 (9120) and 17769 (9121) with trace on, equal to the trace-off
  discovery run.
- Per vsync: 9120 UNPACK 6501, MPG 160, MSCALF 314, MSCNT 1665, XGKICK 4825; 9121 UNPACK 6048, MPG 128, MSCALF 309,
  MSCNT 1554, XGKICK 4381. The earlier truncated run (exit 9123) differed by a few UNPACK records (6498 at 9120), not
  explained.
- Runs 3841, all `end=end`, budget-exhausted 0, EATAN 160, DROPPED 0; XGKICK packets 9206 (32..2416 bytes).
- Runs where vi09 changes between RUNSTART and RUN end: 365 of 3841.

**RUN start PC x vi09 (start value; count of runs)**:

| startpc | runs | vi09 (count) |
|---|---|---|
| 0x00000 | 193 | 17:4 18:8 80:8 2064:33 2065:8 2067:8 2075:4 2128:96 3088:16 3152:8 |
| 0x00110 | 192 | 2049:4 2064:32 2065:72 2067:16 2075:4 2128:64 |
| 0x001C0 | 430 | 17:12 18:16 80:8 2049:4 2064:38 2065:72 2067:16 2075:8 2128:128 3088:64 3152:64 |
| 0x00240 | 413 | 17:12 18:8 80:8 2049:4 2064:32 2065:72 2067:16 2075:4 2128:128 3088:64 3152:65 |
| 0x006D0 | 32 | 18:16 80:16 |
| 0x00D88 | 20 | 17:20 |
| 0x00FD0 | 748 | 2064:320 2065:172 2128:256 |
| 0x01188 | 4 | 2049:4 |
| 0x01CB8 | 1810 | 3088:740 3152:1070 |

**Open:** the room is still not located. Next step: find TOC 2858 vertex data in `unpack.bin`/`runmem.bin` (or confirm its
absence in a later window) before choosing a room window. The 9120..9121 trace is a static-scene reference only.

## 7. Why the GARAGE car is invisible in the oracle (2026-12-05)

Static analysis only (no oracle run, no source edit). Scratch scripts: `build/native_ref/re/carvis/` (`an*.py` GS trace stats, `replay.py` CPU-rule coverage/Z replay of
V 9120, `pk.py`/`dec.py` XGKICK payload decode, `d9120.pkl`). Data: `hr/vu2.err` (GSTRACE V 9120..9121), `vu_garage2/{vu_trace.txt,xgkick.bin,unpack.bin,runmem.bin}`,
`vu_garage/` (V 9078..9083).

**Verdict: the GS / GL backend is NOT the cause. The car has no on-screen geometry when it reaches the GS, because the object matrix the EE uploads to VU1 data qw 41..44 is
garbage, so the VU1 combined matrix (qw 84..87) is garbage and every vertex projects far off screen (or to one clamped point).**

FACT (GS stage, V 9120, draws 70..17484 = 17415 triangle draws, all n=3 batches):
- All 3D draws: `frame fbp=0 fbw=10 psm=0(CT32) fbmsk=0`, scissor 0..639 x 0..447, `ofx=27648 ofy=29192` (1728.0 / 1824.5), `zbuf zbp=140 zpsm=58 (Z16S) zmsk=0`,
  `test=0x50000` (ZTE=1, ZTST=GEQUAL, ATE=0), FST=0 (STQ). So frame, Z and test state are sane and the Z buffer sits right after the 640x448 frame (140 pages).
- Geometry: of 17415 draws, 10665 have all three vertices equal to raw XY=(0,0), Z=0 (ADC-only / zeroed slots); 6100 more have 3 identical vertices (zero area); 594 have
  2 distinct points; only 32 have 3 distinct points, and after replay only 21 triangles have area. XGKICK payloads agree (the GS vertices are what the VU sent): 2540 packets
  with nreg=3, 121890 vertices, 61648 non-zero, 37034 kicking; **0 of 61648 non-zero vertices fall inside the 640x448 screen**. Screen quantiles (x): median -632, p95 1960;
  (y): median -408, p95 1335; Z: median 16777152 (24-bit saturated), 99.9 % >= 16777055. Many vertices sit on XY clamp values (-1728 / +2367.9 = 16-bit limits) and one
  point (-632.19,-407.81,z 16777152) occurs 13772 times.
- Replay of the CPU backend rules (scissor, GEQUAL against a Z16S buffer initialised to 0, 24-bit Z masked to 16 bits on write; `replay.py`): the Z test rejects almost nothing
  (1881924 of 1882331 covered pixels pass). Z test, alpha test, FBMSK, FRAME psm are therefore not what hides the car. Side note: Z values are 24-bit range (up to 16777215)
  while the buffer is Z16S; CPU compares the raw value against the 16-bit stored value (`gs_cpu_backend.cpp:1216-1228`, write `:1311`), so the depth test is effectively
  "always pass" for Z > 65535. Hardware behaviour for this combination is unverified (GUESS irrelevant here, because the VU Z is garbage anyway).
- The only triangles that cover pixels are 4 huge ones (e.g. draw 11303: vertices (647,2219.5), (-740,887.5), (2128,-1824.5), z 7.99e6..16777215, prim 4, TME=0, ABE=1,
  alpha=0x44, rgbaq=(0,0,0,63)): they are the reflection-pass (ctxt 2 / 0x27C) triangles with a black, alpha 63 colour, and they cover about 268k of the 286k pixels.
  GUESS: this blends black at about 50 % over the whole 3D target, i.e. the dark grey gradient seen in the oracle frames.

FACT (EE -> VU1 input, the actual root, V 9120 and V 9078..9083):
- The UNPACK of 12 qw to VU1 data qw 41 (object matrix + clip matrices, `unpack.bin`, 193 times in V 9120) carries
  `(0, 0.195, 0, 8599538.0) (0,0,0,NaN) (0,0,0,10939556.0) (0,-0.318,0,14417242.0)` then rows with 1e7..1e38 and NaN. A model matrix must be (R|0) with w column (0,0,0,1);
  here the w column is 7-digit integers and NaN. In V 9078..9083 the same qw 41..44 are `(0,-0.009,0,10846082) (0,0,0,NaN) (0,0,0,10939556) (0,0.318,0,14417242)`, and one
  vsync (9081) has `(0,1052.5,0,4.77e10)`. View (qw 17..20) is only plausible in the translation row (-0.527, 0.059, 10.122, 1); rows 0..2 are not orthonormal
  ((1.111,0,0), (0.994,-0.111,-0.111), (-0.111,0.012,-0.994)). Projection (qw 21..24: 1080.3, 985.8, 2048, 2048, z row ~-160.9 / 32580) is sane.
- The VU1 product (qw 84..87, `vf01..vf04`) is accordingly `1.7e11, 1.8e11, 2.7e11, 8.7e7 / -FLT_MAX x4 / 2.2e11.. / 2.9e11..`, which clamps XY to 0 / 0xFFFF and Z to 0xFFFFFF.
- Why the earlier "VU1 verified correct" (7.6, 7.7) still holds: `replay`/`proto` prove the VU1 microcode semantics reproduce the oracle's vertices from the oracle's
  own data memory. They say nothing about whether the matrices are right. GARBAGE IN, faithful garbage out. (The proto "disc vertices + constant offset" checks of vertex
  data are still valid; the model-space vertices are fine, only the transform is not.)

GUESS (cause of the garbage object matrix, not located): the EE code that builds the model matrix (turntable rotation, FUN_003658D0 region, garage.md section 6) uses COP2 /
VU0 macro mode or FPU ops that the recompiler/oracle executes wrongly, or reads a field that the oracle left uninitialised. The 4th-column integers (10846082,
10939556, 14417242: all ~1e7 and constant across vsyncs) look like stale non-float data, the NaN at row 1 col 3 and the sane-looking 0.195 / -0.318 entries suggest a partially
filled 4x4. Needs the EE side (trace of the writer of the 12 qw source buffer, see "targeted run").

Not excluded (lower rank): composite order (7.4 says the 3D target is composited after the car) and GL/CPU coherency of the fallback path. I did not need them: the target
never contained a car. The 2D backdrop in `tex_tbp0_psm0_1024x512.png` having no car is consistent with this (FACT: no on-screen car pixels are produced).

**Consequences for using oracle pixels as reference**
- For GARAGE 3D the oracle pixels are NOT a reference for the car at all (no car). It is not a GS fidelity problem; the oracle's EE-side matrix input is broken
  in this scene. Anything the oracle's VU1 produced in the GARAGE (XY/Z of car vertices) is garbage-derived, even though ST, RGBA, model vertices, material/lighting setup (qw 0..12, 54..) are
  still valid data. Native work must take matrices from the game math (camera presets in garage.md 6), not from the oracle.
- The 2D parts of the GARAGE (menu, backdrop draws 40..47, bloom chain) are unaffected; the dark-grey darkening is an artefact of the garbage reflection triangles.
- Trust table (e) is still valid as stated for GS rasterisation. Add: for the GARAGE, oracle 3D pixels are unusable until the EE matrix problem is fixed; (a)/(c) "HIGH"
  trust applies to transport and VU execution of what it is given, not to the EE-produced matrix contents (see item (a)).

**Targeted run (one, if the cause must be pinned)**: PS2X_TRACE_CALLS on the writer of the 12-qw object matrix source (the buffer whose content is UNPACKed at VU1 qw 41) and
a RDRAM dump (`PS2X_DUMP_RDRAM_VSYNC=9120`, existing) plus the same garage script (`132:start:150,140:cross:150,145:cross:150,150:cross:150`, exit V 9128). Locate the
UNPACK source address via the VIF packet in `unpack.bin` (srcvec 12, vifcode 0x6c0c0029), then find which EE function stores it (watch that address) and compare
its COP2/FPU instruction sequence with the oracle implementation. Alternatively, run the same scene with PS2X_TRACE_VU on V 9078..9079 and diff qw 41..52 with a PCSX2 reference only if the user permits.

## 7.1 Source check (RDRAM vs UNPACK) (2026-12-05)

**Run:** `hr/src1.*` (`build/native_ref/vu_garage3/`), script `132:start:150,140:cross:150,145:cross:150,150:cross:150`, exit V 9122.
`PS2X_TRACE_VU=1 FROM=9120 TO=9120` (with `PS2X_TRACE_VU_FILE`/`_DIR` in vu_garage3), `PS2X_DUMP_RDRAM_VSYNC=9119,9120,9121`
(`vu_garage3/ram/rdram_v9119|9120|9121.bin`, 32 MB each), `PS2X_TRACE_DMASRC=1` with `PS2X_TRACE_GS_FROM=9120 TO=9120` (DMASRC
gate). No code change. SAVE_OK before and after. One run.

**Method:** the UNPACK record has no DMA address, so (1) the first three `vifcode=0x6c0c0029` UNPACK records in V 9120 (total 192,
payload inline hex) were searched byte-for-byte in the RDRAM dumps; (2) the DMASRC chain trace gives the source of the bytes.

**Result:**
- All three records carry the same 192 bytes. They are found exactly in dump 9120 and dump 9121 at `0x8bac80` (plus six other
  addresses with identical bytes: `0x8bb470, 0x8bb6e0, 0x8bb950, 0x8bbcc0, 0x8bbed0, 0x8bc2a0`). They are NOT in dump 9119.
- DMA source (VIF1, channel 1, chain mode, V 9120): tag `0x8bac70` is id=2 (NEXT: data = tag+16, 13 qw, next tag = addr field
  `0x8bad50`). Its data is EE `0x8bac80..0x8bad4f`, and the first 12 qw (`0x8bac80..0x8bad3f`) are the UNPACK payload.
  Note: in the DMASRC line the `addr=` of a NEXT tag is the next tag address, not the data address.
- Other identical copies (e.g. at `0x8bb470`) are the same object matrix repeated. Which of the 7 addresses each of the 3 UNPACK
  records came from was not separated (the bytes are identical, so it does not change the verdict).
- Byte compare: **SAME** (192 of 192 bytes, all three records).

**Timing caveat:** dump N is taken right after vblank N, the same counter as the `vsync=N` trace label. The DMA runs inside window 9120.
The bytes are equal at the window start (dump 9120) and the window end (dump 9121) and absent at 9119, so they were written before
the window and not changed during it. No double-buffer reuse was observed in this window. Dumps are not per-DMA snapshots, so a
write-and-revert inside the window cannot be excluded by this method (not observed).

**Conclusion: SAME.** The garbage object matrix (qw 41.., e.g. `(0,0.195,0,8599538)`, `(0,0,0,NaN)`) is already in EE RAM when the DMA
runs. The DMA/VIF1 path copies it faithfully. So the defect is EE-side (the game code that builds the matrix runs wrongly in the
oracle, or reads an uninitialised input), not in DMA/VIF.

**Consequences:**
- Trust (a) rating CONFIRMED (transport is faithful). The VU1 inputs built by the EE are NOT TRUSTED for GARAGE until the EE side is fixed.
- Next step (not run here): find the EE store that writes the 192-byte object matrix at `0x8bac80` (watchpoint or TRACE_CALLS on the
  writer), then compare its COP2/FPU sequence with the oracle implementation.

## 8. Fix: wrong sceVu0ecossin stub and VU1 JR reading a stale vi

Two oracle emulation bugs were found and fixed (changes under `PS2Recomp/ps2xRuntime/src/lib/`).

**Cause 1 (EE matrices, section 7):** `Kernel/Stubs/VU.cpp`, `ps2_stubs::sceVu0ecossin` (guest 0x141660). The stub treated it as
`(a0*, f12)` and wrote {cos, sin, 0, 0} to memory. The original is an internal register-ABI routine (input vf6.x, a3 = sign flag,
coefficients at 0x395600, output vf4 = (sin, cos, 0, 0), vf5 = 0, Q = sqrt|1 - sin^2|). Every EE-built rotation matrix
(RotMatrixX/Y/Z -> 0x141790/141870/141950) was therefore garbage, including the object and wheel matrices. Evidence: PS2X_TRACE_CALLS +
PS2X_TRACE_MAT showed cos(2 deg)=0.99939 landing in element 0 and denormal-looking elements. Fix: lane-exact transcription of
0x141660..0x1416CC (reads the coefficient table from guest memory, updates vf4..vf8 and Q).

**Cause 2 (VU1 JR):** `vu/ps2_vu1_lower.cpp` JR/JALR (~line 287/297) used `readBranchVi()`, which returns the pre-write value of a vi
register written by the previous instruction (the backup models the integer-branch hazard for conditional branches). The VU1 microcode
dispatch at 0x300..0x320 is `IADDIU vi05,vi00,14; IAND vi05,vi05,vi03; IADDIU vi05,vi05,34; JR vi05`, i.e. the register is written by the
instruction right before the JR. With the stale value the JR went to 6*8 = 0x30 (the setup program, which then fell into 0x110 with
vf01..04 ~ 0), giving ~21 huge black blend triangles (area up to 5.4M px). Fix: use `m_state.vi[is]`.
Justification beyond "GARAGE works": (1) the intended target is 34 + (14 & vi03) = 34..48 -> 0x110..0x180, exactly the branch table at
0x110; the stale value (vi05 after the IAND, 0..14, here 6) points into unrelated setup code, so the author clearly relies on the fresh
value; (2) this is the standard IADDIU/JR jump-table idiom; (3) readBranchVi was NOT changed for IBEQ/IBNE/IBLTZ/IBGTZ/IBLEZ/IBGEZ, so
the conditional-branch hazard model is untouched (2D identity unchanged). I could not check a hardware document or PCSX2 source here
(PCSX2_ref is binary only), so "real VU1 JR/JALR read the current vi" rests on (1)-(3), not on a primary source; a JR-specific
old-value rule, if it exists, would make this microcode jump into setup code on real hardware.

**Verification:**
- 2D identity (GL backend): F7850..7905 vs frames_title 56/56, F8745..8830 vs frames_home 86/86. F0..2000 vs frames_boot 2001/2001
  (tracing off). SAVE_OK before and after every run.
- GARAGE draws at V9115: all vertices of 6489 car-target triangles on screen (5008 with area > 0.5 px), 0 triangles above 20000 px
  (before: ~21 up to 5.4M px). Wheel matrices uploaded to qw41 are distinct and sane.
- PNGs: build/native_ref/garage_fixed/fixed_frame_{9090,9110,9125}.png.
- Car region (rows 120..420, cols 60..580) of F9125 vs old F12010: mean abs diff 2.9 (outside 0.17), 273 px > 60.

**Status / left:** the huge-black-triangle darkening is gone and the VU1 now receives sane matrices, but the presented GARAGE frame
still shows no obvious car body in the centre (composite draws at fbp=15744/8960 with alpha 0x48/0x8000000048 and GEQUAL Z follow the
3D pass; their effect on the car was not analysed). Wheels: matrices sane; their on-screen result is unconfirmed for the same reason.
Trace-only additions (off by default): PS2X_TRACE_MAT, PS2X_TRACE_VU_PC, RUNEND vf01..04 line, scratchpad TRACE_WATCH.

### 8.1 Follow-up: the car IS in the presented frames; GARAGE slowness

The earlier statement "no car in the centre" was wrong (it came from a coarse brightness map). Counting yellow-green car-body pixels
(g>120, r>90, b<90, g>=r-30): F9080 248, F9090 2005, F9100 10712, F9110 10973, F9120 11194; later frames (separate run, every 100th
dump) F9200..F10700 5400..11600. The frame dump path (`debugDumpPresentedFrame`, gs_cpu_backend.cpp:535) dumps the presented pixels and
is fine; no dump bug exists. The F9125 frame I analysed earlier is a transition frame (800 px). Frames are build/native_ref/garage_fixed/
fixed2_{9100,9110,9120}.png (static GARAGE, F9100..9120 of run fix10). The user's live window agrees (car, livery, wing, wheels).

Verification after the final code (no code change since commit 5c22c5a): F0..2000 vs frames_boot 2001/2001, F7850..7905 vs frames_title
56/56, F8745..8830 vs frames_home 86/86 (runs fix13/fix10), SAVE_OK before and after every run (fix10..fix15).

**Known issue (performance, not fixed):** GARAGE runs at ~2.9 fps because most draws take the CPU rasteriser. PS2X_GS_GL_STATS in GARAGE
(F9125, gl backend) prints `[GS-GL-FALLBACK] stq=160154 atezw=3352 gpu=85150 cpu=163506 total=248656` (cumulative counters): the reject
reason is `stq` (perspective-textured STQ prims, the car) plus a few `atezw` (alpha-test with Z write); every other reject is 0.
The 3D pass issues ~17k draws per vsync, so ~2/3 of all draws go through the CPU path (gs_gl_backend.cpp GpuReject::stq).

## 9. GL path for STQ and ATE+Z draws

Goal: stop the oracle's GL backend from sending GARAGE's perspective-textured (STQ) triangles and ATE+Z draws to the CPU rasteriser.
Code: `PS2Recomp/ps2xRuntime/src/lib/gs/gs_gl_backend.cpp` (no PCSX2 code was adapted; the shader mirrors `DrawTriangle()` / `SampleTexture()` of `gs_cpu_backend.cpp`).

**Design**
- STQ triangles (`TextureSupported`): `GpuReject::Stq` now applies only to STQ sprites (kept on the CPU). The textured vertex stream gets a 15th flat record (`location 15`, `aQ`/`vQ`: Q0,Q1,Q2 and an STQ flag, set in `AppendTexturedTriangle`); records 5/6 carry S,T instead of U,V. The fragment shader interpolates S,T,Q linearly with the existing w0/w1/w2, then does what `SampleTexture()` does: `invQ = 1/(|q|>1e-8 ? q : 1)`, `u = s*invQ*texW`, `v = t*invQ*texH`, then the unchanged point/bilinear sampling (point truncates, as the CPU). The division is made IEEE-exact with one `fma` Newton step (plain GPU `/` gave 1 LSB differences on 1-8 pixels per frame).
- `SampledTexels()` returns a conservative rectangle for STQ (whole texture / region) for the overlap and sample-copy logic.
- ATE+Z (`ClassifyGpuDraw`): AFAIL=KEEP is handled by the shader `discard` (no colour, no Z, no stencil mark). ATST=NEVER with AFAIL=FB_ONLY is "colour only, depth tested, never writes Z": the draw is classified with `zWrite=false` and the alpha uniformity test is skipped (this was the GARAGE `untex_alpha` and most `atezw` cases: test=0x51001, tristrip, ABE, ZTST=GEQUAL). Other ATE+Z cases (FB_ONLY/ZB_ONLY/RGB_ONLY with a real alpha comparison) still reject as `atezw`.
- NEVER + RGB_ONLY (sprites, test=0x33001) was also tried on the GPU (env `PS2X_GS_GL_NEVER=3`) but gave visible differences (59 px at F9080, growing to PSNR 35 dB), cause not found, so it stays on the CPU (default `PS2X_GS_GL_NEVER=1`).
- Debug/measurement switches: `PS2X_GS_GL_STQ_CPU=1` (old behaviour for STQ and ATE+Z), `PS2X_GS_GL_NEVER` (bit0 FB_ONLY, bit1 RGB_ONLY), `[GS-GL-ATEZ]` log of the first ATE+Z rejects with stats on, `PS2X_FRAME_DUMP_FROM=n` in `gs_cpu_backend.cpp` (frame dump lower bound).

**Gates** (script `132:start:150,140:cross:150,145:cross:150,150:cross:150`, SAVE_OK before and after every run)
- 2D identity (frames_boot/title/home): SKIPPED at the user's request.
- CPU rasteriser vs old GL fallback, F9080..9192: 0 differing pixels (references `build/native_ref/frames_garage3d_cpu`, `frames_garage3d_glfb`; the CPU run ends at F9192 because of its exit vsync).
- New GL path vs CPU, F9080..9192: 0 differing pixels in every frame (PSNR infinite); F9193..9199 exist only for GL. Without the fma division step: 1-8 px per frame, max abs diff 2.
- Shadow check (`PS2X_GS_GL_SHADOW=1`, whole VRAM compared every vsync, to V9135): 0 mismatching words in 9167 compares.
- Fallback stats (cumulative to V9215): before `stq=142400 atezw=2160 gpu=74519 cpu=144560`; after `stq=0 atezw=20 untex_alpha=0 gpu=369366 cpu=20`.
- PNGs (CPU | GL | diff x64): `build/native_ref/garage_gl/cmp_9110.png`, `cmp_9150.png`, `cmp_9192.png`.

**Speed** (live, no dumps, `PS2X_FPS_LOG=1`, GARAGE static, window of the [FPS] log): before game 1.9-2.9 fps (mean about 2.4), host about 11-12 fps; after game 3.8-3.99 fps, host about 11 fps; process CPU about 1.24 cores after (the before CPU figure was not captured). So about 1.6x, not the order of magnitude hoped for: the remaining cost is no longer the rasteriser. GL stats per 5 s window after the change: depth upload `UploadDepth` n=55k / 430 ms, `ReadCpuFallbackDraw` (the remaining CPU draws, before the NEVER/FB_ONLY case was moved) 880 ms, `DepthResolve` 330 ms, `PresenterPresent` 310 ms, `UploadFull` 150 ms; the rest is EE/VU1 emulation. Not tuned here by instruction.

**Remaining fallbacks:** STQ sprites, NEVER+RGB_ONLY with Z write (20 draws to V9215), FB_ONLY/ZB_ONLY/RGB_ONLY with a real alpha comparison.

## 10. GARAGE speed: depth path

Result: **no code change.** The depth path costs real GPU/readback time, but it runs on the GS thread and is not what limits the GARAGE frame rate. The limit is the EE thread (EE code plus VU1 emulation).

**Fast script to GARAGE** (units of 60 vsync): `20:start:150,26:cross:150,31:cross:150,34:cross:150`, run with `build/native_ref/hr/run2.sh name "<script>" exit_vsync`.
Timeline (checked with PS2X_TRACE_WATCH='*4FEB98+1C' and PS2X_TRACE_CALLS): Start at V1200 during 00_OP -> mode select; cross V1560 (CONQUEST) -> sub menu; cross V1860 (CONTINUE) -> HOME: screen id 0x0D at V1900, HOME ctor 247C90 at V1910 (input unlocks about V1977); cross V2040 (GARAGE) -> screen id 0x0A at V2080, GARAGE ctor 273FF0 at V2093. Frame index = vsync - 13. Car body pixels (yellow-green count): F2100 0, F2120 248, F2130 2005, F2140 10712, F2160 11194, F2200 11474, F2220 11522, so the car is static from about F2140 (V2153). Whole path to V2300 takes about 80 s wall clock. The script never presses cross on GO DAY TIME / END GAME.

**Measurements** (static GARAGE, V2150..3300, same script, PS2X_FPS_LOG=1; "game fps" = emulated vsync per second)

| Configuration | game fps | host fps | process CPU |
|---|---|---|---|
| GL backend, GS thread (default) | 3.65-4.9, mean about 3.9 | about 12 | 1.16 cores (EE thread 1.0, GS thread about 0.09, presenter/others about 0.05) |
| GL backend, `PS2X_GS_THREAD=0` (GS inline on the EE thread) | about 3.2 (2.85-3.85) | about 12.5 | n/a |
| **CPU rasteriser** (`PS2X_GS_BACKEND=cpu`) | 3.64-3.98 | about 11.9 | n/a |

GL stats for a 5 s window (about 20 game frames, `PS2X_GS_GL_STATS=1`): ReadbackTotal 500 ms (ReadTargetSwitch 390 ms of it, ReadDepthPrepare 44 ms), DepthResolve 140 calls / 515 ms, UploadDepth 6400 calls (64 rows each) / 54 ms, UploadFull 60 / 21 ms, PresenterPresent 17 ms, SubmitFlush 50 ms. The depth upload count (about 320 per game frame) is small and cheap in time (54 ms, about 1 %); the expensive part is DepthResolve/ReadTargetSwitch, a synchronous glReadPixels stall on the GS thread (3.7 ms each). 140 resolves per 5 s is about 7 per game frame, which matches the target switches of the 3D pass (GARAGE renders to several off-screen targets, then composites).

**Why it is not worth tuning now**
- The CPU rasteriser gives the same game fps (3.6-4.0) as the GL backend. So at this point the GS backend is not the bottleneck at all; even a free GS would not raise the frame rate.
- The GS thread is idle most of the time (0.09 core). Its 1.1 s of instrumented time per 5 s is mostly waiting for the GPU, hidden behind the EE thread (vsync-ahead 2).
- Serialising the GS onto the EE thread (`PS2X_GS_THREAD=0`) costs only about 50 ms per vsync (3.9 -> 3.2 fps); that is the upper bound of what any GS-side work (depth path included) could return, and the threaded default already hides it.
- The EE thread is at 1.0 core: EE code plus VU1 microcode emulation producing about 18k draws per vsync (about 65k draws/s at 3.9 fps, about 14 us per draw). That is what dominates; not tuned here by instruction.

**Design notes for later** (if the GS side ever matters, e.g. on a slower machine or with a faster EE): keep the depth buffer GPU-resident and download only when a CPU fallback draw or a texture read overlaps the Z pages (PCSX2 GSTextureCache model; none of its code was used). The existing lazy path (`PS2X_GS_GL_LAZY_Z`, `FlushParkedDepth`) already defers resolves to the pages that are consumed; the remaining resolves in GARAGE come from the 20 NEVER+RGB_ONLY ATE+Z CPU draws per 5 s (ReadCpuFallbackDraw, ReadDepthPrepare 40 per window) and from the target-switch parking.

**Reference** (taken before any change, for future gates): `build/native_ref/frames_garage3d_cpu_fast/` = CPU rasteriser dump F2100..2220 (every frame, 135 files incl. a few beyond 2220), same script, exit vsync 2240. SAVE_OK before/after every run (gs0..gs6).

## 11. Fixed-oracle GARAGE transform and lighting (2026-12-06)

Source: `build/native_ref/trace_garage_gt1/` (fixed oracle, static GARAGE, V 2160..2161, `PS2X_TRACE_VU_RUNMEM=1`; 1932 complete VU1 runs, 4734 XGKICK
packets, the same microcode image hash 0x97de35690434486e as sections 6/7). Tool: `native/tools/match_vu_gt.py` (read-only; sub-commands `passes`, `mats`, `order`,
`match`, `light`, `refl`, `wheels`; each runs in a few seconds, no VU interpreter needed: the trace now carries vf01..04 at the end of every run and qw 0..127 at the start).
Large outputs (order of all runs, materials, wheel ring tables, match table) are in `build/native_ref/garage_vu/` (untracked). All statements are FACT (checked
numerically against the oracle's XGKICK packets) unless marked GUESS. Everything here supersedes the "garbage matrix" parts of garage.md 7.6..7.8.

### 11.1 What the VU1 does per object (matrix facts)
- Screen matrix of every run: `S = Obj(qw 41..44) x View(qw 17..20) x Proj(qw 21..24)` (row vectors, `[x y z 1] S`). Checked on all 1932 runs: vf01..04 at the end of the run
  == qw 84..87 at the next run start == the product, relative error < 1e-4 (the setup program 0x000 builds it: qw 92..95 = Obj x View, qw 84..87 = that x Proj,
  qw 88..90 = Obj-rotation x LightMatrix). The EE uploads qw 41..52 (12 qw) before every setup (MSCAL 0): qw 41..44 = Obj, qw 45..48 = Obj x qw 25..28 (view x clip
  projection, used only for CLIP), qw 49..52 = the same with x scaled 6.25 and y scaled 8.93 (guard band for the bbox cull at 0x2FF8). Native does not need qw 45..52.
- **View** (qw 17..20, constant): rows (1,0,0) (0,-0.993786,-0.111304) (0,0.111304,-0.993786), translation (0,0.526707,10.121516). Decomposed: eye (0, 1.65, 10.0),
  looking along (0,-0.1113,-0.9938) (pitch 6.39 deg down), i.e. the target (0, 0.53, 0) at distance 10.063: **identical to garage preset A** (garage.md 6). View-Y points
  down on screen (det +1 because Z is flipped as well).
- **Projection** (qw 21..24): fx = 1080.3018 (= 320 / tan 16.5 deg, horizontal FOV 33 deg for 640 px), fy = 985.7753 (= fx x 0.9125), centre term (2048, 2048) which with the GS
  XYOFFSET (OFX 27648, OFY 29184 = 1728, 1824 in pixels) is the screen centre (320, 224). `xs = 320 + fx x/z`, `ys = 224 + fy y/z` with (x,y,z) in view space, z = depth.
  Depth: `Zgs = trunc(16 (Zs + Zo / z))`, upright passes **Zs = -63.0631, Zo = 32531.53**, mirror pass **Zs = -160.9023, Zo = 32580.45** (the reflection is pushed back in depth).
  The microcode divides with Q = 1/W (W = view z), FTOI4 truncates toward zero, fog F is always 255 in this scene (all 120450 vertices).
- **Object matrices** (frame of V 2161, car yaw theta = 11.5314 deg; Ry rows `(c,0,s) (0,1,0) (-s,0,c)`, row vectors, no scale anywhere: all rows have norm 1.0):
  | draw | upright pass `p' = ...` | mirror pass |
  |---|---|---|
  | body (all body meshes, shared 2479/6, 2180) | `p Ry(theta) + (0, 0.3179, 0)` | `M_upright x diag(1,-1,1)`: Y row/column and translation y negated (world reflection about y = 0) |
  | shadow (2479/0, 61 vertices, program 2075) | `p Ry(theta)` with the Y row = 0, translation `(0, 0.01, 0)` (flatten onto the floor) | not drawn |
  | wheel, hub h = (hx, 0.3179, hz) in car space (before yaw) | `((p [F]) Rx(camber) Ry(toe)) Ry(theta) + h Ry(theta)` | same x diag(1,-1,1) |
  F = diag(-1,1,-1) (180 deg about Y) is applied first for the rim 2582/0 of the z > 0 wheels (the z < 0 wheels draw the same rim mesh without F); the tyres use side specific meshes (2578/0, 2579/0 for z < 0 and 2578/1, 2579/1 for z > 0).
  `Rx(a)` rows `(1,0,0) (0,cos a, sin a) (0,-sin a, cos a)`. Reconstruction error of all 7 distinct wheel matrices < 2.1e-6 (`match_vu_gt.py wheels`).
  | wheel | hub in car space (x, y, z) | camber a | toe |
  |---|---|---|---|
  | rear, z < 0 / z > 0 (x = +1.2) | (+1.2000, 0.3179, -/+0.7350) | +2.0001 / -2.0001 deg | 0 |
  | front, z < 0 / z > 0 (x = -1.2) | (-1.2000, 0.3179, -/+0.7550) | +3.4166 / -3.4166 deg | +0.0684 / -0.0684 deg |
  The nose is at -x (front wheels carry the larger camber; body bbox x -2.33..2.23). There is **no wheel spin and no steering** in the static GARAGE (rotation about the axle
  z is exactly 0, toe 0.07 deg only, constant). Hub height 0.3179 = the tyre outer radius after the EE tyre rewrite (11.5), it is the only Y translation of every object.
- **Y offset**: still in the vertex data, not in the matrix. Body packages (2474, 2475, 2479, 2180) arrive with `y_disc - 0.17556345` (float32, same for all matched body batches);
  wheel rim / small wheel parts of 2582/0 with `z_disc - 0.0635` (exactly 0.0635f); 2576 parts 0. Net world height of the body: `y_disc + 0.3179 - 0.17556345 = y_disc + 0.14233655`.
  Neither +/- 0.17556345f nor +/- 0.3179f, 0.0635f, 0.735f, 0.755f occurs as a float32 literal in the game ELF, and 0.3179f occurs only 7 times in BUILD.DAT, never next to 0.735f / 0.755f (so the per-car wheel record was not located; open, 11.5). Matrix translation 0.3179 is the same number as the tyre radius.
- **Turntable**: theta is the same for all passes of one frame and changes every frame: 11.2305 deg (frame ending in V 2160), 11.5314 deg (V 2161), 11.8299 deg (next):
  step +0.3010, +0.2984 deg per frame (about 0.30 deg; the step is not an exact constant: the game's sin/cos routine is a polynomial, theta here is atan2 of its output). The
  0.5 deg per FUN_003658D0 call of garage.md 11 therefore does NOT equal the per-frame step seen here (one frame per vsync, 11.6), GUESS: the call count per frame is 0.6 on average or the step is scaled.

### 11.2 Passes, order, LOD (Q2, Q5)
One car frame = 966 VU1 runs = three passes in this order (runs 928..1383, 1384..1387, 1388..1893 of the trace):
1. **Reflection pass** (mirror matrices, qw 10 Y row of the light matrix negated, winding sign qw 32.y = -1, depth constants of 11.1): 24 setups. Draws the **LOD1** package
   2475 for the lit parts (mesh 0 lit/textured/alpha subs, 11, 13, 14, 15) and the wheels/tyres (same packages as upright), plus **LOD0** 2474 for mesh 0 sub 0x100013 and
   mesh 15 sub 0x100013 (program 2067, alpha, unlit), mesh 7 and mesh 8 (program 2128, textured glass). Mesh 12 (interior, programs 2049/2065) and the shadow are not drawn.
2. **Shadow**: 1 setup, program 2075 (vi09 0x81B), prim 0x6C, mesh 2479/0, material qw54 = (1,1,1,0.8).
3. **Upright car**: 25 setups. **LOD0** 2474 everywhere (2180/0 once), shared 2479/6, then the 4 wheels.
So LOD is chosen **per pass** (reflection = LOD1 for the lit sub-meshes, LOD0 for the unlit alpha/glass sub-meshes that LOD1 would repeat), not per batch and not per frame;
LOD1 has the same 11 meshes / sub flags as LOD0 (2475 vs 2474: mesh 0 4670 vs 5917 vertices).
Per object the draw order is: body big lit sub-meshes first (program 3152 = textured lit + reflection, 3088 = untextured lit + reflection), then the unlit/alpha subs (2067, 2065),
mesh 8/7 glass (2128), 14 (3152), 12 interior (2049/2065), 11/13 alpha (3088 prim 6C), 15, shared 2479/6 (2065, 2066), then per wheel: 2576 parts (2128), tyre 2578 (2065, 2128),
2579 (2065, 3152, 2128), rim 2582/0 (2066/2064, 2065, 3088, 2128). Order of all 1932 runs: `build/native_ref/garage_vu/order.txt` (`match_vu_gt.py order`).

### 11.3 Lighting and colour (Q3), verified on every vertex
Constants of the scene (identical in both passes unless noted): qw 5, 6 = light colours (0.5,0.5,0.5), qw 7 = third light colour 0 (unused), qw 8 = ambient (0.53,0.53,0.53,1),
light matrix qw 9..11 (columns = unit directions TOWARD the light, world, Y up): L0 = (0.169031, 0.845154, 0.507093), L1 = (-0.309426, 0.928279, -0.206284), L2 = (0,0,-1);
these are the game's (-20,-100,-60), (30,-90,20), (0,0,10) normalised and negated. The mirror pass uses qw 10 (the Y row) negated, which together with the mirrored object matrix gives
**the same light values as the upright pass**: a native renderer can light in the upright car frame and reflect afterwards. In the setup program qw 88..90 = Obj-rotation x LightMatrix, so in the
vertex loop `d = max(n_world . L_j, 0)` with `n_world = (n_xyz / 127) x Rot(Obj)` (row vector; n = signed bytes, not renormalised, factor 0.00787402f).
vi09 (qw 53.x, the program selector the EE sets per draw) bits used here: 0x800 table dispatch, 0x400 lit-by-normal + reflection program (0x16A8/0x1CB8: 3088, 3152), bits 0..2 = 0 or 2: lit
and vertex-colour program (0xDA8/0xFD0: 2064, 2066, 2128), 1 or 3: unlit vertex-colour program (0x700/0x8C0/0xA30: 2049, 2065, 2067, 2075), 0x40: material scale 128.01 instead of 255,
0x10: selects the second loop copy. The GS prim comes from the EE tag (qw 59/60/62): 0x2C untextured Gouraud + fog, 0x3C + TME, 0x6C + ABE, 0x27C reflection pass.
Per-draw material (EE, qw 53/54/56/57/58): `m = qw54` (rgb scalar: 0, 0.0784 (20/255), 0.15, 0.4902 (125/255), 0.8627 (220/255), 1.0; alpha 1, 0.8, 0.6667, 0.8627), `qw56` ambient
factor (1.0; 0.5 for 2576/56 and the 12 unmatched wheel vertices), reflection strength `qw53.w` (0, 0.3765, 0.3922, 0.6667), `qw57 = (1,1)`, `qw58 = (0.5,0.5)` (reflection UV offset / scale),
`qw218 = (255,255,255,128)` or, with vi09 & 0x40, `(128.01,128.01,128.01,128)` (built by the begin program at 0x1C0 from qw 1 = (255,255,255,128)); `qw219 = qw56 x qw8` is unused by the loops listed here.
Per vertex (A = qw8 x qw56, C0 = C1 = 0.5, MINI against qw1 = (255,255,255,128), FTOI0 = truncation toward zero, result is the GS colour byte where 128 = 1.0):
```
light  = A + 0.5*d0 + 0.5*d1                       (d2 term has colour 0)
3088/3152 (0x16A8, lit by normal, no vertex colour):  rgba = min(qw1, trunc(light * qw218 * qw54))       (alpha lane: 1.0 * 128 * qw54.w)
2064/2066/2128 (0xDA8, lit x vertex colour):          rgba = min(qw1, trunc(light * (vcol * qw218/255 * qw54)))   (vcol = V4-8 RGBA bytes of the batch)
2049/2065/2067/2075 (0x700, unlit vertex colour):     rgba = trunc(vcol * qw218/255 * qw54)                (no clamp, no light)
```
RGBA is **byte exact** (0 difference, double precision math then trunc) on all 74174 vertices of all lit/vertex colour packets in the window (families 3088 19.1 k, 3152 27.2 k, 2064/2066/2128 19.4 k,
2049/2065/2067/2075 8.5 k; mirror and upright), `match_vu_gt.py light`. The V4-8 colour lane LSB of the 0x700 family (G) and the Y LSB of the position (0x16A8, 0xDA8 families) are the
strip flag consumed by the VU (a native decoder takes the strip structure from the decoded flags and uses vcol as is; the G LSB changes the colour by 1/255 only).
**Reflection packet (prim 0x27C, ctx 2), programs 3088/3152 only, 0x1B48..0x1CA0** (position, Q and XYZF are copied from the lit packet):
```
vn = (n_xyz / 127) x Rot(Obj x View)        (qw 92..94 rows; the model-view rotation)
e  = vn + (qw57.x, qw57.y, 1)
ST = ( e.x * qw58.x * Q , e.y * qw58.y * Q , Q )     -> u = 0.5 (vn.x + 1), v = 0.5 (vn.y + 1) in the 256x256 reflection map (garage.md 7.4, tbp 8960)
rgb = min(255, trunc(128.01 * (1 + 2 e.z^2)))        (128 at e.z = 0, 255 from e.z >= 0.705: grazing normals get a bright edge)
a   = trunc(128 * qw53.w)                            (0, 48, 50, 85)
```
Exact: RGBA 0 difference on all 46276 reflection vertices (128 distinct rgb values, not saturated), ST error 2.1e-7 of Q. The blend (ALPHA_2 / TEST_2, prim bit ABE) is GS state
sent by the EE in the A+D packets (qw 3 / qw 64); see garage_render.md for the GS draw analysis; the VU side only supplies the colour and alpha above.
Conclusion for the shader: lighting is plain Lambert (2 lights), no specular, no per-vertex normal renormalisation, no fog, clamp at 255 (= 2.0 with the GS modulate), done in object/world space.

### 11.4 Plain float transform vs the oracle's XGKICK vertices (Q4), `match_vu_gt.py match`
Method: for each run with a lit packet (prim 0x2C/0x3C/0x6C) whose vertex count equals the batch count (no run needed the clipper), project the **disc** vertices (kaido_model.py, TOC
2474/2475/2479/2180/2576..2582) plus the class offset of 11.1 with `S` from vf01..04 at the end of the run: `X = [p 1] S`, `q = 1/W`, `trunc(16 X q)`; ST = (u/4096 q, v/4096 q, q).
**Meaningful** = not ADC, on screen (x/16-1728 in 0..640, y/16-1824 in 0..448), not at the XY clamp, Z < 16777000, W > 0. With the fixed oracle **every non-ADC vertex is meaningful**
(22473 of 22473; before the fix 0 of 20182 in the four meshes of garage.md 7.8). Differences in GS units (1/16 pixel for XY):
| mesh (pass) | drawn | meaningful | max dXY | max dZ | max dST / Q | max dRGBA |
|---|---|---|---|---|---|---|
| 2474/0 upright (body, 244 batches) | 3822 | 3822 | 1 | 1 | 1.3e-7 | 0 |
| 2474/11, 12, 13, 14, 15 upright | 196, 474, 241, 518, 332 | all | 1 | 1 | <= 1.3e-7 | 0 |
| 2474/8 (glass) up / mirror | 82 / 48 | all | 1 / 0 | 0 / 1 | 1.2e-7 | 0 |
| 2475/0 mirror (192 batches) | 2176 | 2176 | 1 | 1 | 1.3e-7 | 0 |
| 2475/11, 13, 14, 15 mirror | 96, 120, 394, 190 | all | <= 1 | <= 1 | <= 1.3e-7 | 0 |
| 2479/0 shadow, 2479/6 shared, 2180/0 | 110, 112 + 112, 36 | all | 0 | <= 1 | 0 | 0 |
| 2576/56 wheel part (up / mirror) | 8 / 8 | all | 0 | 0 | 6.5e-8 | 0 |
| 2582/0 rim, class same+offset (up + mirror, 120 batches each) | 1772 + 1772 | all | 1 | 1 | 1.1e-7 | 0 |
| 2474/7, 2474/15 mirror, 2576/13, 2576/14 | 0 | 0 | - | - | - | 0 (4-vertex batches, no triangle) |
| **tyres 2578/0,1 and 2579/0,1, rim 2582/0 (class transformed)** with the traced (EE-rewritten) vertices | 2.0k + 6.2k | all | 1 | 1 | 1.4e-7 | 0 |
Attributes: for all 938 same+offset batches the disc UV (int16), normals (int8) and S-8 flag bytes are byte-identical to the traced UNPACK lanes (`kaido_model.py` does not decode V4-8; the vertex colour of the vcol families was therefore checked on the traced lanes only, the C++ `model_pkg` decoder carries it). For the 656 transformed tyre/rim batches UV and flags are identical but **the normals are rewritten too**: in 288 of 528 batches (2578/0,1, 2582/0) they differ from the disc by up to +-2/127 per component (e.g. (-9,-71,-104) -> (-9,-69,-106)), consistent with a recomputed normal for the new profile; their effect on the colour is below 1/64. So dST and dRGBA in the table use the traced (equal to disc) lanes.
Result: **disc vertices + the constant offset + one 4x4 float matrix reproduce the oracle's vertices within 1 unit (1/16 pixel) in XY and Z, ST within 1.4e-7 of Q and RGBA exactly, for the
car body (both LODs), shared parts, shadow, glass and the non-rewritten wheel parts.** `1 unit` is the rounding of FTOI4 (the microcode truncates, numpy uses double math).
**Matrix rebuilt from the 11.1 parameters** (`match_vu_gt.py match --matrix param`: float32 `Obj(theta, hub, camber, toe, flip, mirror) x View(preset A eye/target) x Proj(fx, fy, 2048, Zs, Zo)`, theta from the uploaded body matrix, constants rounded as in 11.1): body, shared, shadow, glass and the 2582/0 rim: dXY <= 2, dZ <= 1 .. 10; wheel parts and tyres: dXY <= 3, dZ <= 12 (camber / toe rounded to 4 decimals, so 1/5000 rad of tilt is visible as 3 units at the rim). That is 3/16 px: the parameter list of 11.8 is sufficient for the placement.
Total 22473 compared vertices; no packet had a vertex count different from its batch count (0 of 1594 batches rebuilt by the clipper at 0x2360), every `dXY` <= 1, every `dZ` <= 1. The 56 hub-axis vertices (x = y = 0) of garage.md 7.7 project like all others (dXY 0).

### 11.5 Wheels: the EE tyre rewrite is still present (Q4)
The traced batches of the tyre packages 2578 / 2579 (mesh 0 and 1) and 23 batches of the rim 2582/0 (59 distinct batches as in garage.md 7.7) are **not** the disc vertices: `match_vu_gt.py match`
column dXY(disc) = 91..255 (6..16 px) if the disc vertices are projected instead. With the traced vertices the same matrix matches to 1 unit, so the vertex rewrite is the only
difference between native and oracle for wheels. What the rewrite is (all from `wheel_map.txt`, derived from game data, not tracked):
- It is a function of the vertex position only (each distinct disc (r, z) pair has exactly one image), the angle about the axle is preserved (max 0.025 rad rounding), so it is a map `(r, z) -> (r', z')`
  per ring. It is **not affine** (not even per sub-mesh): tread vertices (r = 0.2147) go to **r' = 0.3179 exactly** (= the hub height and the matrix translation y); inner
  (rim seat) rings r <= 0.147 shift **r' = r + 0.0889..0.0903**; shoulder rings (r 0.195..0.209) scale by 1.530 on one side (z < 0) and 1.4805 on the other (z > 0), so the rewrite is not mirror symmetric.
- Axially the tyre is widened symmetrically: `|z'| = |z| + 0.0635` for the inner rings, `+0.0600` for the outer rings, `+0.0844` for the inner front face (z = +0.0675 -> 0.1519); the 2582/0 rim vertices
  with r < 0.12 only move by the constant z offset -0.0635 (class same+offset), those with r >= 0.14 get r' of roughly 1.3 r (1.23..1.31, +0.034..0.050) and z' = z - (0.0626..0.0701).
- The size values 0.3179 (outer radius, also the hub height) and 0.0635 (rim z offset) are decimal literals, so they come from a car or wheel record (tyre / rim size data), not from code constants;
  the body y offset -0.17556345 is not a decimal literal (derived at runtime). The EE routine that applies the ring table was not found in this task (no EE trace in this window, no Ghidra work).
**Conclusion**: matrices, lighting, ST and colour are fully determined; for the tyres native must either (a) port the EE rewrite (needs the EE function and the car-record fields, still open) or
(b) tabulate the ring map per car (r, z) -> (r', z') from the traced batches as a stop-gap for car 247 only (not tracked, built from the trace at dev time). The 12 vertices that matched no disc batch in chunk 0 (4 + 8 + 4 + 8 per pass, program 2128, qw56 = 0.5 / 1) are in **chunk 1 of the wheel packages** (2576 and 2577 chunk 1, meshes 13, 14, 56, 57, 58: the right-hand-side (z > 0) versions of the small wheel parts); `load_disc_batches` / `kaido_model.py` only read chunk 0. The 112 hub-axis vertices of garage.md 7.7 are no longer special (see 11.4).

### 11.6 Update rate (Q6)
The VU1 renders **one car frame per vsync** in this window: V 2160 has 972 runs, V 2161 961 runs, a frame is 966 runs, and a new frame (new theta, new matrices) starts each vsync:
frame k uses theta 11.2305 deg, frame k+1 11.5314 deg (see 11.1). The earlier trace `vu_garage2` (V 9120..9121, 3841 runs = 4 frames in 2 vsyncs, 16..20 camera uploads per
vsync against 8 here) therefore saw **two car frames per vsync** (GUESS: the oracle's frames per vsync depend on how fast its EE thread runs relative to the emulated vsync, so it is not a game property); the "half the work" of this window is
one frame per vsync instead of two, not a skipped frame, and each frame is complete. For native the car should be drawn every displayed frame with theta advancing +0.30 deg per game frame.

### 11.7 Back-face culling and ADC (for the native tessellator)
The VU marks a vertex ADC (no GS triangle) when the strip-flag of that vertex is set, or its clip history is non-zero, or its screen triangle is back-facing; the sign alternates per vertex and per ADC and
starts from `qw 32.y x batch-header winding sign (bbox min .w = +1.0 here)`; the mirror pass has qw 32.y = -1. Empirical rule on the oracle packets (non-ADC triangles (k-2,k-1,k), screen coords x right, y down):
upright pass: even k -> cross(v1-v0, v2-v0) < 0, odd k -> > 0 (6308 / 6179 of ~6400 each, the exceptions are parity shifts at strip starts); mirror pass: the opposite. In native: expand every strip with the
decoded strip flags, alternate the winding per vertex inside a strip and cull back faces with GPU culling, mirrored pass with the opposite cull mode (the mirror matrix has det -1, so a GPU that draws
`p x M_mirror` must also flip the front face).

### 11.8 Minimum per-frame data the native shader needs
Constant for the scene: `ViewProj` = qw 17..20 x qw 21..24 (eye (0,1.65,10) target (0,0.53,0) FOV 33 deg, fx 1080.3018 fy 985.7753 centre (320,224)), depth constants (Zs, Zo) for the two passes, light
directions L0, L1 (world, Y up), colours 0.5 / 0.5, ambient 0.53. Per frame: **theta** (turntable, +0.30 deg per frame). Per object (position only): `Obj` rows (rotation 3x3 + translation, 12 floats): body = Ry(theta) + (0, 0.3179, 0);
wheels = Rx(camber) Ry(toe) Ry(theta) (rim of the z > 0 wheels with F first) + hub Ry(theta); shadow = flattened Ry(theta) at y 0.01; mirror pass = Obj x diag(1,-1,1), second depth constants,
opposite cull (the parameter list reproduces the oracle within 3/16 px, 11.4). Per draw (material): `qw54` rgba, `qw56`, vi09 bit 0x40 (scale 255 or 128.01), reflection strength `qw53.w`, program family (lit-normal / lit x vcol / vcol only), the prim type
(0x2C / 0x3C / 0x6C) and the GS state of the A+D packets. Per vertex: position (disc + the class offset), uv (int16 / 4096), normal (int8 / 127), V4-8 colour for the vcol families. The reflection
needs only the model-view rotation (3x3 of Obj x View) and `qw57/qw58/qw53.w`. Not needed: qw 45..52 (clip), qw 84..95, fog (F = 255), the VU clipper (never ran), qw 219.
Per car (open): hub positions / camber / toe (11.1, decoded from the matrices, source in the car record unknown), tyre radius 0.3179 and the tyre ring rewrite (11.5), body y offset -0.17556345.

### 11.9 Reproduce
`python -I native/tools/match_vu_gt.py match|light|refl|mats|wheels|order [--trace build/native_ref/trace_garage_gt1]` (needs `game/` for the disc batches and the trace). No oracle run is needed.

## 12. Wheel/tyre rewrite, wheel placement and turntable (static, 2026-12-06)

Static reverse engineering (Ghidra on a private project copy, no oracle run). Reference code: `native/tools/tyre_rewrite.py` (reads the car DB and the tyre/rim packages at run time, stores nothing). Addresses are ELF virtual addresses.

### 12.1 Car record (TOC 2870, 264 records x 0x1C00; record = `FUN_00185C10(id)`)
`FUN_00360600(desc, rec)` copies it into the car description `desc` (= layer+0xD0+0x160). Tyre records: `FUN_00185e90(rec, .., front?0:1)` = rec+0xBD4 (front) / rec+0x1360 (rear); the 8 name bytes go to desc+0x4ac/+0x508, the floats from record+8 to desc+0x4b4/+0x510.

| Field (DB offset) | car 247 | Use |
|---|---|---|
| tyre rec +0x2C (0xC00 / 0x138C) | 0.3179 | outer radius R (= 17 in x 0.0254 / 2 + 0.255 x 0.4); hub height |
| tyre rec +0x30 | 0.255 | tyre width W (m) |
| tyre rec +0x50 | 17 | rim diameter (in) = P[0] |
| tyre rec +0x54 | 0.4 | aspect = P[3] |
| tyre rec +0x58 | 9 | rim width (in) = P[2] |
| 0x218 | 2.4 | wheelbase |
| 0x21C / 0x220 | 1.47 / 1.51 | track, axle 0 (x=+1.2, z=+-0.735) / axle 1 (x=-1.2, z=+-0.755) |
| 0x60 / 0xA0 | -1.0 / -1.66667 | camber base axle 0 / 1 (deg) |
| 0x64 / 0xA4 | 0.022529 / 0.067587 | toe base axle 0 / 1 (deg) |
| save car record 0x58..0x59 / 0x5a..0x5b / 0x62..0x63 (int8) | 0,0 / -4,-7 / 0,0 | toe step, camber step (x0.25 deg), ride height (x0.006 m) |

### 12.2 Tyre / rim vertex rewrite (`FUN_0017d2b0(ctx, mesh, P, side, variant)`)
Callers: tyres `FUN_00177280` -> `(ctx+0x5c, side, variant 1)`; rims `FUN_00176bb0` -> first `FUN_0017dcb0((P0-13)/7, rim mesh0, mesh1)` (per-vertex lerp mesh0*(1-t)+mesh1*t, positions only), then `(ctx+0x6c, 0, variant 0)`. P = (rim in, width m, rim width in, aspect) from 12.1 (the code that fills ctx+0x5c/+0x6c was not read, values proven by the numeric match).
Per vertex, flag u16 = sequential array in the sub-part extended header (sub flag 0x10000; data at q+0xB0, length u32 at q+0xA0; one u16 per vertex over all batches, padded). W = width in mm, rim = P0 x 2.54:
- f19 = (W-135)/2/1000; f18 = ((P2-4)/2 x 2.54)/100; f27 = rim + W/10 x aspect x 2; f20 = f27-4; f24 = rim-8; f21 = rim-2; f22 = rim+4. (a / b = variant 0 / 1)
- 0x02: z +-= f19; 0x04: z *= W/135; 0x08: z +-= f18; 0x10: z *= P2/4 (side 1: add, side 0: subtract).
- x,y scale: 0x20 f27/(50.57|42.95); 0x40 f20/(46.57|38.95); 0x80 f24/(25.02|17.4); 0x100 f21/(31.02|23.4); 0x200 P0/(13|10); 0x400 f22/(37.02|29.4). Several bits multiply.
- The strip-flag LSB of y is preserved. Normals are untouched by this function (the 2/127 normal differences of 11.5 are not explained here, open).
Meshes of 2579 (tyres): mesh 0 = side 0, mesh 1 = side 1, variant 1. Rim (2582 mesh 0/1 lerp): side 0, variant 0.

### 12.3 Verification (`build/native_ref/re/tyre/verify.py`, scratch; compared with `garage_vu/wheel_map.txt`, which holds the traced ring tables, 4-decimal rounded)
- 2579 mesh 0, side 0, variant 1: 871 vertices, max |dr|+|dz| = 5.0e-5 (rounding of the table), mean 1.7e-5. Mesh 1 with side 1: identical. Wrong side or variant: 0.05..0.18.
- 2582 rim: sub 0 and sub 3 (200 + 586 vertices) max 7.7e-5. Sub 1 / 2 vertices with flag 0x08 only (194 + 44) do NOT match (max 0.041 / 0.013): either the trace table lacks them (they sit in a batch not listed) or the 0x08 offset has another sign/side for rim sub-parts. Open.
- 2578 (other tyre design) was compared with the same table and does not match (the traced tyre is 2579's design); not an error of the formula.

### 12.4 Placement (`FUN_00361030(desc, out)`, from `FUN_003658D0`)
- R_front = desc+0x4d8, R_rear = desc+0x534 (both 0.3179). h0 = (int8)desc[0x62] x 0.006 + R_front, h1 = (int8)desc[0x63] x 0.006 + R_rear. Body matrix: translation y = (h0+h1)/2 (0.3179), pitch = atan2(h0-h1, wheelbase) about Z.
- Hubs (car space): axle 0 x = +wb/2, z = +-(trackA/2), axle 1 x = -wb/2, z = +-(trackB/2) (desc 0x378/0x37c/0x380; 0x384/0x388 only if desc[0x38] != 0), y = R of that axle. Body-local y = R after multiplying with inv(body matrix).
- Camber (deg): axle 0 = (int8)desc[0x5a] x 0.25 + DB 0x60 = -2.0; axle 1 = (int8)desc[0x5b] x 0.25 + DB 0xA0 = -3.41667. Toe (deg): axle 0 = DB 0x64 + atan(((int8)desc[0x58]/2)/(R x 2 x 1000)) = 0.0225; axle 1 = DB 0xA4 + same with desc[0x59] = 0.0676. (11.1 measured 2.0001 / 3.4166 / 0 / 0.0684; the 0 and 0.0684 are within trace rounding of 0.0225 / 0.0676? 0.0225 is a real difference, small enough to be unnoticed.)
- Per wheel: Rx(camber) then Ry(toe) (`FUN_00141950`, `FUN_00141870`), sign (+,+) for axle 0 z<0 side... via `iVar2 = (1-uVar7)+iVar9`: 0 = (+c0,+t0), 1 = (-c0,-t0), 2 = (+c1,+t1), 3 = (-c1,-t1); the rotation sign conventions versus the 11.1 matrices were not re-checked numerically.

### 12.5 Body Y offset
`FUN_0017ad80` (car model loader, LOD 0 only): v = -(sum of the y translations of the four hub-node meshes 2..5 of the car package, mesh +0x24) / 4, stored at layer+0x5d4 (matrix at +0x5d0), then added to every vertex of every mesh with `FUN_0017cc60` (meshes with the extended header; others multiply `FUN_00142d40` by that matrix). Car 247 package 2479: node y = 0.17557967, 0.17557967, 0.17554724, 0.17554724 -> mean 0.17556345 (= the audit's value, exact). Net body height = y_disc + 0.3179 - 0.17556345 = y_disc + 0.14233655.

### 12.6 Turntable
`FUN_003658D0`: `angle = layer+0x8dc - obj+0x54 x 0.017453292 x 0.25`, wrapped by +2pi when < -pi, then `FUN_00141870(angle)` rotates the body matrix about Y. obj+0x54 = row[3] of the table at 0x3CAB60 = 2.0 (GARAGE) -> **-0.5 deg per call**. The code angle is the opposite sign of the VU yaw (yaw 11.23 -> 11.53 rises while the code angle falls). The step has no time input: it is per call, the call is once per 3D update (`FUN_00366960` via `FUN_0020F0E0` / `FUN_003675C0`, GARAGE redraw `FUN_00273790`). Start angle 0 (layer init `FUN_00367000` clears +0x9ac; angle at +0x8dc starts from its init value, cmd 5 / s1 also reset). Real step per vsync = 0.5 deg x (calls per vsync): 0.25 deg/vsync if the game loop updates every 2nd vsync (30 Hz, matches the 1440-vsync period of the presented frames); 0.5 if every vsync.
Unresolved: the measured VU yaw step of +0.30 deg (11.2305, 11.5314, 11.8299; not constant, 0.3009 then 0.2985) fits neither 0.5 nor 0.25 per vsync. Not time-based in code, so the 0.30 comes from the oracle's update/vsync ratio (11.6: one car frame per vsync here, two in `vu_garage2`) or from how the matrix is built from the angle. To settle: oracle run with `PS2X_TRACE_CALLS=3658D0,366960` and a watch on `layer+0x8dc` over V 2160..2170 (compare the angle value per call with the VU yaw), no change to PS2Recomp sources needed beyond existing env tracing.

## 13. Remaining 3D data sources (2026-12-06)

Static work (Ghidra on a private copy `projects_data3d`, scratch scripts in `build/native_ref/re/data3d/`, untracked). No oracle run. FACT = read from code and reproduced numerically; GUESS = inferred; OPEN = not done.

### 13.1 Paint slots (FACT, `model_material.py --check` = 27 of 27 with no trace input)
- The paint records are 9 x 6 bytes at S+0x8A (S = car appearance struct, copy at layer+0x6C0): u16 hue (x6 = degrees), u8 sat, u8 value, u8 reflection, u8 alpha. `FUN_0017E8B0` resets S, `FUN_003617C0` fills it from the car description D (D = layer+0x230, a plain copy of the **save car record**, `FUN_00365CA0`), per record `FUN_00185EB0`.
- Record i = 0..3 (slot masks 1, 2, 4, 8): car DB (TOC 2870, id = save car record +8) at `0x1AF4 + 16*c + 4*i` = hue u16, sat, value; reflection 0, alpha 255. `c` = save car record s16 at +0 (colour index; snapshot save: 0, car 247 -> values 0xDC, 0xDC, 0xB8, 0xB8). `c == -1`: keep reset values (value 0x80). `c == -2`: `c := s16 +2`, then records 0 and 2 are replaced by the custom colour (hue s16 +4, sat u8 +6, value u8 +7).
- Code constants (no data): record 4 (lamps 0x10/0x20) value 0, refl 0, alpha 255; record 5 (0x40 window tint A) value 0, refl 0xAA, alpha 0xAA; 6 (0x80 tint B) value 0, refl 0xAA, alpha 0xDC; 7 (0x100 tint C) value 0, refl 0xAA, alpha 0xFF; 8 (0x200 clear coat) value 0x14, refl 100, alpha 255.
- Window alpha: `FUN_00181C00` case 0x16 writes `1-(1-f)*0.3333` / `1-(1-f)*0.1372549` into the table it draws. f = 0 gives exactly the code constants 170/255 and 220/255 (so the GARAGE upright pass keeps the paint alpha); the mirror pass (LOD1 table) has f = 1.0 (f defaults to 1.0 and is only computed when the pass flag param_2+5 == 1) -> alpha 1.0. The tool now uses `fade=1.0` for the mirror pass instead of a special case. (GUESS: why f = 0 in the upright GARAGE pass: it comes from the camera-distance test at 0x181E50; value taken from the key.)
- Tool: `build_paint()` / `load_paint()` in `native/tools/model_material.py` (HSV->RGB `FUN_001CB1F0` ported byte exact).

### 13.2 Ground shadow override (FACT, closed 2026-12-11)
Code = `FUN_00182FB0` (called per car from the virtual method 0x183F00, vtable 0x3E0930 slot +0x10): patches the sub-part header of the shadow mesh (2479/0/0): `flags |= 0x8 | 0x10` (vi09 0x813 -> 0x81B), rgb = 1.0, alpha (+0x2C, stores at 0x1831b8 / 0x18323c via `*(P+0x5B8)+0x228/0x22C`) = `max(P[0x49C], min(P[0x4A0], (0.114*P[0x1A4] + 0.587*P[0x1A0]) + 0.29*P[0x1A8]))` (mula/madda/madd; weights 0x3DE978D5, 0x3F1645A2, 0x3E947AE1 = 0.29, not 0.299), TEST_1 = TEST_2 = 0x51001 (disc already 0x50000 for this sub; the trace shows the 0x51001 only for the depth-only variant).
- Inputs: `FUN_003658D0` gets the draw sub-object as `a1 = car_obj + 0x190` (0x366a90 in FUN_003662E0), and P = car_obj, so its `X($s4)` = P+X+0x190. It loads the code constant float [0x3CADE8] = 0.8 and stores it to 0x30C($s4) = P+0x49C and 0x310($s4) = P+0x4A0 (0x365abc / 0x365ac8, on both paths of the flags&1 branch). `FUN_00184980` (generic init) zeroes P+0x1A0..0x1A8 (0x1849b8..c0) and sets P+0x490 = 1.0. So alpha = floor = 0.8.
- Oracle check (env-gated `PS2X_TRACE_MEMF` / `PS2X_TRACE_WATCH`, GARAGE V2119..2161, P = 0x014B6580): P+0x1A0..0x1A8 = 0, P+0x490 = 1.0, P+0x49C = P+0x4A0 = 0.8 every call; the header +0x2C becomes 0.8; the 0.8 writes fall in the window of FUN_003658D0.
- The earlier dead end (car record 0x3CC/0x3D0; FUN_001646D0 / FUN_0016C5D0) is a different, physics object class with the same offsets.
- Native: `car_material.cpp` evaluates the formula with these inputs; `RUNTIME` in model_material.py keeps alpha 0.8, now derived from the code.

### 13.3 Mesh 8 TEST (FACT, closed)
`FUN_001A2D60` (sub-part load fix-up): if draw flags (+0x40) & 0x200000, TEST_1 low halfword = `(TEST & 0xF00F) | 0x400` (AREF forced to 0x40) and flag 0x1000000 of +0x00 is cleared; the same for the second record (+0x70 flags / +0x90 TEST). Mesh 8 has +0x40 = 0x00A00040 -> 0x5080d becomes 0x5040d (matches the oracle). Also: flags & 0x1000000 -> ALPHA_1 = 0x18. Implemented in `decode_sub` (`s.test_reg`, `s.alpha_reg`). The room code `FUN_00189770` (0x5080d for ALPHA 0x44 room parts) is unrelated.

### 13.4 Meshes 1, 2, 3 (never drawn) - OPEN
Candidates: draw loop `FUN_00181C00`: slot gates by the layer flag qword at P+0x190 (bits 0x4 / 0x100 / 0x200 for slots 0xC/0xD/0xE, 0x400 slot 0x18, 0x40 slot 0x1A) and slot 9 by `*(*obj+0x11)` / `obj+5`. The mesh-index to slot mapping and the writer of P+0x190 were not pinned down (GUESS: option bits, clear for the stock car). Native rule for now: do not draw vi09 0x851 sub-parts of 2474/2475.

### 13.5 Env layer B (FACT, reproduced byte for byte)
`native/tools/env_layer_b.py` reproduces the 128x128 host upload (GS 16128, identical V2158..V2162) **exactly: 65536 of 65536 bytes, max diff 0**, from the game ELF only (run `python -I native/tools/env_layer_b.py --compare`).
- Algorithm (`FUN_001A22E0`, VU0 macro code `FUN_001A1D80` / `FUN_001A1EA0` read from the listing): N = (u, v, -sqrt(1-u^2-v^2)) inside the unit disc, outside word 0; u, v accumulate in float32 from -1 in steps 1/((w-1)/2+1), added before each pixel; N1 = N x M; d_j = N1 . L_j; all three d < 0 -> black; lit_j = clamp(10000 d_j, 0, 1); R_j = L_j - 2 d_j N1; s_j = clamp((R_j . E) lit_j, 0, 1)^32; rgb = trunc(min(255, 255 sum_j s_j C_j)); word = rgb | 0x80000000.
- Inputs (identified by a scipy fit of the dump, then matched to ELF tables; the writers of ctx+0x40/0x130/0xB0/0x180 were not located statically): L_j = normalize(-light_dir_j) with the directions at 0x3CA9D0.. ((-20,-100,-60), (30,-90,20), (0,0,10)); C_j = the light colours at 0x3CAA00.. (0.5, 0.5, 0); the combined rotation is `diag(1,-1,1) x ViewRot(preset A at 0x3CAB00: eye (0,1.65,10), target (0,0.53,0))` applied to L_j (view rows (1,0,0),(0,-0.9938,-0.1113),(0,0.1113,-0.9938)); E = (0,0,1) in that space. Only these combinations were needed; M/E split inside the game (inverse via `FUN_001416E0`) is irrelevant for the result.
- Alpha: all 16384 words have A = 128 including outside the disc, although `FUN_001A2640` stores 0 there. The pass that sets it was not found (OPEN, GUESS: a later fill of the alpha byte of the buffer, or the upload path); the tool writes 0x80 everywhere, which matches the dump. Static in the GARAGE: generate once, upload once.

### 13.6 Toe (FACT, closed)
Oracle toe values (rear 0, front 0.068528 deg, exact decomposition error 2e-8; the earlier 0.0684 came from a slightly wrong decomposition) are not the code angles 0.022529 / 0.067587. Cause: the game's rotation helpers (`FUN_00141870/00141950` -> `FUN_00141660`) compute cos by a polynomial (coefficients at VA 0x395600, the sine series) and **sin = sqrt(1 - cos^2)** in float32; for angles below ~1e-3 rad the cancellation quantises sin (0.022529 deg -> 0, 0.067587 deg -> 0.068528 deg). `tyre_rewrite.game_sincos()` reproduces both; `placement()` now returns `toe_deg_game = (0.0, 0.068528)`. The polynomial term order is approximate (camber 2 deg gives 1.9998 instead of 2.0001, < 6e-6 rad). Note the oracle emulates VU0 with round-to-nearest, real hardware truncates, so real-PS2 values may differ slightly.

### 13.7 Rim sub-parts 1, 2 of 2582 (FACT, closed: verification artifact)
The 0.041 / 0.013 "errors" came from comparing against `wheel_map.txt`, which only holds the batches classified as transformed; the flag-0x08-only vertices of those sub-parts are not in it. Compared directly with the traced batches (distinct batches by vertex count, lerp(mesh0, mesh1, (P0-13)/7), variant 0, side 0) all four sub-parts match: max error 1.7e-8, 38 of 42 batches found (the 4 others have no traced counterpart in the window). The rule in 12.2 is correct as is.

### 13.6 Trace-derived constants in the native GARAGE (2026-12-10, not yet derived from game code)
Values read from the oracle trace and written into the native code as constants. Not yet derived from the game code.
- Body slot draw order 0, 8, 14, 12, 11, 13, 15: now FROM CODE (2026-12-11). `FUN_00181C00` walks the slot table at VA 0x3D42D0 (8, 9, 0xA, 0xB, 0x13, 0xC, 0xD, 0xE, 0xF, 0x10, 0x11, 0x12, 0x14, 0x15, 0x16, 7, 3..6, 0x17..0x1B, 0, 1, 2); `FUN_00179350` maps slot to mesh id (slot 8 -> 0, 0xA -> 8, 0xB -> 14, 0x13 -> 7, 0xC/0xD/0xE -> 1/2/3 gated by P+0x190 bits 4/0x100/0x200, 0x15 -> 12, 0x16 -> 11, 0x17 -> 13, slot 0x19 -> 0xF when S[8] == 0 via `FUN_001797C0`; the others are optional ids absent from 2474). Stock car: 0, 8, 14, 7 (culled), 12, 11, 13, 15. Remaining GUESS: the stock-car values of S[6], S[8..0xB] and the P+0x190 option bits (writers not found). Native `kBodySlots` in garage3d.cpp; output bit-identical to the old order.
- Tyre: sub-part vi09 0xc50 (lit, textured) of 2578 is not drawn (fb8e905). Still a trace constant. 2026-12-11 traces: the EE path does process it (gate `FUN_0019A4B0` returns 1, then `FUN_00199F50` / `FUN_0019AF70` / `FUN_0019AE90` run, ctx+0xD4 = 0xC50, rgb 0.490196, alpha 1.0). Bit 31 of its flags (0x80010450) is set by `FUN_001A2D60` because of flag 0x400 and only selects UV-scale constants in `FUN_00199700`. So it disappears later, in the VU1 program or the GS, not on the EE side. Native experiment: drawing it changes ~900-1600 tyre pixels and lowers the car region to 35.23/35.76 (from 35.78/36.20), so the skip stays. Next lead: the oracle VU1 run of program 0xC50 for this packet, or its GS output (kick count).
- 2576 parts: now FROM CODE (2026-12-11). `FUN_00181290` (wheel drawer) per axle a and side s: chunk s (s = 1 is the mirrored z > 0 wheel, `FUN_00141870` pi turn), mesh A = 8*pb[0] + (pb[1]==5 ? 4 : 0) + 2a + pb[2] (if pb[4] != 2; also writes sub +0x44 = pb[1]==5 ? 0 : pb[1], unused by native), mesh B = 0x20 + 4*pb[3] + pb[4], mesh C = 0x23 + 4*pb[3] only if the per-side timer P+0x460+4s != 0 (set by `sub_00134470` on driving state changes; oracle GARAGE 0.0). pb per axle from `FUN_00361530`: B = DB record +0x108 + 0x10a; pb[4] = B[0xC] ? B[0xC]-1 : 2; pb[1] = B[0xD] ? (save[0x25] ? map(save[0x26]) : B[0xD]-1) : 6; pb[2] = B[0xE] ? B[0xE]-1 : 2; pb[0], pb[3] from the rim inch (17 -> 1, 6). Car 247: 01 05 01 06 00 / 01 05 00 06 00 = oracle bytes (trace V2119) -> meshes 13 (a = 0), 14 (a = 1), 56. qw 0.5 = the disc sub-part +0x10 of 2576 meshes 56..58 (no code writes it; `FUN_00178C60` forces 1.0 only for body slots). Native: `car_setup.cpp` part[], `garage3d.cpp`, `SubMat::disc_qw56`; output bit-identical. Open: native names wheel set 0 "front" in car_setup but the wheel drawer's a = 0 is drawn on the rear wheels (equal rims for car 247).
- Wheel paint record in the car DB record at +0x1BD0 (front) / +0x1BDC (rear): layout hue / sat / value, gloss at +8 (fb8e905). The axle assignment (which record is front and which is rear) is a GUESS.
- Leads (2026-12-11, not resolved):
  - Wheel paint: `FUN_00360CF0` copies DB +0x1BC8 (8 bytes) -> desc+0x564, +0x1BD0 (2 x 12-byte records) -> desc+0x56C, +0x1BE8/EC/F0 -> desc+0x584/588/58C when desc+0x2B == 0 (else from `FUN_00185BE0()`); car id 199 zeroes rec+0x1BF0. Record layout hue u16, sat, val, a second hue/sat/val at +4, gloss +8 (FACT). The reader of desc+0x56C/0x578 (axle choice) was not found; for car 247 both records are equal.

### 13.7 Oracle accuracy note
- The oracle rasterises triangles with XYOFFSET >> 4: `DrawTriangle` (`PS2Recomp/ps2xRuntime/src/lib/gs/gs_cpu_backend.cpp:1578-1579`, `ofx = ctx.xyoffset.ofx >> 4`, `ofy = ctx.xyoffset.ofy >> 4`). The 3D stage's XYOFFSET is 1824.5 on even vsyncs and 1824.0 on odd ones, so the fractional half pixel is dropped and the reference has no per-vsync 3D half-pixel jitter. `DrawSprite` (line 1458) keeps the fraction; it is not used for the 3D.
- Native `kPixelCentre` 0 (f9f9d9c) matches the oracle's triangle setup. Real-hardware behaviour (whether the GS keeps the half pixel for triangles) is a GUESS, not verified.
- Field-phase model (1e13028), for the odd field of the GARAGE 3D layer: output rows are weighted sums of target A rows.
  - Even output rows: (7/32, 1/2, 9/32) on target rows y-1, y, y+1.
  - Odd output rows: (15/32, 1/2, 1/32) on target rows y, y+1, y+2.
  - `compare_native.py --deinterlace-aware --native-odd DIR` compares the oracle odd rows with a `--field-phase-odd` native capture DIR. The native stays progressive with one filter; the second capture is for comparison only.
