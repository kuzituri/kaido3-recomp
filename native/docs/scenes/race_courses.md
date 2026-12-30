# LONG COURSE and SHORT COURSE of the TEST RUN: courses, weather, night (2026-12-23)

Rules and addresses only (SLPM_660.22). Every number of a table is read at run time from the user's ELF / BUILD.DAT.
Checked against PCSX2_ref unless marked GUESS. Code: `src/game/course_table.h`, `src/game/corner_arrows.h`, `src/game/race_weather.h`,
`src/game/race_smoke.cpp`, `src/game/race_fx_params.cpp`, `src/scenes/race_course.cpp`, `src/scenes/garage3d.cpp`, `src/scenes/race_hud.cpp`.

## 1. Course table
- 0x3B0A90, 16 bytes per entry: package group, course resources, checkpoint lists, scene record. The index is made by FUN_0022A3D0 from course id,
  night and weather; id 7 = TEST COURSE, 8 = GYMKHANA (section 9).
- List entry -> course id FUN_0022A0C0 (0..10 LONG, 11..18 SHORT). Course id -> kind FUN_00229FE0.
- Race descriptor: race+4 course, +5 direction (0 downhill / clockwise), +6 weather, +7 night.
- Weather icon -> weather FUN_0022A200: fine 0, cloudy 3, rain 1, storm 4; courses 5 and 6 have snow 2 and blizzard 5 instead of rain and storm.
- Start: checkpoint list by direction, three points before the line (FUN_0034D250, FUN_001B5300).
- Open courses: save +0x49C4 (+0xD4E8 when the screen comes from 0x1F), bits 0..10 LONG, 11..18 SHORT (FUN_00327240). The cursor steps over closed ones
  (FUN_00212B40) and starts on the first open one. Without a SHORT COURSE its tile has alpha 0.3 and is stepped over; with one only, that list has no arrows
  (the LONG list keeps them). Checked with patched masks 0xD and 0x1001 in PCSX2_ref.

## 2. Objects of a course
- START and GOAL gates: models named by the checkpoint entries, in course coordinates. The red lines (part 7) do not appear in the TEST RUN.
- Banners (FUN_0013A3D0): places by course 0x3B1510, models by weather and night 0x3B1570, pictures by race event 0x3B15A0. FUN_0018A7B0 moves the cloth;
  its two ends stay in place.
- Corner arrows: lists 0x3D6710 per course and direction, FUN_002007F0 / FUN_00200AD0 find the corners ahead (the look-ahead grows with the square of
  the speed), FUN_001F61A0 keeps at most two on screen. Wrong way: race_pause.md.

## 3. Scene record (address from the course table)
| offset | meaning |
|---|---|
| +0x18, +0x1C, +0x20 | sky (part 2), hills (part 3), sun glow on the ground shown (FUN_0018D370) |
| +0x24, +0x28, +0x34, +0x38 | sun angles, stretch of the ground glow (race_start.md 27) |
| +0x40, +0x48, +0x4C | darkening of the reflection map, strength and exponent of its sun glare |
| +0x50, +0x54, +0x58 | car light: ambient, sun, from above (RGB bytes, 128 = 1) |
| +0x60 | background colour |
| +0x64, +0x68, +0x6C | course fog: colour, near, far (also used for the car) |
| +0x78, +0x7C, +0x80 | hills: fog colour, near, far |
| +0xDC, +0xE0, +0xE4 | sky: fog colour, near, far |

- The fog windows are groups of 0x14 bytes from +0x5C on: {draw distance, background colour, fog colour, near, far}; 0 course, 1 hills, 6 sky, 7 mirror (race_view.md). FUN_0018EADC: far = the larger
  of 1.1 * draw distance and far. Group 4 is the window of the car runs in the old TEST COURSE trace, but on the other courses the car fits the course window.
- An object is drawn when a corner of its ground area is within draw distance + 50 m (FUN_0018E100) and its box reaches into the view, whose far plane is the
  draw distance (FUN_001AC820).
