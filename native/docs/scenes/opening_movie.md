# KAIDO opening movie (`MOV\MV0\00_OP.PSS`): spec for the native MovieScene

Facts are measured on the oracle (recompiled game + GS emulation, GL backend, frame dumps
`build/native_ref/frames_movie/`) and on the disc file. Guesses are marked **[guess]**.
Details and evidence: `native/docs/FORMATS.md` section 8.
Reference code: `native/tools/compose_movie.py` (Python prototype, PSNR table below).

## 1. Timeline (oracle vsync numbers; presented frame index = vsync index)

| Vsync | Event |
|---|---|
| 834 | First `sceCdStRead` of `00_OP.PSS` (lbn 0x1D55EA), 32-sector requests. |
| 960 | Picture 0 slot. Frames 960-971 are black. |
| 972-991 | Fade-in: pictures 4-15 are dark (the picture content itself is dark, no separate fade stage). |
| 992 | First movie frame with content (picture 16). |
| 992-7356 | Movie. Picture `k` is shown from vsync `960 + 2k`. |
| 7357 | Half-brightness transition frame (not reproduced by the model). |
| 7358 | Oracle black. Pictures 3199-3237 are not shown (see 5). |
| 7366 | The stream read of `00_OP` reaches end of file. |
| 7448 | Stream read of `01_TITLE.PSS` starts (lbn 0x1E4D54). |
| 7357-7573 | Black. |
| 7574-7578 | `01_TITLE` fades in (its picture 2 matches oracle frame 7578). Next screen after the movie; not analysed further. |

Movie content in the oracle: vsyncs 992 to 7356 (6,365 vsyncs, pictures 16 to 3198).
The file holds 3,238 pictures (108.04 s at 29.97 fps). The oracle shows pictures 0-3198 and
not 3199-3237.

Skip: no input path exists in the stub (`MPEG.cpp`). Whether the game skips on a button is not
determined here (not tested).

## 2. Picture to output frame (measured)

- `k = (f - 960) // 2`. On **even** vsyncs the output is picture `k` in full.
- On **odd** vsyncs the output is a row weave: output row `y` (absolute, 0-based) comes from picture
  `k` when `y` is even and from picture `k + 1` when `y` is odd. The 4x4 kernel below is applied to
  the woven source, as the fit was done that way.
- Picture rate: one picture per 2 vsyncs (29.97 fps at the NTSC vsync). Frame 992 = picture 16,
  frame 2000 = picture 520, frame 7356 = picture 3198.
- Check: the search over every movie frame (992-7356) gives the predicted picture index on every
  frame, with no drift. Only frames 7357 and later (black) are not explained by the rule.
- The 448-row picture is **progressive**; the seam at rows 223/224 is picture content. It is not a
  field boundary (an earlier note saying "two stacked halves" was wrong).

## 3. Colour conversion (measured)

- BT.601, limited range (Y 16-235, C 16-240), which is FFmpeg's default for `smpte170m` tagged
  pictures. The stream is yuv420p, 640x448.
- Comparison on oracle frame 1000 with the same fixed kernel:
  - FFmpeg `rgb24` (bilinear chroma, `-pix_fmt rgb24`): **53.9 dB**
  - numpy, BT.601 limited, nearest chroma: 46.7 dB
  - numpy, BT.709 limited, nearest chroma: 46.5 dB
  - numpy, BT.601 full range, nearest chroma: 24.0 dB (rejected)
- The per-channel cross-matrix fit adds only about 1 dB, so the output is effectively identity
  across channels after conversion.
- Chroma upsampling matters (about 7 dB between nearest and bilinear). Use bilinear chroma.
- No dither was detected (not tested separately; the residual is explained by the kernel fit).

## 4. Spatial kernel (fitted, mechanism open)

One 4x4 linear kernel applied to RGB (rows dy = -1..2, cols dx = -1..2), plus bias:

```
dy\dx   -1       0       +1      +2
-1    -0.002  -0.020  -0.008  -0.009
 0     0.042   0.030   0.392   0.049
+1    -0.075  -0.018   0.428  -0.081
+2     0.031   0.010   0.191   0.038
bias  -0.302
```

