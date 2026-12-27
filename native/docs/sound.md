# Sound

Everything is read from the user's disc at run time; no sample, song or curve is stored in this repository.
Evidence: EE code of the game (Ghidra), and EE RAM plus SPU2 registers from save states of PCSX2_ref.

## 1. Parts (`native/src/audio/`)
| File | Role |
|---|---|
| `spu_voice` | one SPU2 voice: PS-ADPCM, gaussian interpolation (constants of the hardware), ADSR, 15-bit volume |
| `sound_bank` | "IECSsreV" bank: header entry `0xB38 + n`, sample body entry `0xB7F + n` |
| `synth` | 16 ports x 16 channels, 240 message ticks per second (200 frames at 48 kHz), 48 voices, at most 8 per port (24 on the port of a sequenced song) |
| `sequence` | sequenced songs: MIDI-like events played on the synth, stepped on its message ticks |
| `reverb` | the effect unit of the sound chip, "studio large"; heard while a sequenced song plays and in tunnels |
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
| HOME, GARAGE, TUNE UP, TEST RUN menus | 1 by day, 2 by night (save +0xD14), 3 while a rival waits (below) | old song stops 42 after OK, new one heard at 78 = 15 after the first visible picture |
| race | table in the ELF (`FUN_001E0D50`): a rival whose mark (record +0x17D) is 3 or 9 .. 15 has a song of its own (0x10 .. 0x15); else by weather and night, else one of three | menu music stops 42 after OK; asked for on the first race frame, heard 16 .. 21 later (190 before GO) |
| course lists of LONG / SHORT COURSE and their option pages | sequenced: 0x47 by day, 0x48 by night (`FUN_0020C640`) | old song stops 41 after OK, this one starts one frame later; cut 42 after CANCEL or the OK of the race; song 1 / 2 from its beginning 66 after CANCEL |
| race ambience (second stream) | table in the ELF (`FUN_001E0C40`): course, night, weather, and a second song for the pause menu (scenes/race_pause.md); none on the test course | heard 30 after the first race frame |

Volume: `0x3998 * option / 15` on the left, `63/64` of that on the right. Ambience: a further `int(option * 0.4 * m)`; `m` is
0.90..0.98 by exhaust part, the native build uses 0.95 for all. The options are save +0x21D6C (music) and +0x21D6D (effects).

### Sequenced songs
Songs from 0x47 on are not streams (the film needs the disc): table 0x3BEA80, song 0x47 + n = bank header `0xBC6 + n`, bank body `0xBCA + n`,
sequence `0xBCE + n`; 0x49 and 0x4A belong to other screens. They play on port 10 with 24 voices and port volume 0x100 (measured with the
option of the reference save). Scaling it by `option / 15` is a choice of native, not compared: the volume command of the game would give
`0x180 * option / 15`. The effect volume is 0xFFF while they play, else 0.

File: "Vers", "Sequ" and "Midi" blocks; offset of song 0 at Midi +0x10; the song has u32 offset of its events, u16 ticks per quarter note.
Events are MIDI with running status and these rules (module MODMIDI): 0x8n has only the note; when bit 7 of the last data byte is set, no
time follows (0); tempo is FF 51; controller 99 = 0 with controller 6 = id marks a loop start, 99 = 1 with 6 = id and 38 = rounds (0 = for
ever) its end.

PCSX2_ref starts the song about 130 frames after OK, during its black loading screen; native has the data at once.

### Song 3
FUN_0020CBD0: a rival with mark 9 .. 11 (rival table +0x17D) whose status in the save is not 0, who is not beaten yet, and whose course is of
the stage of the last open LONG COURSE or a later one (stages FUN_00327FB0). `RivalTable::rival_waits`. With the reference save PCSX2_ref
chooses song 2 and native too; a save where a rival waits was not at hand.

### Tunnels
FUN_001CD910 / 001CD720: course 3 (section 0, points 48..57) and course 15 (section 1, points 12..37) have a tunnel, pairs of {section, point}
at 0x3BE920 / 0x3BE930. Inside, the effect volume goes up by 511 a frame to 0x3FFF, outside down to 0. Only voices whose sample has the
effect bits are heard through the unit. Taken from the code and tried in native (outside the tunnel the output is identical to that
without the effect); not compared with the registers of PCSX2_ref.

## 3. Menu sounds
START, cross or circle on the title give sound 4 at once (FUN_00328720, film 1 of the list); in the opening film there is no sound.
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
+0xF).

View from the driver's seat (`Listener::seat`, `place()` in `car_sound.cpp`): every cue of the car sound object `*(0x4C9780)` has a second
entry 0x18 bytes after the first. Road and tyres use port 2 (the bank three entries before that of port 1), car sounds port 4 (0xB3A),
the engine port 9 (0xB61 + class and variant) with the same programs, keys and curves. The off-road bank takes the next program, with a
layer table of its own (0x3BE5E8, four layers; outside 0x3BE2B8, one), the blow-off valve the next key, thunder program 0x11 of port 0
in place of 0x10. A change of the view ends all car sounds and starts them from the other entries (FUN_001DD760). System save +0x21D70
not 0 keeps the outside sounds. Curves are at `*(*(0x3BE280 + 8 * class) + 4 * variant)` in the ELF. The distance volume of the camera counts in the note-on
velocity, in the voice velocity and in the channel volume; pan and doppler follow the camera in use.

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
- Song 0x48, four save states at ticks 3661 .. 32169 of the sequence: offset, pitch, both volumes and ADSR in all 176 voice registers of the song
  (sounding or ended) equal those of a note native had started by then; never
  more than 21 voices. Effect unit: its registers equal the preset; the level in its work area is within 8 % of the sum of both cores and
  correlates 0.76 .. 0.93 (notes start up to a few ms apart). The original has one unit per core, and that of core 1 has the two crossed
  reflections swapped; native has one unit for all voices.
- Song 0x47 (day) was only played, not compared: the reference save is at night.
- Not compared, only taken from the game's code: landing, bumps, rain banks, ambience, races on other courses.
- `cut()` in `car_sound.cpp`: the game's float unit cuts products toward zero, which changes some volumes by one step.

- View from the seat (course 1, dry): engine, turbo and road voices equal in volume, pitch and ADSR standing and at two moments of driving;
  at a third the pan differs by one step. Not compared: off-road, squeal, rain and thunder from the seat.

- Start of the race music and ambience: traced in PCSX2_ref on TEST COURSE, LONG COURSE (night) and SHORT COURSE. The first version started it 106
  frames too late (the first race frame had been estimated wrongly).
- A song is read ahead when it is asked for (`BgmStream::prepare`): a first read from an idle USB hard disk takes about 0.1 s.

- Menu songs are placed by the picture, not by the press: PCSX2_ref needs longer to load a screen than native does, so times from the press
  made them late (title music by 46 frames). Measured with one save state per boot, because holding the game changes its loading times.
- Live runs: when the queue of the movie sound stays longer than its lead for a second (after a stall), the surplus is dropped.

## 6. Open points
- Sounds of other cars.
- The random choice among three race songs follows the tick of the request, so a scripted run always gets the same song.