- Draw distance (FUN_0019A4B0): an object that crosses the near plane or the edge of the GS coordinates is cut at all planes. Of the others every triangle
  with a corner beyond the draw distance is left out. Object flag 0x40000 = always cut, 0x20000 = never cut.
  Both programs draw in an area of 2000 x 1400 px to each side of the middle (camera +0xA0, +0xA4, FUN_001AD190), so the second one also leaves out triangles
  with a corner outside this area or before the near plane: seen on a tree of course 13 whose branches come close to the camera. Not in the mirror and the reflection
  map, whose areas are not known.
- Sections: part 4 of the texture package, one list per class, 0x80 bytes each {number, stretch, -, -, centre, 4 corners, box}. The model files follow in the
  same order. A section with a stretch (word 1 not 0) owns two files; drawing both puts one on top of the other. Word 1 is the
  CA area (1..7) the section lies in. The first file is the paved road; the second is loose ground without the centre line, used when bit `area` of race+0xC is
  set. race+0xC = night ? `sys+0xCE4 + 4 * (course number in the list)` : 0 (0 in TEST RUN); the save picks the areas anew every night. The same bits turn the
  road triangles of types 8..14 / 16..22 / 23..29 / 30..36 (area = type - first + 1) into surface kind 8 (FUN_00191DA0): less grip, dust, less tyre wear than on
  tarmac with sliding tyres.
- Walls ("EDIH" groups, FUN_00367EB0): a section is left out when the line from the eye to its centre crosses a wall from the front, unless the eye is within
  6 m of the line of the wall.
- Reflection map (view tables 0x3B1680, 0x3B1700, 0x3B1760): the course uses group 4, with its own draw distance, window and colour (often black, so only what is
  near shows on the car). Its sky is under the same switch +0x18 as the sky of the main view and has no fog. The hills are not in the map.
- Sun glare of the map: the VU program (0x11A0) squares the cosine while 2 + 4 + 8 + .. is below the exponent, so 20 gives the 8th power, 7 the 4th, 35 the 16th, 6 the 2nd.
- Windows of the car (FUN_00181C00, case 0x16): with d = depth of the car in the view and the scene record's two distances near = +0x12C, far = +0x130,
  t = 0 up to near, 1 from far on, between them (1/near - 1/d) / (1/near - 1/far). Alpha of the glass = 1 - (1 - t) / 3 (paint mask 0x40) or
  1 - (1 - t) * 0.1372549 (mask 0x80). Both distances 0 = always opaque. The far distance is much shorter in bad weather, so there nothing
  is seen through the glass at the distance of the chase camera. +0x134 = colour (blue, green, red), +0x138 = reflection strength (not the alpha);
  +0x13C / +0x140 = the same for the black trim. Checked with the live materials in PCSX2_ref in fine, cloudy, rain and heavy rain.
- Course pictures: opaque texels normally have alpha 0x80, those of the cherry trees 0xFF. The alpha test (greater than 0x40) works on the filtered raw
  alpha, so the raw values must reach the shader: with 2 x alpha cut at 255 the dark rim of the blossoms was lost. The same holds for blended
  pictures: road paint that is added (0x48) goes up to twice its colour.
- The bilinear filter has 4 bits below the texel (steps of 1/16). With finer weights the alpha test moves the edges of trees and fences by a pixel.
- Vertex colours change linearly on the screen, not in perspective (the GS interpolates RGBA without Q): `noperspective` in the shaders.
- Z test GEQUAL also for equal depths: some verges exist twice, sunlit and in the shade, and the later copy must win (start of course 18).
- Colour of a sub-part header (+0x20): multiplies the vertex colours. Batches whose third stream is V1-8 instead of V4-8 only hold the strip flags; they have
  the colour of the header alone (electric cables, snow posts).
- Types without a picture (PRIM bit 0x10 clear) follow the same header flags as the others: 0x10 back faces dropped, 0x60000 draw distance, PRIM bit 0x40 blend.
- Gates, banners and cones: left out when a wall hides the centre of their box (FUN_003689B0, FUN_00368E10, same test FUN_00367EB0 as the sections).
- Signs whose picture changes (part 6 of the texture package, FUN_0018A1E0): records of 0x58 bytes {file or -1 = course, mirrored in direction 0, counter,
  ticks per picture, now, number, pictures[16]}. Picture = ((tick + 1) / ticks) % number. FUN_0018A300 turns the pictures round for direction 0
  (arrows of course 16); checked for direction 0 only.
