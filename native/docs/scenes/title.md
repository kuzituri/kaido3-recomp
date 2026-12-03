# KAIDO title screen (`MOV\MV0\01_TITLE.PSS` + logo): spec for the native TitleScene

Facts are measured on the oracle (recompiled game, GL backend, no pad input; frame dumps
`build/native_ref/frames_title/`, frames 0-10099) and on the disc file. Guesses are marked **[guess]**.
Reference code: `native/tools/compose_title.py` (uses `compose_movie.py` for decode, kernel, CSC, PSNR).
Movie background: `native/docs/scenes/opening_movie.md`. Formats: `native/docs/FORMATS.md` 8.12.

## 1. Timeline (oracle vsync; no input)

| Vsync | Event |
|---|---|
| 7448 | Stream read of `01_TITLE.PSS` starts (lbn 0x1E4D54, 18,355 sectors). |
| 7357-7573 | Black (the opening movie is cut at 7357, see opening_movie.md). |
| 7574 | Title picture 0 on the even rows. Pictures 0-9 are almost black (mean 0-1). |
| 7594-7598 | Picture content brightens: pictures 10-12 (mean 4.6, 9.2, 55.6). This is picture content, not a GS fade. |
| 7598-7657 | Picture only, no logo. |
| 7658-7810 | Logo layer fades in (strength 0.02 at 7658, 0.29 at 7674, 0.57 at 7698, 0.70 at 7706, 0.71 at 7714-7750, 0.85 at 7778, 1.00 at 7810). |
| 7810-9327 | Hold: picture plus logo, the whole title. Logo strength stays 1.00 (+-1 %). |
| 9328 | Field transition: odd rows = picture 876, even rows black, no logo (mean 78). |
| 9329-9425 | Black. |
| 9426 | Stream reads restart at lbn 0x1D55EA = start of `00_OP.PSS`. |
| 9552 | `00_OP` restarts: picture 0 slot (frame `f` shows opening-movie frame `f - 8592`). Black until 9583, first content 9584 (picture 16). |
| 9552-10099 | Opening movie again; matches `compose_movie` at 47-54 dB (checked on 9584-9752 and in the table). |

**The title plays once per cycle and does not loop.** The attract cycle is `00_OP` (vsync 960) -> `01_TITLE`
(7574) -> `00_OP` again (9552). The title is cut at picture 876 (vsync 9327); its stream read had not reached
the end of the file (last read lbn 2003796 at 9328, file end 2004231). This is the same kind of early cut as
the movie (7357). **[open]** cause (see 6).

Input was not used. Button skip and any title-state input were not traced.

## 2. Picture mapping (measured per row parity)

- Even output rows of vsync `f`: picture `i = (f - 7574) // 2`.
- Odd output rows: picture `j = (f - 7575) // 2`. So on even `f` the odd rows show picture `i - 1`; on odd `f` both
  parities show picture `i`.
- This differs from the movie's weave (movie: odd rows from `k + 1`). Measured by the best correlation per row parity
  on frames 7592-7617 and by the PSNR of both rules.
- Frame 9328 is the half-field exception: odd rows = picture 876, even rows black, no logo (38.96 dB).
- Pictures beyond the file (above 934) are clamped. Not reached: the cut is at 876.
- Kernel and bias: the same 4x4 kernel as the movie (`compose_movie.KERNEL`, `KERNEL_BIAS`). Same mechanism is
  assumed **[guess]**; the title frames match it at 36-54 dB without refitting.
- CSC: BT.601 limited, swscale/`rgb24` as for the movie (`yuv420p`, 640x448 progressive).

## 3. Fades

- No GS fade stage. The fade-in is the picture itself (pictures 0-12 brighten by content).
- The only other brightness change is the logo layer (section 4) and the 9328 field cut.
- Brightness check: on 7598-7611 the oracle frame mean equals the picture mean within about 1-3 %, so no separate gain.

## 4. Logo overlay (recipe)

Measured: the static residual of the picture model (`oracle - model` on 8000-8400) shows the title logo
(Japanese KAIDO logo), a rounded box with text below it (presumably "PRESS START"; text not read), and a
copyright line at the bottom (the PNG of the residual was viewed; see `build/native_ref/title/_resid_static.png`).

