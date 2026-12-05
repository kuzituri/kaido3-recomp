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
