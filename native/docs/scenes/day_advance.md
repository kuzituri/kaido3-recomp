# Day/night advance: data for the C++ port

Reference: `build/native_ref/re/day/advance.py` (`advance`, `home_events`; not in git). Behaviour: day_night.md sections 2, 3, 4.6. `sys` = save payload.

## Interface

`advance(sys, rng, data, clock, perf)`; `home_events(sys, data)` afterwards when the new `+0xD14` is 0 (the day HOME constructor).
Besides the save it reads: RNG state (RAM 0x3955F0), the console clock (only for rule action 0x17), the tables below. `perf` (car torque/power) is for mail argument types 0x1B, 0x1C, 0x1E, 0x1F; no mail header or gossip table used by the advance contains 0x1A..0x1C, 0x1E or 0x1F, so the port needs no performance calculation. No message texts are needed.

## Order

`advance`: toggle `+0xD14` (day += 1 when it becomes 0); weather (FUN_00328010 if doll = 4). New `+0xD14` 1: night_rivals (FUN_0022E9C0), end. Else:
1. count_days; 2. events_clear; 3. apply_unlocks (FUN_002374D0); 4. story_rival (FUN_0022D7C0); 5. used_car_market (FUN_00237C70, ends with the sort FUN_00324D10); 6. dealer_cars (FUN_002378F0); 7. lineup (FUN_0022E6B0), course 0..10 outer, slot 0..2 inner; 8. FUN_0022CF70: story_events, course_events, dealer_news, sponsor_income; 9. `+0x5840` = 0; 10. if (day-1)%7 == 0: new_nickname (FUN_0023A9B0), clear_week (FUN_00352E60); 11. clear_today (FUN_00352EF0).

## Disc tables (BUILD.TOC entry, decompressed)

| TOC | Stride / layout | Used for (fields) |
|---|---|---|
| 2870 | 0x1C00 per car id (car db) | +0x2C4 drive kind, +0x2C5 turbo, +0x2DC price x2, +0x2E0, +0x2E4, +0x2F0 part flags, +0x2F6 |
| 3101 | 0x184, 0x211 records | +0x34 schedule, +0x38 flags, +0x3C fans, +0x3E five car ids, +0x48 course, +0x4C car definition (FUN_003273F0), +0x178, +0x17D |
| 3102 | 0x58; kind 0 from index 0, kind 1 from 0x21, kind 2 from 0x3F | +0 s32, +4 u32 schedule, +0x14 course, +0x54 |
| 3125 | 12 per message: u32 flags, u32, u8 argTypes[4] | mail header |
| 3126 | 0x28 per sponsor | +4 s32 income |
| 3127 | 4: u16 car, u16 days | forced listings |
| 3128, 3129, 3130 | per grade 0..2: 3 bytes per line, 100 lines | gossip argument types |
| 3135 | u32 count, u32 offset[count]; rule: u32 nCond, nAct, formula, {u32 type, s32 v}[nCond+nAct] | unlock rules |
| 3136 | same layout, first 0x8A rules | popup and market rules |

## Executable tables (SLPM_660.22, virtual addresses)

| Address | Layout, count | Used for |
|---|---|---|
| 0x3C67D0 | u32 function address x 20 | unlock formula (the port maps the index to the expression in `formula`) |
| 0x3C6820 | u32 function address x 10 | popup/market formula |
| 0x3C6850, 0x3C6880 | s32 x 10 | default condition values (all 1) |
| 0x3D7C90, 0x3D7D40 | {s32 base, s32 range} x 21 (index int(f/5), f = 1..100) | market mileage (normal / kind 2) |
| 0x3D7DF4 | s32 x 20 | rank thresholds |
| 0x3D7E80 | {u32 mask, u32 value} x 3 | course event types |
| 0x3DDB90 | u8[3] x 12 | weather divisors per month |
| 0x3DDD50 | u8 x 16 | story rival part group |
| 0x3DDDD0 | f32, indexed by two car record bytes (+0x27, +0x28) | wear |
| 0x3DEB00 | {u16 base, u8 n1, n2, n3, n4} x 40 | part id coding |

Constants that the game builds in code (static init FUN_0035D910), written out in advance.py: `STOCK_WORDS` (parts never offered), `CAT_BOUNDS` (id range per group); `drive_parts` derives the four drive masks from the part table.
The new car record image (FUN_0032C770) is also written out (`new_record`). Record copies move bytes 0..0xC2, 0xC4, 0xC8..0xD7 (listings also 0xD8, 0xD9).

## C++ notes

- EE float: single precision, every operation rounded toward zero; x/0 = largest float. Comparisons against 1e-6, 0.8 etc. use the nearest-rounded constant.
- Integer / and % truncate toward zero.
- Draw order matters inside each step (e.g. the market draws timer and car for every slot; rare_tune draws three numbers for every group it looks at).
- `new_record` leaves bytes 0x9B, 0xBB, 0xC3, 0xC5..0xC7 zero; the game does not copy them into the save.

## What is verified

1. PCSX2_ref RAM dumps: 17 cases, all match with 0 differing bytes in `sys` (0x21E24 bytes; the play-time counter after it is ignored), RNG state reachable: 2 unmodified advances (one per direction), 9 with values written into RAM before the advance (sponsor day, week start, several days/months/weathers, story states 0, 1, 2, 4, market timers 1, two courses, both directions), and 6 of those runs again after the day HOME constructor. `python build/native_ref/re/day/check.py` reruns them from `cases/`.
2. Differential test against the ORIGINAL code in an own R5900 interpreter (`ee.py`, `difftest.py`; needs a whole EE RAM dump, `--dump PATH`; the dumps used were deleted, take a new one with `pcsx2/fx2/cap.py --ee`): over 2000 random states for `advance`, over 400 for `home_events`, no difference. Not covered by it: car performance outputs (stubbed on both sides), the RTC (stubbed).

## Not exercised by any PCSX2_ref case (verified only by 2., or only read)

- Never called: `gain_car` (action 0x19), `log_gift` (0x17), `story_move` (FUN_0032B5C0).
- Unlock actions applied: only types 0x01 and 0x1B. Unlock condition types evaluated: only 0x3C, 0x3F, 0x41, 0x43, 0x44, 0x48, 0x49, 0x4A. So no unlock mail, event opening, part, car or rival unlock in a case.
- Popups: only some of the ids; `home_condition` types 1..0x13 were all evaluated.
- Story rival: state 0 at level 1, the state-6 branch (`+0xCD4`), state 3 (move), states 5 and 7, race offer events (type 3); only one gossip argument set (most argument types not produced).
- Market: forced listings (rule actions 1, 2), appending a new listing (only overwrite). Story events, course events (type 2): not produced. New nickname: only the first branches.
- Read from the code only (no test reaches them): unlock condition types the rules do not use (0x01..0x15, 0x3D, 0x3E, 0x45..0x47); mail argument types no table uses (8, 0x0B, 0x0E..0x1C, 0x1E, 0x1F, 0x22, 0x28, 0x2B, 0x2D, 0x2E); gossip argument types 9 and 0x0D (used by the tables, not confirmed reached by the random tests); event refusal by hour/fans/car in event_today (the disc data does not trigger it).

## Open

- Post-race caller 0x210BB0 of the advance: which races advance the clock.
- Which queue copy the day HOME popup state reads; news message ids.
- The day HOME constructor draws two more numbers (rand%5) when a news event is queued; not part of these functions.
