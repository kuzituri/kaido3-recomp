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
- 2D sprites are half a pixel further right in PCSX2 than in the oracle (PCSX2 sharp, oracle blurred over two pixels). Native was fitted
  to the oracle. Averaging each PCSX2 pixel with its right neighbour before the comparison brings the GARAGE icons from 19 to 29 dB.
  Not checked on a real console which one is right.
- Best scores with that filter: GARAGE without text 28..32 dB (25 without the filter), car 24..28 (3D gains less or loses, so a rule per
  layer is needed), race start 28..30, driving 24..27 (a trend only: driving passes on state match and a visual check). So 35 dB is not
  reached with this rule yet; the rest is not explained.
- Only the capture tool is here. The field rule, the filter and the offset search were scratch scripts and are not in `compare_native.py`.
- If a run is killed, the temporary `cheats/SLPM-66022_EC33CA0D.pnach`, `memcards/KAIDO_probe.ps2` and the slot 7 state can stay behind, and
  the ini may be the changed one (a copy of the original is in OUTDIR). The tool refuses to start while those files exist.