- Fog on added draws uses FOGCOL 0, so it only dims them.

### 3.1 Blended course objects
Sub-part header of a type: +0x48 PRIM, +0x50 ALPHA, +0x60 TEST. With PRIM bit 0x40 the object is blended: ALPHA 0x44 mix (the joints between road
surfaces of course 11), 0x42 subtract (stains; courses 0, 4, 10, 12, 18), 0x48 add (courses 10, 13, 14). TEST 0x51001 (ATST NEVER, AFAIL FB_ONLY) only means that
no depth is written. Native draws them after the opaque objects, without writing depth. Before 2026-12-23 they were opaque: a pale strip across the road.
GUESS: the fog of 0x42 and 0x48 uses FOGCOL 0.

### 3.2 Sky and hills
Parts 2 (sky, drawn around the camera) and 3 (hills, course coordinates) of the texture package = {3, off0, off1, off2}. Sub-entry 1 = {n, n x {..}, n x sub-part
header}, sub-entry 2 = {n, 0, 0, 0, n x {number, views, -, 0}}. Views: bit 0 = picture of the player, bit 3 = reflection map.
- The headers work like those of the course types: picture, CLAMP inside the TEX0 size (the mountains of course 2 use the lower half of a 128 x 128 texture).
- PRIM without bit 0x10: vertex colours without a picture (sky of course 12). Header flag 0x40 clear: the VU program does not halve the vertex colours.
- The reflection map is cleared to the background colour of group 4 (seen where it has no sky: course 16, most bad-weather records).
- The gates come after the sun glow of the road, the painted start line gets none.

## 4. Weather objects (FUN_00380250)
Counts: 0x3CB6D0, one row of 8 per weather. Which weathers create which object is in the code, not only in the counts.
| object | weather | code | parameters |
|---|---|---|---|
| snow | 2, 5 | FUN_00379CB0 / FUN_00379800 | 0x3CB1F0, 0x3CB220 |
| mist | 3, 4, 5 | FUN_0037B940 / FUN_0037B5E0 | 0x3CB410 (weather 3), 0x3CB440 (4, 5); night +0x60 |
| shade of the whole picture | 4, 5 | FUN_00386AC0 | 0x3CB3F8, night 0x3CB400 |
| rain | 1, 4 | FUN_0037F790 | 0x3CB3C0, 0x3CB3E0 |

- Rain is GS lines, one pixel of the 640 x 224 field. Snowflakes are quads with a picture, see 4.2. The shade makes the picture (Cd - colour) * factor.
- Lens drops (object 8, 0x37F6E0): race_view.md. FUN_00184C40 is a third layer of the sky object (vtable 0x3E0950), not of the car; its flag (+0x40 bit 2) is clear in
  every capture, dry, night and rain, so it is not in native.

### 4.1 Petals (object 3: courses 1, 9 and 20 in fine weather, day and night)
Code: `src/game/race_petals.h`, `RaceCourse::draw_petals`. Parameters 0x3CB300, night 0x3CB340; trees (points in units of 10 m) 0x3CC790,
0x3CCF30, 0x3CCD90 for the courses 1, 9 and 20.
- 300 petals in groups of 20; tree i shows group i % 15, so distant trees share petals. A tree is drawn within 50 m (horizontal) and within 90 degrees of
  the view; the two angles are compared without a wrap.
- Petal: starts within 1.5 m of the tree, falls at its own constant speed, a random push per frame and damping move it sideways. After a fall of 15 m it
  starts again. Two angles run at constant speeds (table of 256 steps).
- Drawing (VU1 program 0x38BC10 at 0x2DE8, type 0x100): a diamond in the picture plane with half diagonals of 2 * size; the first angle squeezes it, the second
  one turns it. Picture 8 of TOC 19740, opaque, alpha test >= 0x40 (TEST 0x5040B), depth written, course fog.