Blend model (fitted per pixel, per channel, over the even frames 8000-8398):

```
out = base * (1 - s * alpha) + s * alpha * L        (rounded, clipped 0-255)
```

- `alpha[y][x][c]` = 1 - slope of `oracle` on `base` over time; `L` = intercept / alpha. Median alpha is 0.05;
  the logo strokes reach 0.6-1.0. Border 10 px: alpha 0.
- `s(f)` = least-squares strength of the layer on frame `f`: 0 before 7598, about 0 (-0.03..-0.08, picture
  brightness not logo) from 7602 to 7654, ramp to 1.00 at 7810, 1.00 (+-0.02) to 9327.
- Logo static check: the box residual (rows 245-285, cols 195-450) after the fitted layer has std 0.12 over
  7810-9327, so the box does **not** blink in that window (text not read, so a per-glyph blink cannot be excluded).
- **[open]** The layer `alpha`/`L` is a data fit from oracle frames. Its source is not identified: a GS sprite or
  texture drawn with alpha, presumably from the title's UI resource. `kaido_ui.py` was not used for this (time).
  Until the resource is parsed, ship the layer as a 448x640 RGBA asset generated from the oracle (not game data in
  git) or re-derive it in the native port from the UI resource.

Accuracy: the table fits `alpha`/`L` on 8000-8400 (in-sample) and uses the per-frame `s(f)` from the oracle frame
itself. Holdout with `s = 1` on 8402-8598 (step 20): 37.5-38.5 dB. A native TitleScene needs the `s(f)` table
(section 1 values, linear between samples).

## 5. Audio

- `01_TITLE.PSS` has its own PCM track in the same layout as the movie: private stream 1, `SShd` (codec 1,
  48,000 Hz, 2 channels, interleave 512), body `SSbd`, 6,164,480 bytes = 1,541,120 frames = **32.11 s**.
- First audio PTS 3804 (0.0423 s), same as the movie start. Sample 0 at vsync 7574 **[guess]**.
- The audio runs 32.1 s; the picture cut is at 29.3 s (9328 - 7574 = 1754 vsyncs). The cut is not the end of the audio.
  **[guess]** the title audio plays until its end, and the cut is picture-only.
- Channel order: L first, as for the movie **[guess]**.
- Background music from the sound driver (other than the PSS track): **not checked** (no FILETRACE scan for
  sound-data reads in this window; the native port has no sound driver).

## 6. Open questions

1. Why the title is cut at picture 876 (9328) and the movie at 3198 (7357), while both files still have data
   (the read was not finished). Same cause as the movie cut (opening_movie.md, section 5). **[open]**
2. Logo source: which UI resource or GS texture, and whether the box text blinks at a period longer than the sampled
   window (it did not in 7810-9327).
3. Whether the title audio is started at 7574 and whether it is cut at 9328 (not traced).
4. Kernel mechanism (same open question as the movie).
5. Behaviour on button press (not tested; no input was given).
6. The next `00_OP` cut after the restart: the movie rule predicts 15948 (9552 + 2 * 3198). Not checked (window ends
   at 10099).

## 7. Verification (what the tool does)

`python -I native/tools/compose_title.py --ffmpeg <ffmpeg.exe> --table` (about 4 minutes; writes
`build/native_ref/title/pics_rgb24.raw` and `overlay.npz` on the first run).

| Section (frames) | n | min (dB) | mean (dB) |
|---|---|---|---|
| Fade-in, pictures 0-12 (7574-7597) | 24 | 49.70 | 65.28 |
| Picture ramp, no logo (7598-7657) | 60 | 41.80 | 44.29 |
| Logo fade-in (7658-7809) | 152 | 36.18 (7689) | 37.95 |
| Hold (7810-9327) | 1518 | 37.10 (8633) | 38.34 |
| Cut frame 9328 (odd rows) | 1 | 38.96 | |
| Black 9329-9551 | 223 | (all black) | |
| 00_OP restart 9552-10099 | 548 | 43.55 (9856) | 49.24 |
| **All 7574-10099** | **2526** | **36.18** | **45.71**, 0 frames below 35 dB |

Native port checks against these numbers are not done yet. Use `--frames FROM TO --out DIR` to dump frames.
