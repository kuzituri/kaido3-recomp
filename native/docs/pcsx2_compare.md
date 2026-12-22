# Screen comparison with PCSX2_ref (trial, 2026-12-22)

A trial. The accepted reference is still the oracle; nothing in the acceptance rules changed.

Tool: `native/tools/pcsx2_capture.py` (only for `C:/myfiles/PCSX2_ref`, v2.8.2; the address of GS memory in `GS.bin` depends on the version).
It cold boots, plays an input table and saves chosen frames. GARAGE takes about 7 s, about 0.15 s more per further frame.

Example inputs (counts): GARAGE `1200-1206:start,1560-1566:cross,1860-1866:cross,2040-2046:cross`; then TEST COURSE
`2340-2346:right,2460-2466:cross,2640-2646:right,2760-2766:right,2880-2886:right,3000-3006:right,3180-3186:cross,3480-3486:cross,3840-3846:cross,4140-4146:cross`.

## Measured
- Repeatable: separate cold boots with the same inputs gave identical pictures (driving 22 of 22; GARAGE 20 of 20, there with different stop lists).
- Holding the game does not change later pictures, if the first stop is after the last loading screen (single-stop runs equal multi-stop runs:
  GARAGE counts 2209..2500, driving 4703, 4803, 5001). A stop before or during loading changes when the loading ends, so all later frames move.
- Matching with native: one constant offset per scene, because loading takes longer in PCSX2. TEST COURSE with full throttle + left held:
  native frame = count at which the field was drawn - 176, best match on all tested frames of 400, wall contact included. GARAGE: - 50, best on the car for both
  fields at all five counts tried (2240..2370).
  Menu blink and other clocks that start before the loading ends can have another offset than the 3D scene.

## Limits
- The two fields are half a line apart in PCSX2. In the oracle the 2D of both fields has the same rows. `compare_native.py` has the oracle's
  rule built in, so PCSX2 needs its own field rule: even rows against native rows one line higher, odd rows as now, `--field-phase-odd`.
- With today's native build the GARAGE picture scores 25.5 dB without text and the blinking icon. The cause is known, see the next section.
- Text (small sprites drawn into the field) has another half line rule than the rest and stays outside the score, as before.
- The selected icon blinks on a clock with another offset; mask it.
- If a run is killed, the temporary `cheats/SLPM-66022_EC33CA0D.pnach`, `memcards/KAIDO_probe.ps2` and the slot 7 state can stay behind, and
  the ini may be the changed one (a copy of the original is in OUTDIR). The tool refuses to start while those files exist.

## Cause of the difference: how triangles are placed (2026-12-22)
The oracle draws triangles with `XYOFFSET >> 4` (the half pixel of the offset is lost) and samples at x + 0.5, y + 0.5
(`gs_cpu_backend.cpp` DrawTriangle, the same in the GL backend). Its own sprites keep the fraction and sample at whole coordinates.
PCSX2's software renderer keeps the fraction and samples at whole coordinates for both (GSRendererSW.cpp ConvertVertexBuffer,
GSRasterizer.cpp DrawSprite / DrawTriangle). Icons, panels, HUD and all 3D are triangles. OFX has no fraction here and OFY has 0.5 on every
second vsync, so against the oracle the PCSX2 picture lies half a pixel to the right, and on the vsync without the fraction also half a pixel lower.
Native copied the oracle's rule (`gs_draw.cpp` prim 4, `modelxf::kPixelCentre` 0).

Checked with a separate test build (not in the repo; the native drawing is unchanged): triangles + 0.5 in x; for the even rows also
+ 1 row (2D) and + 0.5 row (3D) in y. GARAGE, 20 moving frames, without text and the blinking icon, both fields:

| | now | test build |
|---|---|---|
| picture | 25.5 dB | 39.7 dB (min 39.5) |
| icons | 19 | 41..45 |
| car box | 23..25 | 34..35 |

Race start: car 26 -> 33 dB, HUD (odd rows) 26 -> 31. The course did not change because the test build did not shift its vertices, so its
picture (far part 23 dB) is still open.

Which one is like the console: not measured on hardware. For PCSX2 speak: the game moves OFY by half a pixel every vsync, which does nothing
if the fraction is dropped; the oracle uses two different rules for sprites and triangles; PCSX2 gives both fields the half line of an
interlaced picture.

## Proposed scoring (not decided)
`native/tools/compare_pcsx2.py`: one offset per scene, odd rows against a `--field-phase-odd` capture, even rows against a normal one, text and
blinking parts masked, 35 dB as now. It only becomes useful as an acceptance test after native places triangles as PCSX2 does, which would
lower the scores against the oracle. Test build captures: odd rows with the x shift, even rows with the x and y shift.
