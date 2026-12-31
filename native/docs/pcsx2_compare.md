# Screen comparison with PCSX2_ref (the accepted reference since 2026-12-22)

User decision 2026-12-22: pictures are judged against PCSX2_ref (software renderer), no longer against the oracle. The 35 dB rule stays. The oracle
stays in the repo as a tool for tracing the game code. Older scores in the other documents are against the oracle and its triangle rule.

Tool: `native/tools/pcsx2_capture.py` (only for `C:/myfiles/PCSX2_ref`, v2.8.2; the address of GS memory in `GS.bin` depends on the version).
OUTDIR goes under `build/native_ref/pcsx2/shots/` (not in git); the tool refuses the system temp folder, because frames and memory dumps are large.
It cold boots, plays an input table and saves chosen frames. GARAGE takes about 7 s, about 0.15 s more per further frame.

Example inputs (counts): GARAGE `1200-1206:start,1560-1566:cross,1860-1866:cross,2040-2046:cross`; then TEST COURSE
`2340-2346:right,2460-2466:cross,2640-2646:right,2760-2766:right,2880-2886:right,3000-3006:right,3180-3186:cross,3480-3486:cross,3840-3846:cross,4140-4146:cross`.

Snow courses need the environment variable `HOOKBASE=0x000E0000`: the game uses the default address of the hook there.

## Measured
- Repeatable: separate cold boots with the same inputs gave identical pictures (driving 22 of 22; GARAGE 20 of 20, there with different stop lists).
- Holding the game does not change later pictures, if the first stop is after the last loading screen (single-stop runs equal multi-stop runs:
  GARAGE counts 2209..2500, driving 4703, 4803, 5001). A stop before or during loading changes when the loading ends, so all later frames move.
- Matching with native: one constant offset per scene, because loading takes longer in PCSX2. TEST COURSE with full throttle + left held:
  native frame = count at which the field was drawn - 176, best match on all tested frames of 400, wall contact included. GARAGE: - 50, best on the car for both
  fields at all five counts tried (2240..2370).
  Menu blink and other clocks that start before the loading ends can have another offset than the 3D scene.

## Rules and limits
- The standing car turns very slowly before the start (seen on course 1: about 0.0001 rad per second), which moves the scenery by parts of a pixel. Compare with the native frame
  that has the same heading: course 1 in fine weather scores 26 dB about 290 frames off and 36 dB at the right one (`--log-phys`: hdg; car matrix in the memory dump).
- One offset per scene and per clock: drawn count - native frame. The clocks of a menu blink and of the idle animations can have another offset than the
  3D scene; mask the blinking icon or match it on its own.
- Even display rows are compared with the normal native capture, odd rows with a `--field-phase-odd` capture (rows 2r of both, `compare_pcsx2.py`).
- In the LOAD SYSTEM DATA scene the two field buffers belong to the other rows (`--swap-rows`); native draws both fields there.
- Text needs no exclusion any more: help line and CP digits are bit exact.
- If a run is killed, the temporary `cheats/SLPM-66022_EC33CA0D.pnach`, `memcards/KAIDO_probe.ps2` and the slot 7 state can stay behind, and
  the ini may be the changed one (a copy of the original is in OUTDIR). The tool refuses to start while those files exist.

## Cause of the difference: how triangles are placed (2026-12-22)
The oracle draws triangles with `XYOFFSET >> 4` (the half pixel of the offset is lost) and samples at x + 0.5, y + 0.5
(`gs_cpu_backend.cpp` DrawTriangle, the same in the GL backend). Its own sprites keep the fraction and sample at whole coordinates.
PCSX2's software renderer keeps the fraction and samples at whole coordinates for both (GSRendererSW.cpp ConvertVertexBuffer,
GSRasterizer.cpp DrawSprite / DrawTriangle). Icons, panels, HUD and all 3D are triangles. OFX has no fraction here and OFY has 0.5 on every
second vsync, so against the oracle the PCSX2 picture lies half a pixel to the right, and on the vsync without the fraction also half a pixel lower.
Which one is like the console: not measured on hardware. For PCSX2 speak: the game moves OFY by half a pixel every vsync, which does nothing
if the fraction is dropped; the oracle uses two different rules for sprites and triangles; PCSX2 gives both fields the half line of an
interlaced picture.

## What native does now
- `gs_draw.cpp`: triangles and sprites keep the offset's fraction and move by + 0.5 (pixel centres). `load_scene.cpp` emits the real field offsets.
- HOME, menus, HUD (`prog_dy` in `gs_draw.h`): authored position - 0.5, so an item lands on its authored rows. `--field-phase-odd` moves field items
  up by one line and full-height items by half a line.
- Text cells start at the text box's y (the former + 1 was fitted to the oracle).
- Car (`modelxf::kPixelCentre` 0.5) and course (`course_vs.hlsl`): + 0.5 in x and y, with `--field-phase-odd` + 0.5 in x only.

## Scores (2026-12-22, whole picture with text)
| scene | dB |
|---|---|
| LOAD SYSTEM DATA | 49.7 or more |
| mode select | 38.3 or more (even rows 38.9, odd rows 37.8 at the lowest) |
| CONQUEST sub menu | even rows 38.5, odd rows 37.5 at the lowest (best frame of the idle loop) |
| HOME | even rows 42.4, odd rows 39.7 at the lowest (best frame of the idle loop) |
| GARAGE, car turning, 20 frames, blinking icon masked | min 39.9, mean 40.1 (25.5 before, without text) |
| TUNE UP menu, icon masked / second icon | 39.7 / 37.1 |
| TEST RUN tiles, TEST COURSE options | 45.1, 36.9 |
| TEST COURSE before the start | 38.9 (34.8 with `--road-filter`) |
| TEST COURSE driving | 33 falling to 24 (trend only: driving passes by state match and a visual check) |

The 4-tap filter of distant road texels (`course_ps.hlsl`) is not in the game. It is off by default and turned on with
`--road-filter` (user decision 2026-12-22). NVRHI and SDL_GPU (since removed), Direct3D 12 and
Vulkan: GARAGE 9 frames and TEST COURSE 10 frames (7 after the filter change), renderers identical per driver, drivers differ by at most 1 of 255.

## Exceptions accepted by the user
- TA ATTACK, the frames right after the goal (2026-12-29).

## Same driving in both (2026-12-22)
Native `--input-script` time t (s) against pad counts, TEST COURSE: R2 and CROSS at 60 t + 164, left / right at 60 t + 163 (inclusive end). Then the car state agrees within a few
cm and picture frame = count - 176. Put combined entries (`a-b:r2+cross`) before the long hold: the first matching table entry wins.

## Pages with a vertical filter per field

The place page at the end of RECORD TOUR (19691, 19692) is shown with the mean of two neighbouring rows in each field: field 0 = mean of rows 2r and 2r + 1, field 1 =
mean of rows 2r - 1 and 2r. The port keeps the unfiltered picture. Compared with the same mean it has 40 to 50 dB in both fields (plain rows: 30 to 35 dB).

## Pages with a course film behind them

The film starts at a time that differs by a few frames from run to run of PCSX2_ref. Measure the lag of the film alone and of the page alone, then run the port with `--film-delay N` (N = difference,
may be negative), so that both meet in one frame. The film has no field phase: compare field 1 with rows 2r + 1 of the port.
