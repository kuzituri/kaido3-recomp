# LONG COURSE and SHORT COURSE of the TEST RUN: courses, weather, night (2026-12-23)

Rules and addresses only (SLPM_660.22). Every number of a table is read at run time from the user's ELF / BUILD.DAT.
Checked against PCSX2_ref unless marked GUESS. Code: `src/game/course_table.h`, `src/game/corner_arrows.h`, `src/game/race_weather.h`,
`src/game/race_smoke.cpp`, `src/game/race_fx_params.cpp`, `src/scenes/race_course.cpp`, `src/scenes/garage3d.cpp`, `src/scenes/race_hud.cpp`.

## 1. Course table
- 0x3B0A90, 16 bytes per entry: package group, course resources, checkpoint lists, scene record. The index is made by FUN_0022A3D0 from course id,
  night and weather; id 7 = TEST COURSE, 8 = GYMKHANA (not implemented, by the user's wish).
- List entry -> course id FUN_0022A0C0 (0..10 LONG, 11..18 SHORT). Course id -> kind FUN_00229FE0.
- Race descriptor: race+4 course, +5 direction (0 downhill / clockwise), +6 weather, +7 night.
- Weather icon -> weather FUN_0022A200: fine 0, cloudy 3, rain 1, storm 4; courses 5 and 6 have snow 2 and blizzard 5 instead of rain and storm.
- Start: checkpoint list by direction, three points before the line (FUN_0034D250, FUN_001B5300).
- The original also checks the save for unlocked courses. Native shows all of them (open item).

## 2. Objects of a course
- START and GOAL gates: models named by the checkpoint entries, in course coordinates. The red lines (part 7) do not appear in the TEST RUN.
- Banners (FUN_0013A3D0): places by course 0x3B1510, models by weather and night 0x3B1570, pictures by race event 0x3B15A0. FUN_0018A7B0 moves the cloth;
  its two ends stay in place.
- Corner arrows: lists 0x3D6710 per course and direction, FUN_002007F0 / FUN_00200AD0 find the corners ahead (the look-ahead grows with the square of
  the speed), FUN_001F61A0 keeps at most two on screen. The wrong-way flag (0x18F0 & 0x20) is not handled.

## 3. Scene record (address from the course table)
| offset | meaning |
|---|---|
| +0x18, +0x20 | sky shown, hills shown (off in heavy rain and blizzard) |
| +0x24, +0x28, +0x34, +0x38 | sun angles, stretch of the ground glow (race_start.md 27) |
| +0x40, +0x48 | darkening and glare of the reflection map |
| +0x50, +0x54, +0x58 | car light: ambient, sun, from above (RGB bytes, 128 = 1) |
| +0x60 | background colour |
| +0x64, +0x68, +0x6C | course fog: colour, near, far (also used for the car) |
| +0x78, +0x7C, +0x80 | hills: fog colour, near, far |
| +0xDC, +0xE0, +0xE4 | sky: fog colour, near, far |

- The fog windows are groups of 0x14 bytes from +0x5C on: {draw distance, -, colour, near, far}; 0 course, 1 hills, 6 sky. FUN_0018EADC: far = the larger
  of 1.1 * draw distance and far. Group 4 is the window of the car runs in the old TEST COURSE trace, but on the other courses the car fits the course window.
- Fog on added draws uses FOGCOL 0, so it only dims them.

### 3.1 Blended course objects
Sub-part header of a type: +0x48 PRIM, +0x50 ALPHA, +0x60 TEST. With PRIM bit 0x40 the object is blended: ALPHA 0x44 mix (the joints between road
surfaces of course 11), 0x42 subtract (stains; courses 0, 4, 10, 12, 18), 0x48 add (courses 10, 13, 14). TEST 0x51001 (ATST NEVER, AFAIL FB_ONLY) only means that
no depth is written. Native draws them after the opaque objects, without writing depth. Before 2026-12-23 they were opaque: a pale strip across the road.
GUESS: the fog of 0x42 and 0x48 uses FOGCOL 0.

## 4. Weather objects (FUN_00380250)
Counts: 0x3CB6D0, one row of 8 per weather. Which weathers create which object is in the code, not only in the counts.
| object | weather | code | parameters |
|---|---|---|---|
| snow | 2, 5 | FUN_00379CB0 / FUN_00379800 | 0x3CB1F0, 0x3CB220 |
| mist | 3, 4, 5 | FUN_0037B940 / FUN_0037B5E0 | 0x3CB410 (weather 3), 0x3CB440 (4, 5); night +0x60 |
| shade of the whole picture | 4, 5 | FUN_00386AC0 | 0x3CB3F8, night 0x3CB400 |
| rain | 1, 4 | FUN_0037F790 | 0x3CB3C0, 0x3CB3E0 |

- Rain and snow are GS lines and points, one pixel of the 640 x 224 field. The shade makes the picture (Cd - colour) * factor.
- Not ported: petals and leaves (some courses in fine weather), lens drops 0x37F6E0, lightning 0x382050, the wet layer on the car FUN_00184C40.

## 5. Grip
(0.8 + 0.04 * grade) * factor * weather. Grade 0x3966F0 (by weather and tyre compound), 0x3967B0 for the loose kinds 1 and 8; factor per road kind
0x3967D0; weather 0x3966D0. The race fits the tyres for the weather (FUN_00327370).

## 6. Spray, mud and snow behind the wheels (FUN_003725F0, every weather but 0 and 3)
- Intensity = the larger of slip / 10 and wheel spin / 50. Road: type 1. Dirt: type 10 on courses 7 and 11, otherwise 11.
- FUN_00374150 selects the emitter by weather. Types 3 / 4 on road kinds 6 / 5 in fine weather (FUN_00372350, FUN_003720A0) are not ported.
- Descriptors 0x3CC700: +0x40 * +0x4C fall if +0x9C is set, lift only with +0xA0, drag only with +0xA8, +0xC8 & 0x20 = upright.
- VU1 program 0x38BC10: draw type 0x10 = turned quad that faces the camera, +-size; 0x20 = upright quad that stands on the particle, width and height = size.

## 7. Lamps
- Night: head, tail and licence-plate lamps are on for the whole race; in rain and snow the tail and plate lamps are on too.
- Lenses FUN_00181C00, glows FUN_00182BE0 / FUN_00180420 (they shrink as the lamp turns away and grow with the distance), light of the headlights on the
  road FUN_001833C4. Pictures: TOC 18. GUESS: headlight kind 0 and full beam size.
- Shadow strength from the brightness of the road FUN_00182FB0, with other limits when the lamps are on or the road is wet.
- Street lamps: part 2 of the class packages, type 0x200, places of 0x30 bytes {position, size, colour}. GUESS: drawn 1 m in front of the lamp.
  The course fog dims them. FIT: the colour counts 128 as full light (255); with that they agree with PCSX2_ref near and far.
- Night gauges FUN_001FE500: other faces for tachometer and boost.
- Not ported: car shadows from street lamps FUN_001885A0.

## 8. Checks
- All 115 combinations of course, direction, weather and night load and draw.
- Full throttle in rain, storm, snow, blizzard, cloudy and dirt against PCSX2_ref: distance along the road within about 1 cm for the first 4 s
  (dirt 3 cm later); the sideways drift is larger, some decimetres.
- Pictures side by side: sky, hills, mist, rain, snow and spray look the same. The mist of heavy rain is slightly denser over the road.
- Night on courses 1 and 0 (Hakone, Haruna) side by side: head, tail, plate and street lamps look the same.
- D3D12 against Vulkan: at most 1 level on a few pixels.