- They stand still while the pause menu is open.
- Checked against PCSX2_ref (course 1): the step against 2400 petal steps in its memory without a difference; with the petals of its memory
  the four pictures with a petal close to the camera have 35 dB, like their neighbours (30 dB without petals). In normal runs the places are random, so
  a close petal appears in other frames. Course 20 and night: only seen in native. Course 9: loads; all 543 trees of the table lie within 50 m
  of the centre line (course 1: 128 of 128, course 20: 34 of 34). Seen beside a tree (section 1, point 593) in both pictures as the same small specks.

### 4.2 Moths, leaves, mist clouds, snowflakes (objects 0, 2, 4, 1)
Code: `src/game/race_air.h`, `RaceCourse::draw_air`; the snow moves in `race_weather.h`.
| object | where | code | parameters | picture of TOC 19740 |
|---|---|---|---|---|
| moths | fine nights, courses 0, 4, 11 | FUN_0037A630 / FUN_0037A1D0 | 0x3CB1C0 | 3 |
| snow | weather 2, 5 | FUN_00379CB0 / FUN_00379800 | 0x3CB1F0, 0x3CB220 | 14 |
| leaves | courses 2, 3, every weather | FUN_00379090 / FUN_00378AA0 | 0x3CB280, weather 4 and 5 0x3CB2C0 | first half 9, second half 10 |
| mist clouds | course 12, fine | FUN_00383B80 / FUN_003837B0 | 0x3CB4D0, night 0x3CB510; places 0x3CE8B0 in units of 10 m | 16 |

- Moths and, unless it is a fine day, leaves are lit by the lamps of the car: 128 * cos^3 / max(1, distance / 10 m)^2. For the moths this is the alpha, so
  the alpha test (> 63) shows them only close to the car and straight ahead.
- Moths, snow and clouds: VU1 program 0x38BC10 at 0x2860 (type 0x10). Half axes size * (cs, sn) and size * (-sn, cs) in the picture plane, right and down;
  v runs along the first one, u along the second. The clouds have cs = sn = size parameter, so they are turned by 45 degrees and larger. Moths, snow
  and leaves are opaque with an alpha test and write depth; clouds are blended and only test it. Course fog on all.
- The program drops a triangle with a corner more than 2000 (x) or 1400 (y) pixels from the centre: a cloud close to the camera is not drawn.
- Checked against PCSX2_ref with the particles of its memory put into native: leaves, enlarged moths and enlarged flakes have the same places, shapes and
  colours. The clouds (places moved to the start for the test) cover the same area; about ten layers are up to 5 levels brighter because the GS rounds
  every layer down.

### 4.3 Mist of bad weather (object 5)
FUN_003843B0. The puffs do not go into the frame directly:
1. FUN_00384200 clears a picture of 64 x 56 (view 9) and copies the depth of the frame into its small depth buffer (view 10).
2. FUN_003820E0 draws the puffs into it: VU1 program 0x38BC10 at 0x1888, type 4 = upright GS sprites with the side from the parameters, picture 11 of
   TOC 19740, ALPHA 0x48 (added), no fog. The vertical scale of view 9 is 6/7 of the one of the main view, so the mist does not follow the picture exactly.
3. FUN_00384080 adds the small picture, enlarged with bilinear filtering, to the frame.
Every puff loses the fraction of its colour (whole steps of the GS); with some twenty layers this is visible.
- Native: every puff has a cell of its own in the small resolution; the enlarged cell is added at the distance of the puff with the depth test of
  the frame. So the edge of the mist at the car and the walls is sharp, in the original it is as coarse as the small picture.
- Checked against PCSX2_ref with the puffs of its memory (GYMKHANA, cloudy): same pattern, brightness within about 1 level of 255.
- The game makes the objects in the order snow, shade, mist, rain and draws them in this order: the shade of the storms darkens the snow, but neither the mist
  nor the rain. The small picture of the mist is still in the GS memory after the frame (page 0x118) and agrees with a sum worked out from the puffs.
  A memory dump is one step ahead of the picture; with the wind of the storms that shifts the puffs visibly.