The dominant taps are one column (dx = +1, a one-pixel horizontal offset) and three rows
(weights 0.39, 0.43, 0.19: a vertical sub-pixel interpolation). The small negative lobes make it
a mild sharpen. **[open]** The mechanism is not identified (candidates: GS texture filter with
an offset, or the game's own resampling of the picture). The kernel is data, not derived.

## 5. Output end and audio

- Oracle cut: frame 7357 is a half-brightness transition, black from 7358. Pictures 3199-3237 (39 pictures, 1.3 s) are never shown.
  The `00_OP` read reaches end of file only at vsync 7366, so the cut comes before the file ends.
  The stub's end-of-stream logic (`sceMpegIsEnd`, `kaido3MpegDrainQuery` in `MPEG.cpp`) is not
  confirmed as the cause. **[open]** On real hardware these pictures may show.
- Audio runs 0.042 s to 109.03 s (5,232,128 samples per channel at 48 kHz). Video runs
  0.042 s to 108.04 s.

## 6. Audio layout (verified)

- Private stream 1 (`0xBD`) PES payloads, first 4 bytes `FF A0 00 00` removed; concatenated they
  form an `SShd` container: codec 1, 48,000 Hz, 2 channels, interleave 512 bytes, body `SSbd` at 0x20,
  body size 20,928,512.
- Body: 1024-byte blocks `[512 bytes L][512 bytes R]`. Samples are **int16 little-endian** (PCM).
- Layout check: block-boundary discontinuity ratio is 0.98 for the 512-byte layout (no jump at
  block edges) and 17.5 / 18.9 for 256 and 1024. The 512 layout is confirmed.
- Channel order: L first (from the layout; the data does not show it) **[guess]**.
- WAV of the first 10 s: `build/native_ref/movie/audio_10s.wav` (not tracked).

## 7. Sync

- First audio PTS = 3784 (90 kHz) = 0.042044 s; first video PTS = 0.042044 s. Audio sample 0 and
  picture 0 start together: **start offset 0**.
- Audio period 109.03 s, video 108.04 s. The audio is about 1 s longer than the picture stream.
- The oracle shows picture `k` at vsync `960 + 2k`. If the vsync is NTSC 59.94 Hz **[guess]**, the
  picture spacing is 2 / 59.94 s = 33.37 ms, the same as the PTS spacing 1001/30000 s.
- **[open]** Whether the original SPU output lags the picture (not traced).

## 8. C++ recipe (for the native MovieScene)

1. **Demux** the PSS in our own code: packs at 0x4000 multiples (`00 00 01 BA`), PES `E0` = video
   ES, `BD` = audio. Strip the 4-byte audio sub-header, concatenate, parse `SShd` / `SSbd`
   (section 6).
2. **Video decode**: pinned LGPL FFmpeg n8.1.4 (`native/tools/fetch_ffmpeg.ps1`), `avcodec` with
   `AV_CODEC_ID_MPEG2VIDEO`. Keep the decoded picture in yuv420p, 640x448, as 8-bit planes.
   Decode ahead by a few pictures on a worker thread.
3. **Colour**: convert to RGB on the CPU with `swscale` (BT.601 limited, bilinear chroma), which is the
   reference used here, or in a shader (see 4 for the kernel and 3 for the limits). Shader CSC not
   measured yet.
4. **Frame selection** (per presented vsync `f`): `k = (f - 960) >> 1`.
   - even `f`: source = picture `k`
   - odd `f`: rows with even `y` from picture `k`, rows with odd `y` from picture `k + 1`
   - black for `f >= 7358` (frame 7357 is a transition the model does not reproduce), and for `f < 960`.
5. **Filter**: the 4x4 kernel and bias (section 4) on the selected source, clamp to 0-255.
6. **Upload** the 640x448 RGBA frame to the GS-independent output texture and present it on the vsync
   that `f` names.
7. **Audio**: SDL3 audio stream, S16, 48 kHz, 2 channels, fed with the de-interleaved PCM. Start
   it on the same tick as picture 0 (PTS 0.042 s = sample 0). Present picture `k` at its vsync
   `960 + 2k`. Do not resample; keep the 60 Hz tick as the clock and let the audio ring absorb the
   0.1 % difference between 29.97 fps and the PTS spacing. **[guess]** on the drift handling.

## 9. Oracle comparison

PSNR of the prototype against `frame_NNNNN.ppm`, interior 10 px margin, RGB, all movie frames:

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

## 10. Open questions

1. Cause of the cut at vsync 7357/7358 (3,198 of 3,238 pictures shown).
2. Mechanism of the 4x4 kernel (GS filter or something else).
3. Whether the GPU shader CSC matches the swscale reference (not measured).
4. Button skip (not traced).
5. Channel order of the audio (assumed L first).
6. Next screen after `01_TITLE` (not analysed).
7. Frame 7357 (half-brightness transition): not modelled, 4.5 dB.

## 11. Native status (MovieScene, implemented)

Code: `src/formats/pss.*` (PSS demux, read through the VFS in windows), `src/formats/mpeg2_decoder.*` (pinned
LGPL FFmpeg: avcodec parser and mpeg2video, swscale to RGBA), `src/scenes/movie_scene.*` (timeline, audio),
`src/scenes/main_scene.*` (boot then movie), `src/platform/audio_out.*` (SDL3 stream, WAV dump),
`shaders/movie_ps.hlsl` (weave and 4x4 kernel on the GPU).

- **Colour conversion is on the CPU** (swscale, bicubic flags, default BT.601 limited, the same path as
  `ffmpeg -pix_fmt rgb24`). The GPU YUV to RGB conversion was **not** attempted; the decision allowed the
  swscale fallback once the GPU result is compared. The GPU does the row weave and the 4x4 kernel.
- Frame 7357 = picture 3198 on the even rows, black on the odd rows, through the same weave pass (the
  raw picture gives 24 dB, the kernelled one 40.4 dB; the oracle's even rows are a kernelled picture).
- Audio: pushed 800 stereo frames per 60 Hz tick from frame 960, with a 1600-frame prime. Sample 0 is at
  frame 960. The audio runs until the end of the stream (5,232,128 frames).

Verification (fixed-step D3D12 capture of frames 0-7599, `native_ref/native_movie`; `compare_native.py`):

| Range | Result |
|---|---|
| Boot 0-959, LOAD (uncropped) | min 48.21 dB (>= 48) |
| Boot 0-959, fades B-F | min 37.23 dB (>= 37.2) |
| Movie 960-7356 (crop 10) | min 36.59 (frame 2960), mean 45.86, none below 35 dB. Identical to the Python table. |
| Frame 7357 (transition) | 40.36 dB |
| Black 7358-7573 | min 62.61 dB. The oracle has LSB noise (about 3 % of pixels at 1). |
| 7574-7599 | the title fades in (not reproduced: black, 8-30 dB) |

- Native against `compose_movie.py` per frame (960-1099): max difference 0.010 dB.
- Vulkan vs D3D12: all 7600 frames byte-identical.
- Audio: `--audio-dump` of frames 0-1599 (since 2026-12-23 the dump starts at tick 0, so movie sample 0 is at tick 960; see `../sound.md`), first 10 s compared with `build/native_ref/movie/audio_10s.wav`:
  960000 of 960000 samples identical (offset 0).
- Live run, 7600 frames: 60.00 fps over the movie section, average 59.95 fps over the run. Decode 1.31 ms average,
  4.4 ms maximum per picture; 3200 pictures decoded (one extra for the transition).
- Fixed-step capture of 7600 frames: 19-28 s wall (the PPM write dominates).

Open:
1. GPU YUV to RGB conversion (decision in the plan; not done, swscale is used).
2. ~~The 4x4 kernel mechanism~~: replaced by the exact field copy (update below).
3. Frames 7574+ (the title fade-in) are black.

### Update (2026-12-03): exact field copy, attract cycle

- The 4x4 kernel is replaced by the exact GS field-copy model (`title.md` section 4, `shaders/movie_ps.hlsl`):
  integer bilinear taps on the one-column-shifted picture, row parity selects picture A (even rows) or B (odd rows).
  The 00_OP cadence is unchanged: even frames show picture `k = (f - 960) // 2` on all rows, odd frames take even
  rows from `k` and odd rows from `k + 1`. Frame 7357 is picture 3198 on the even rows, black on the odd rows.
- The scene is now one attract cycle of 8592 frames from frame 960 (`MovieScene`, see `title.md` section 8): 00_OP
  (960-7357), black, title (7574-9328), black, and 00_OP again from 9552 (frame `f` shows movie frame `f - 8592`).
- Verified (D3D12 fixed-step, 10100 frames, `--drop-last-col`): 00_OP 960-7356 min 99.00 dB, mean 99.00 (6397 frames
  bit-exact; previously min 36.59, mean 45.86 with the fitted kernel). Restart 9552-10099 min 99.00 (bit-exact). Frame
  7357 65.85 dB (was 40.36). Native against `compose_title.py`: 380 frames (9320-9699) and 340 frames (7560-7899)
  identical, max difference 0 LSB.
- Vulkan: all 10100 frames byte-identical to D3D12. Audio: the first 10 s of the 00_OP track match
  `compose_movie.py` (exact), see `title.md` section 8.

## 12. Times of PCSX2_ref (2026-12-23), used by the native build

One save state per cold boot, no input, pad-poll count c. Pictures compared with native frames; the sound found in the SPU2 input buffer.

| Event | c | cycle offset |
|---|---|---|
| 00_OP picture 0 | 942 (native frame 960) | 0 |
| 00_OP goes black | between 7388 and 7394 | 6449 +-3 |
| 01_TITLE picture 0 | 7443 | 6501 (oracle: 6614) |
| 00_OP picture 0 again | 9345 | 8403 (oracle: 8592) |

- The oracle's black gap before the title was 1.9 s too long, and so the title music came 1.9 s late.
- Sections 1 to 9 of this file, title.md and `compare_native.py` keep the oracle's times: they describe the oracle's dumps.
- In PCSX2_ref the sound of both films starts 26 .. 28 frames after picture 0. Native starts them together, as the time stamps of the
  files say. **[open]** whether the console has that lag too.

## Full-frame check and the oracle's black last column (2026-12-03)

- **[fact]** The oracle's column x=639 is exactly 0 in all 6397 movie frames (960-7356). Native draws the picture there (column 639 follows column 638). This is an edge artefact of the emulated GS's sprite coverage, the same family as the x=639 fade quirk of the copyright screens. The native port does not copy it.
- **[fact]** No movie frame matches better at any integer shift (dx, dy in -2..2), so there is no misalignment. Top and bottom rows are bit-exact, and the left edge is about 40 dB.
- **[fact]** Full frame without column 639 (`compare_native.py --drop-last-col`): min 36.81 dB (frame 2960), mean 46.09 dB, 0 frames below 35 dB. With the column included, the minimum is 28.7 dB, entirely due to that column.
