# Sound

Everything is read from the user's disc at run time; no sample, song or curve is stored in this repository.
Evidence: EE code of the game (Ghidra), and EE RAM plus SPU2 registers from save states of PCSX2_ref.

## 1. Parts (`native/src/audio/`)
| File | Role |
|---|---|
| `spu_voice` | one SPU2 voice: PS-ADPCM, gaussian interpolation (constants of the hardware), ADSR, 15-bit volume |
| `sound_bank` | "IECSsreV" bank: header entry `0xB38 + n`, sample body entry `0xB7F + n` |
| `synth` | 16 ports x 16 channels, 240 message ticks per second (200 frames at 48 kHz), 48 voices, at most 8 per port |
| `bgm_stream` | stereo PS-ADPCM songs: index entry `0xBD2`, data entry `0xBD3`, looped, read by a worker thread |
| `car_sound` | the player's car, one step per logic tick |
| `sound_system` | the facade the scenes use: `audio::sound()` |

Output is one SDL3 audio stream (48 kHz stereo). `--no-audio` opens no device, `--audio` opens one in a fixed-step run,
`--audio-dump FILE` writes a WAV from tick 0 (800 frames per tick), `--log-scene` prints the start of every song and voice.
A failure to open the sound is logged and the game runs without it.

## 2. Music
| When | Song | Timing (60 Hz frames) |
|---|---|---|
| title / mode select | 0 | heard 47 after the select screen is requested = 16 after its first visible picture |
| HOME, GARAGE, TUNE UP, TEST RUN menus | 1 by day, 2 by night (save +0xD14) | old song stops 42 after OK, new one heard at 78 = 15 after the first visible picture |
| race | table in the ELF (`FUN_001E0D50`): by weather and night, else one of three | menu music stops 42 after OK; asked for on the first race frame, heard 16 .. 21 later (190 before GO) |
| course lists of LONG / SHORT COURSE and their option pages | none | off 41 after OK, song 1 / 2 from its beginning 66 after CANCEL |
| race ambience (second stream) | table in the ELF (`FUN_001E0C40`): course, night, weather; none on the test course | heard 30 after the first race frame |

Volume: `0x3998 * option / 15` on the left, `63/64` of that on the right. Ambience: a further `int(option * 0.4 * m)`; `m` is
0.90..0.98 by exhaust part, the native build uses 0.95 for all. The options are save +0x21D6C (music) and +0x21D6D (effects).

## 3. Menu sounds
Bank 0 on port 0, program = sound: 1 countdown, 2 GO, 4 back, 5 OK, 6 cancel, 7 cursor, 8 blocked. The port volume is 0x100 until the
first race, then `0x180 * option / 15`. Countdown at race frames 32, 92, 152; GO at 210.

## 4. Car
| Port | Bank | Sounds |
|---|---|---|
| 1 | 0xB3F, rain 0xB40, other bad weather 0xB41 | road noise, tyre squeal |
| 3 | 0xB3B | turbo, exhaust flame, wall scrape and hits, landing, bumps |
| 5 | 0xB42 | blow-off valve |
| 6 | 0xB39 | off-road |
| 7 | 0xB43 + 5 * class + variant | engine: a base and a load part, up to 6 layers each, volume and pitch curves over the engine speed |

Engine class comes from the car data base (record +0x288, +0x2C4), the variant from +0x2E0 or the tuning levels (car record +0xB, +0xD,
+0xF). Curves are at `*(*(0x3BE280 + 8 * class) + 4 * variant)` in the ELF. The distance volume of the camera counts in the note-on
velocity, in the voice velocity and in the channel volume; pan and doppler follow the chase camera.

## 5. Checks (2026-12-23)
- Waveform, against an independent decoder: title song 0.9995 correlation on both channels (not swapped), its loop seam 0.9995, engine
  loop at idle 0.9995. At most 11 full-scale samples in any second of a race.
- Movie sound: 432000 frames identical to the build before the change.
- Against SPU2 registers of PCSX2_ref: music volume, pitch and ADSR; menu sounds 5 and 7, countdown and GO; engine at idle (volume
  equal, pitch equal or 1 step off); road, turbo and exhaust flame while driving; tyre squeal, off-road squeal, blow-off and the softest
  wall scrape in a run that leaves the road and hits the wall (the same register volumes appear in both).
- Off-road rumble: in 25 save states the register divided by the channel volume of the formula is constant (104.1) in 20; the others
  are 1 % or, right after wheels touched or left the ground, up to 15 % off (the register is one frame behind the state). Loud wall hits depend on the
  impulse of the crash, which differs between the two runs, so only the sample and the pitch were compared.
- Not compared, only taken from the game's code: landing, bumps, rain banks, ambience, races on other courses.
- `cut()` in `car_sound.cpp`: the game's float unit cuts products toward zero, which changes some volumes by one step.

- Start of the race music and ambience: traced in PCSX2_ref on TEST COURSE, LONG COURSE (night) and SHORT COURSE. The first version started it 106
  frames too late (the first race frame had been estimated wrongly).
- A song is read ahead when it is asked for (`BgmStream::prepare`): a first read from an idle USB hard disk takes about 0.1 s.

- Menu songs are placed by the picture, not by the press: PCSX2_ref needs longer to load a screen than native does, so times from the press
  made them late (title music by 46 frames). Measured with one save state per boot, because holding the game changes its loading times.
- Live runs: when the queue of the movie sound stays longer than its lead for a second (after a stall), the surplus is dropped.

## 6. Open points
- There is no way out of a race yet. Who adds one must also stop the race music, the ambience and the car (`SoundSystem` has no
  `race_end`).
- The ambience table has two songs per entry; the game switches between them at course events that are not traced. The first is used.
- HOME song 3 (a rival waits) and the sound of skipping the opening movie.
- Reverb in tunnels, sounds of other cars, the in-car camera banks.
- The random choice among three race songs follows the tick of the request, so a scripted run always gets the same song.