### 4.4 Lightning (object 9, weather 4)
FUN_0032DD60, not while paused. The next flash comes after 8 to 999 frames and lasts six; n = 6..1 frames before the counter ends, f = int(15.68 * n) / 128. The
thunder follows 10 to 59 frames after the end: program 0x10 of bank 0 (0x11 in the view from the car), velocity (0x60 - 0..31) * effects option / 15.
- FUN_00381BB0, after all other weather objects and before the gauges, three sprites: the picture becomes (Cd - 16) * f; f goes into the alpha of the pixels with Z < 0x10
  (the sky and what lies beyond the draw distance); white is added there with that alpha. So the sky glows and everything else is a dark shape.
- Native: `RaceCourse::draw_screen` in the 3D pass. FIT: Z runs from 0x7FFF at 1 m to 0 at the draw distance (outline of the far trees).
- Checked against PCSX2_ref (course 1): sky and road within a few levels in all six steps, the same outline of the trees. The time of a flash is random.

## 5. Grip
(0.8 + 0.04 * grade) * factor * weather. Grade 0x3966F0 (by weather and tyre compound), 0x3967B0 for the loose kinds 1 and 8; factor per road kind
0x3967D0; weather 0x3966D0. The race fits the tyres for the weather (FUN_00327370).

## 6. Spray, mud and snow behind the wheels (FUN_003725F0, every weather but 0 and 3)
- Intensity = the larger of slip / 10 and wheel spin / 50. Road: type 1. Dirt: type 10 on courses 7 and 11, otherwise 11.
- FUN_00374150 selects the emitter by weather.
- Leaves and petals on the road (weather 0 only): road kind 6 (triangle types 6, 23..29; courses 2, 3) gives type 3, kind 5 (types 5, 16..22; courses 1, 9) type 4.
  Per wheel, FUN_00372350 / FUN_003720A0: rate = +0x64 / +0x70 * how far the wheel spin (rad/s) is between +0x68..+0x6C / +0x74..+0x78. Type 3 has no size curve:
  size = +0x0C +- +0x10. The picture turns by twice a whole number up to +0x15 (1/256 turns) per frame. +0x70 = 2: start on a circle of diameter +0x8C.
  Draw mode 2 (leaves) = no blend with an alpha test (read from the code). Against the RAM of PCSX2_ref: number, age and speed of the leaves agree over 200 frames; the petals agree
  in speed, but 70 instead of 81 are made on the first patch of course 1 (the wheels leave the patch a few frames sooner; cause not looked for).
- Descriptors 0x3CC700: +0x40 * +0x4C fall if +0x9C is set, lift only with +0xA0, drag only with +0xA8, +0xC8 & 0x20 = upright.
- VU1 program 0x38BC10: draw type 0x10 = turned quad that faces the camera, +-size; 0x20 = upright quad that stands on the particle, width and height = size.

## 7. Lamps
- Night: head, tail and licence-plate lamps are on for the whole race; in rain and snow the tail and plate lamps are on too.
- Lenses FUN_00181C00, glows FUN_00182BE0 / FUN_00180420 (they shrink as the lamp turns away and grow with the distance), light of the headlights on the
  road FUN_001833C4. Pictures: TOC 18. The last one (mesh 5, picture 4, flat on the ground in front
  of the car) is drawn for the car of the rival and for parked cars, our own car has the projected beam below instead; size 0.7 + 0.1 * headlight level (0x3D42C0).
- Headlights on the course (FUN_0013A7C0, FUN_001ADCA0): picture TOC 2867 projected from 2 m ahead of the body origin, on a line 0.05 rad above the axis of
  the car and pointing 0.05 rad down. Side / (0.6 k) and distance / k give the place in the picture (k = reach of the lamp), strength = min(1000 / distance^2, 128),
  colour = course colour * (1 + A / 128). Only types with header flag 0x01000000
  are lit, and not gates, start line or cones. No road of the short courses 13, 14 and 18 has the flag, so the beam does not show there.
- Fog (weather 3): the road glow (view 3) is not drawn on any course (FUN_0013A7C0 clears the bit 0x1000 of the course).
- Rain and storm (weather 1 and 4, FUN_0013AE20): the car is also drawn into that view (FUN_00183F00, record {0, 0, 1, 3} at 0x3975D0): its coarsest model LOD4 without
  wheels and lenses, mirrored at the plane of the four road points under the wheels (FUN_001838D0). PCSX2_ref shows exactly no glow there, so the mirrored car is black: it only
  keeps the light off the wet road, seen best behind the car. Native: `Garage3D::race_reflection` draws it black on white into a 128 x 128 target and `course_ps.hlsl`
  `beside_car` multiplies the glow by it. GUESS: nothing is mirrored in the views from the seat. It takes the grey of the map away as well (LONG COURSES).
