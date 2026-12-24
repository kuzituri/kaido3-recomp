# KAIDO THEATER (screen 0x0E, HOME item 6)

Code: `theater_state.*` (timeline), `theater_art.*` (2D), `theater_scene.*` (input, sound, film), `film_clip.*` (a PSS film, shared with
the opening). Constructor in the game: FUN_0027BB60. The screen has no music: OK on HOME stops that of HOME, which starts again with HOME.

## 1. Pages

| Page | Package | Sequences | Input |
| --- | --- | --- | --- |
| backdrop | 19694 | 0x340 in, 0x341 loop; both start again with the menu page | |
| menu | 19695: highlights 7+i, label 18 (msg 0xF3B+i), help msg 0xF40+i | 0x342 in, 0x343 title, 0x344 out | LEFT / RIGHT, wraps |
| MOVIE | 19696: highlights 4+i, pictures 10+i (frame = entry + 2), arrows 27, label 25 (msg 0xF47+i) | 0x345 in, 0x346 title, 0x347 / 0x348 scroll (11), 0x38B out | LEFT / RIGHT, 40 entries, wraps; cursor and strip are kept |
| SOUND TEST | 19697: lines as below, names msg 0xF70+i | 0x349 in, 0x34A out, 0x34B / 0x34C scroll (6) | UP / DOWN, 55 entries, stops at the ends |
| S.E. TEST | 19698: names msg 0xF6F with the number | the same | UP / DOWN, 20 entries |

- Lists: 8 lines of 32 from y 96, cut to y 96..344; number msg 0x3F1 in blue; loudspeaker (parts 0..8, sequence 0x39D) on the line of the
  entry that plays. From the third label of a scroll the highlight stands at full strength. The strip of MOVIE is cut to x 56..584.
- SOUND TEST: OK plays the entry from its start, CANCEL stops it, a second CANCEL goes back. S.E. TEST: every move stops the sound.
- Entry to song: FUN_0027B770; entry to program and note of bank 0: FUN_0027B690 / FUN_0027B650; entry to film: FUN_0027B960, an index in the file table of the ELF at 0x3B1B84 (0 = 00_OP,
  1..38 = 03_CRS01 .. 08_STF02, 39 = 02_CNQOP).
- RIVAL BATTLE is a race (screen 0x24) and is not ported: OK gives the "blocked" sound.

## 2. Films

OK fades out for 40 labels, then the film plays with a fade-in of 30. Only START ends it (fade-out of 30, from where the fade-in is); after it,
or at the end, MOVIE comes in again. The waits for the disc are there only with the waits for comparison (`load_waits.h`).

Position of the picture, by least squares of the PCSX2_ref screen on the decoded picture (weights in 1/32, films at four moments, 50 to 55 dB):

| Rows | Weights | Rows of the picture |
| --- | --- | --- |
| even | 7, 16, 9 | y-1, y, y+1 |
| odd | 15, 16, 1 | y, y+1, y+2 |

No column shift. The weights are those of `title.md` section 4; the oracle is one column further and, on even rows, one row lower.
`movie_ps.hlsl` follows PCSX2_ref, so it is no longer bit-exact against the oracle. The odd field shows the picture after that of the even
one; both rows are compared with the plain captures, as the film has no field phase.

## 3. Compared with PCSX2_ref (2026-12-24)

- Way in, menu, strip, lists, marks, way back to HOME: 39 dB or more, both fields. In captures taken at the moment of a press one of the two fields
  is a blend of two states: 31.7 to 34.4 dB in that field, 43.9 dB or more in the other.
- Film HAKONE OPEN: 43.9 to 62.7 dB. Opening film 48.5 dB or more, title 37.4 dB or more with the same shader.
- S.E. TEST with the loudspeaker 35.4 dB or more. The mark goes in PCSX2_ref after 3 labels at some presses, while the same sound keeps it
  for 11 or more at others (the game polls the state of the voices); the native version shows it as long as a voice sounds.
- D3D12 and Vulkan: 1100 frames of the menus and lists and 260 frames of a film are identical.
- Sound: played, restarted and stopped as pressed, checked in a dump of the output, also a film skipped and to its end without the waits; not compared with a recording of the game.
