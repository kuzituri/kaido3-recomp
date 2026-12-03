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
| 7658-7810 | Logo fades in (video content; fitted "strength" values of the old overlay model: 0.02 at 7658, 0.29 at 7674, 0.57 at 7698, 0.70 at 7706, 1.00 at 7810, not a game quantity). |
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
- Kernel: the exact GS field model of section 4 (same mechanism as the movie, bit-exact on both).
- CSC: BT.601 limited, swscale/`rgb24` as for the movie (`yuv420p`, 640x448 progressive).

## 3. Fades

- No GS fade stage. The fade-in is the picture itself (pictures 0-12 brighten by content).
- The only other brightness change is the logo fade, which is video content (section 4), and the 9328 field cut.
- Brightness check: on 7598-7611 the oracle frame mean equals the picture mean within about 1-3 %, so no separate gain.

## 4. Logo, "PRESS START BUTTON" box, copyright: part of the video, not an overlay

**There is no overlay.** GS trace of vsync 7655-7712 (`PS2X_TRACE_GS=1`, 58 vsyncs, 120 draws each, identical
structure; `PS2X_TRACE_FILES=1` shows only `sceCdStRead` of `01_TITLE.PSS`, no other file is read between 7300 and
7700) contains only the movie pipeline per vsync:

1. 20 flat black strips (clear of fb0, 640x448),
2. 40 textured triangles (tbp 8992, CT32, 128x128 tiles, `tme=1 abe=0`, vertex colour 128,128,128) = the decoded
   picture, uploaded as 16x16 RGB32 blocks (GSTRANS dbp 8992, 3,360 blocks per 3 vsyncs; EE source = IPU output ring),
3. 20 + 20 strips of 32 px, fb0 (tbp 0, 640x448) -> field buffer (fbp 140 / 210 alternating), `abe=1`,
   ALPHA `Cs*FIX/128` (FIX 0x40) then `Cs*FIX/128 + Cd` (0xA8 / 0x68), v = 9 and 25 (even vsync) or 1 and 17 (odd vsync).

No sprite, no UI container, no CLUT texture, no alpha-blended logo draw exists. The logo (KAIDO + Japanese logo), the
rounded "PRESS START BUTTON" box with its text, the copyright line and the fade-in of the logo (pictures ~42-118) are
**inside the MPEG-2 pictures** of `01_TITLE.PSS`: decoded picture 60 already shows the logo, picture 500 the whole
title (checked by viewing `pics_rgb24.raw`, and in the EE RAM dump at vsync 7701 the IPU output ring contains the
logo at full contrast). The "PRESS START" text is therefore a pre-rendered part of the video (not UI message text, not a
TIM2 picture). There is no blink (the video is static in the hold apart from the drifting squares). The fade of the
logo is the video's own fade (picture content); nothing in the game code fades it. It disappears at 9328 because
the title stream is cut there (section 1).

The previous "overlay" (per-pixel alpha/L fitted on frames 8000-8400 plus a per-frame strength) was the error of the
fitted 4x4 kernel of `compose_movie.py` on sharp edges (logo strokes, box outline, text), not a layer. It is removed.

### Exact field model (replaces the fitted kernel; bit-exact against the oracle)

Per output row y (full 448-row frame), T = picture shifted left by one column (x+1; column 639 and rows >= 448 read black):

```
pass(y, fr, d) = (T[y+d] * (16 - fr) + T[y+d+1] * fr + 8) >> 4          d = 0, 1
out(y)         = (pass(y, fr, 0) >> 1) + (pass(y, fr, 1) >> 1)            fr = 9 for even y, fr = 1 for odd y
```

Derivation (facts from the trace): the field copy draws strips with texture v = 9 (pass 1) / 25 (pass 2) on even vsyncs and
1 / 17 on odd vsyncs, 1/16 texel units, 2:1 minification (uv 0..7177 over 224 rows), bilinear 4-bit weights, each pass
`(Cs * 0x40) >> 7` (+Cd for the second): hence the two `>>1` and the `+8` rounding of the bilinear. The vertices sit at
x - 0.5 so the horizontal sample is exactly on a texel edge (one-column shift, no horizontal blur). Even output rows come
from the field written on an odd vsync (v offset 9/16 -> fr 9), odd rows from the field of an even vsync (fr 1); the picture
of each field is the row-parity mapping of section 2. The same model reproduces the 00_OP restart bit-exactly (99 dB)
with the movie rule (odd rows k+1 on odd m). Residual: output row 0 of the title differs slightly (63 dB frame), cause not
looked at.

Result: `compose_title.py` has no fitted data; the kernel of `compose_movie.py` (fitted, 43-54 dB) is superseded by this model
for any picture pair (not re-run on the movie table).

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
2. ~~Logo source~~: resolved, it is in the video (section 4).
3. Whether the title audio is started at 7574 and whether it is cut at 9328 (not traced).
4. ~~Kernel mechanism~~: resolved (section 4).
5. Behaviour on button press (not tested; no input was given).
6. The next `00_OP` cut after the restart: the movie rule predicts 15948 (9552 + 2 * 3198). Not checked (window ends
   at 10099).

## 7. Verification (what the tool does)

`python -I native/tools/compose_title.py --ffmpeg <ffmpeg.exe> --table` (about 2.5 minutes; reads/writes the picture caches
`build/native_ref/title/pics_rgb24.raw`, `build/native_ref/movie/pics_rgb24.raw`). PSNR over the full frame excluding x = 639.

| Section (frames) | n | min (dB) | mean (dB) |
|---|---|---|---|
| Fade-in, pictures 0-12 (7574-7597) | 24 | 50.53 | 96.98 |
| Picture ramp (7598-7657) | 60 | 72.68 | 95.26 |
| Logo fade-in (7658-7809) | 152 | 62.68 | 64.53 |
| Hold (7810-9327) | 1518 | 51.76 (8588) | 64.12 |
| Cut 9328 and black 9329-9551 | 224 | 63.12 | 90.77 |
| 00_OP restart 9552-10099 | 548 | 99.00 | 99.00 (bit-exact) |
| **All 7574-10099** | **2526** | **50.53** | **75.12**, 0 below 35 dB, 784 bit-exact |

Use `--frames FROM TO --out DIR` to dump frames. Remaining mismatch in the title section is below 1 LSB in places (row 0, and
the picture-decode difference between FFmpeg and the IPU, which is exact in most frames).