- The glows of the car lamps grow by 1 + 10 * depth / draw distance.
- Shadow strength from the brightness of the road FUN_00182FB0, with other limits when the lamps are on or the road is wet.
- Street lamps: part 2 of the class packages, type 0x200, places of 0x30 bytes {position, size, colour}. GUESS: drawn 1 m in front of the lamp.
  The course fog dims them. FIT: the colour counts 128 as full light (255); with that they agree with PCSX2_ref near and far.
- Night gauges FUN_001FE500: other faces for tachometer and boost.
- Car shadows at night (FUN_0013AE20, FUN_001885A0, FUN_00182FB0): the shadow away from the sun (mesh 1) is not drawn; in its place one shadow for each of
  the three nearest street lamps (flags 0x200 and 1, higher than the car, within 18 m on the ground, one per post), away from the lamp, strength
  `(18 - distance) / 18`. The chosen lamps agree with PCSX2_ref at seven moments of course 1.

## 8. Checks
- All 115 combinations of course, direction, weather and night load and draw.
- Full throttle in rain, storm, snow, blizzard, cloudy and dirt against PCSX2_ref: distance along the road within about 1 cm for the first 4 s
  (dirt 3 cm later); the sideways drift is larger, some decimetres.
- Pictures side by side: sky, hills, mist, rain, snow and spray look the same. The mist was drawn anew on 2026-12-23, see 4.3.
- Night on courses 1 and 0 (Hakone, Haruna) side by side: head, tail, plate and street lamps look the same.
- D3D12 against Vulkan: at most 1 level on a few pixels.
- Pictures against PCSX2_ref (2026-12-24): start and four places on the way of the 19 courses other than TEST COURSE and GYMKHANA, direction 0, fine, day; GYMKHANA in
  rain, snow, storm and snowstorm with the particles of the reference. The places are set with `KAIDO_DEV_START="section,point"` (next to `KAIDO_DEV_COURSE`), in the reference with a changed
  start entry.
- The same 19 courses in direction 1 (fine, day) and, in direction 0, at night and in bad weather, five pictures a course for each of the two groups; not every weather at
  every place. The particles of the reference are used here too.
- What is left in direction 1 on courses 6, 10 and 15: leaves and snow on fine textures differ by less than a pixel, because the waiting car turns slowly on the banked road and
  the camera trembles with the engine. The contents are the same.

## 9. GYMKHANA
Code: `src/scenes/race_cones.cpp`, `src/game/course_collision.cpp`, `src/scenes/race_hud.cpp`, `src/scenes/test_run_state.cpp`, `src/scenes/test_run_art.cpp`.
- Option page: package 19606 (tune_up.md 9). Course index = base + weather, night does not count, the direction is always 1. The weather icons
  mean fine, cloudy, rain, snow, storm, snowstorm. The NIGHTTIME icon is always pale; native does not let it be chosen (GUESS: the original neither).
- Part 5 of the texture package = {25 points of a 5 x 5 grid, number pictures, cone model, arrow model}. FUN_0018C600 draws nine cones on the inner points and
  their numbers, which face the camera. The arrow belongs to the timed event, TEST RUN does not show it.
- Cones do not move. In the road mesh they are edges of the types 17 to 26: upright cylinders whose diameter is the edge (FUN_001945C0). The response is the one
  of the walls, but it also uses the height of the contact point.
- Plan at the top left: the nine numbers and the car. The car turns with its heading.
- Checked against PCSX2_ref: start and steering without a difference; a hit on cone 4 in the same frame, position equal within 1 mm after it and within
  about 4 cm 145 frames later. Start in fine weather and cloudy side by side. Rain, snow, storm and snowstorm: only seen in native.
- Open: in bad weather the roof of the car is a little brighter than in PCSX2_ref.
