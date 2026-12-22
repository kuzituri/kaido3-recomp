# Screen comparison with PCSX2_ref (trial, 2026-12-22)

A trial. The accepted reference is still the oracle; nothing in the acceptance rules changed.

Tool: `native/tools/pcsx2_capture.py` (only for `C:/myfiles/PCSX2_ref`, v2.8.2; the address of GS memory in `GS.bin` depends on the version).
It cold boots, plays an input table and saves chosen frames. GARAGE takes about 7 s, about 0.15 s more per further frame.

Example inputs (counts): GARAGE `1200-1206:start,1560-1566:cross,1860-1866:cross,2040-2046:cross`; then TEST COURSE
`2340-2346:right,2460-2466:cross,2640-2646:right,2760-2766:right,2880-2886:right,3000-3006:right,3180-3186:cross,3480-3486:cross,3840-3846:cross,4140-4146:cross`.

## Measured
- Repeatable: two cold boots with the same inputs and stops gave identical pictures (driving 22 of 22; GARAGE 44 of 44 with an earlier version of the hold code, 3 of 3 with the final one).
- Holding the game does not change later pictures, if the first stop is after the last loading screen (single-stop runs equal multi-stop runs:
  GARAGE counts 2209..2500, driving 4703, 4803, 5001). A stop before or during loading changes when the loading ends, so all later frames move.
- Matching with native: one constant offset per scene, because loading takes longer in PCSX2. TEST COURSE with full throttle + left held:
  native frame = count at which the field was drawn - 176, best match on all tested frames of 400, wall contact included. GARAGE: about 51.
  Menu blink and other clocks that start before the loading ends can have another offset than the 3D scene.

## Limits
- The two fields are half a line apart in PCSX2. In the oracle the 2D of both fields has the same rows. `compare_native.py` has the oracle's
  rule built in, so PCSX2 needs its own field rule: even rows against native rows one line higher, odd rows as now, `--field-phase-odd`.
- 2D sprites are half a pixel further right in PCSX2 than in the oracle (texels hit exactly, edges sharp). Native was fitted to the
  oracle (45 dB on the GARAGE icons), so against PCSX2 it scores 19 dB there. Not checked on a real console which one is right.
- Scores (no text excluded): GARAGE car 28 dB, race start 27, driving 23..25; half a pixel shift of native: +0.2..2.4 dB in the race. The 35 dB rule cannot be carried over as it is.
