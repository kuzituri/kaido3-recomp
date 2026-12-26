# STICKER TUNE (screen 7, reached from DRESS UP SHOP)

Source: static reading (vtable 0x3E3270, ctor FUN_0036BB40, update 0036E2A0, R1 0036DAA0, CANCEL 0036DB50, OK 0036DC30,
leave hook 0036DEB0, draw 0036D920 -> 0036C980 (states 0, 3) / 0036C1E0 (states 1, 2), on-enter 0036D4B0, in-poll
0036D2B0, out 0036D000) and captures `menu/n6.png`, `du6/`. FACT = code/data or capture (marked). GUESS / OPEN = not settled.
`rec+N` = 0xD8-byte current-car record, `sys` = save block.

**It is free:** no price, no money check, no money write (FACT: no access to `sys+0xD70` in the class).

## 0. Reuse
| Need | Native |
| --- | --- |
| host screen, fade 40, money header, help bar, popups | scenes/day_shop_state, day_shop_art |
| owned sponsors (`sys+0xCE54` bit i, 40 bits) | scenes/sponsor_info `contracted` |
| sponsor record (TOC 3126, 0x28 bytes) | game/day_advance.cpp table access |
| stickers on the car (`rec+0x6C..0x7B`, pictures TOC 19, 128x32, into LOD0 block 5) | formats/car_parts (`Look::sticker`, `fill_pictures`); covers all 16 slots. Refresh when a slot changes |
| 3D view | GARAGE layer, views 1..4 (parts_library.md 8.2) |

## 1. Entry, exit
- Entry: screen 8 state 0, STICKER TUNE, when at least one sponsor is under contract (else popup in screen 8). State 0.
- CANCEL in state 0: screen 8, 40-frame fade. Screen 8 reopens state 0 with cursor on STICKER TUNE.

## 2. States
| State | Shown | OK | CANCEL | Other | Help |
| --- | --- | --- | --- | --- | --- |
| 0 point select | point carousel, "POINT n", bonus box, EQUIPMENT logo and R1 STRIP when the point has a sticker | -> 1 | leave | LEFT/RIGHT: point 0..15, wraps. R1 with a sticker -> 3 | 0xC7D |
| 1 sticker select | carousel of owned sponsor logos | sponsor already on **another** point -> 2. Else attach, -> 0 with 40-frame fade | -> 0 | LEFT/RIGHT (below) | 0xC7E |
| 2 | OK popup 0xC80 (GUESS wording: already attached elsewhere) | -> 1 | -> 1 | | blank (0x32E) |
| 3 | YES/NO popup 0xC81 with number point+1, default **YES** (0x2C7 / 0x2C8) | YES: strip, -> 0 with 40-frame fade. NO: -> 0 | cursor to NO only | UP/DOWN | blank |

- Re-choosing the sticker already on the current point is accepted (no popup).
- Sticker list = contracted sponsors in id order (at most 16). Cursor starts at 0 and is **kept** between visits.
  3 or more: wraps. 2: **clamps** (a move past an end does nothing, cue 4). 1: no move, no cue. With fewer than 3 the arrows
  show only toward the other item.
- The fade: attach and strip-YES change state with transition flag 1 (FUN_0020C0C0: 40-frame fade). With the flag set no
  out animation plays and state 0 replays its entry animations (section 7). Cancel / NO have no fade.
- Cues: OK 0, CANCEL 2, move 3, impossible move 4.

## 3. Writes (leave hook, FACT)
| Leaving | Effect |
| --- | --- |
| state 1 by OK (not to state 2) | `rec[0x6C + slot(point)]` = sponsor id |
| state 3 with YES | `rec[0x6C + slot(point)]` = 0xFF |

Then the whole record goes to the current car (FUN_00258410 / 00258590 when `sys+0x387C` = -1). Nothing else is written;
contract bits are untouched. A sponsor can be on only one point.

## 4. Points and slots
`slot = T[point]`, T = table 0x3DF260: 1,0,2,9,10,3,4,5,14,15,13,11,12,6,7,8.
Price column per **slot** (table 0x3DDBC0, 16 u32): 4,4,0,2,2,2,2,2,2,3,3,3,3,1,5,5.

| Points (shown n+1) | slots | camera view (yaw) | side |
| --- | --- | --- | --- |
| 0..2 | 1, 0, 2 | 1 (-pi/2) | front (capture) |
| 3..7 | 9, 10, 3, 4, 5 | 3 (-pi) | flank at model -Z |
| 8..10 | 14, 15, 13 | 2 (+pi/2) | rear |
| 11..15 | 11, 12, 6, 7, 8 | 4 (0) | flank at model +Z |

**Where the slots are on the body** (FACT from the LOD0 geometry of car ids 0, 10, 100: the sub-parts of mesh 9 that use
texture block 5; tile = column slot%2, row slot/2; model space, front = +X):

| slot | place (points shown) |
| --- | --- |
| 1, 0 | front bumper, -Z and +Z halves (1, 2) |
| 2 | top of the windscreen (3) |
| 9, 10 | -Z side, high, behind the middle: rear side window area (4, 5) |
| 3, 4, 5 | -Z side ahead of the middle, three heights top to bottom (6, 7, 8) |
| 14, 15 | rear bumper, -Z and +Z (9, 10) |
| 13 | top of the rear window (11) |
| 11, 12 | +Z side, high, behind the middle (12, 13) |
| 6, 7, 8 | +Z side ahead of the middle, three heights (14, 15, 16) |

Cars with model id >= 0x17C that were checked (car ids 247, 200) have no sub-part using block 5 in their packages
(OPEN: whether stickers are simply invisible on them).

Point carousel picture frame = 10 + P[point], P = table 0x3DF270: 0,1,2,6,7,8,9,10,3,4,5,11,12,13,14,15.
Sponsor logo frame = 5 + sponsor id.

## 5. Sponsor bonus
Sponsor record: +0x08 s32[6] bonus by column, +0x24 s16 id (= index). Unit 1,000 CP (shown through the price helper
FUN_00221C80). `value(s, slot) = record[s].bonus[column[slot]]`; `total(rec)` = sum of value over occupied slots
(FUN_0032C910).

| State | ALL | POINT |
| --- | --- | --- |
| 0, 3 | total(rec) | value of the sticker on the point, else 0 |
| 1, 2 | total(rec) - value of the point's present sticker + value(selected) | value(selected, slot) |

(Capture: 0 / 0 on an empty car, 2,000CP / 2,000CP with one sticker chosen.) The same total is handed to the race set-up
(FUN_001B1000 / 1200 / 1340 from 0x252AF4, 0x252D04, 0x25353C; GUESS race reward). It is unrelated to the 15-day
contract income of day_night.md.

## 6. 3D view
GARAGE layer (kind 2), loading cover instance 0x18 (TOC 19704).
| When | Messages (FUN_0020F230) |
| --- | --- |
| entering state 0 / 1 / 3 | (1, record), (2, 3), (3, 0) |
| when the point's view differs from the last one sent | (4, view), (5, arg): arg 1 (snap) the first time, then 0 (the camera eases round) |

Camera preset A, no shift; views 1..4 have pitch 0, dolly 0, spin 0 (parts_library.md table rows: yaw above). The car does
not turn; the camera moves with the law of parts_library.md 8.2. No camera keys. In states 1 / 2 the model still shows the
stored stickers: the hovered sticker is not previewed (the record sent is the stored copy; FACT).

## 7. UI
Instances (screen list 0x3C5240): 0xB2 19390, 0xB3 19391 (backdrop), 0xB6 19627 (points), 0xB7 19628 (sticker list /
equipment), 0xB8 19734 (bonus), 0x18 19704, popups 6 (OK) / 7 (YES/NO). 0xB5 (screen 8's sticker menu) is not drawn.

| TOC | parts |
| --- | --- |
| 19627 | 7..10 point pictures (192x80; centre full, others half size; fourth = scroll spare), 11 R1 STRIP, 12 left/right arrows, 13 up/down marks, 14 text "POINT n" (0x395, 0x326), 15 SPONSOR STICKER title |
| 19628 | 0 equipped logo (half size), 1 EQUIPMENT box, 2/3 arrows, 7..10 logo slots (240x64; centre full) |
| 19734 | text 0 = ALL, text 1 = POINT, 2 = SPONSOR BONUS art |

| Event | sequences (slot seq(len)) |
| --- | --- |
| into 0 with flag (first entry, after attach / strip) | 0xB3: 1 0x73(30), 3 0x74(76); 0xB6: 5 0x2B2(20); 0xB8: 1 0x3A6(20) |
| into 0 (with flag, or from 1) | in: 0xB6: 1 0x2B1(20); 0xB7: 5 0x2B6(20). Armed for later (out): 0xB6: 2 0x2B5(20); 0xB7: 6 0x2B7(10) |
| point carousel | 0x2B3 / 0x2B4 (11) by direction |
| R1 mark (object 0xB) / object 0xC | 0x3A5(66) / 0x2B(120) |
| into 1 (not from 2) | in: 0xB7: 1 0x2B8(20). Armed (out): 2 0x2B9(20). Carousel 0x2BA / 0x2BB (11) |
| 2, 3 | popup open / close |

Out (only when the flag is clear): 0 -> 1 plays 0xB6 slot 2 and 0xB7 slot 6; 1 -> 0 by CANCEL plays the 0xB7 out
(slot 2); 1 -> 2 none; popups 2 / 3 close. Nothing plays when the screen is left. Input waits for the in animations.

## 8. OPEN and captures
From day HOME: SHOP, RIGHT x4, OK, RIGHT, OK (needs >= 1 contract). Never save.
1. RIGHT x16 with 1 s pauses: the car side and camera for each point, picture frames.
2. OK, RIGHT, OK on points 1, 3 (hood), 4, 9, 12: placement of each slot on the car, ALL / POINT values.
3. OK, choose a sponsor already used on another point, OK (popup 0xC80, check wording), OK, CANCEL.
4. R1 on a used point: YES/NO; CANCEL, OK (NO); R1, OK (YES).
5. A save with exactly 1 and 2 contracts: arrows and toggling.
6. Which screen side the -Z / +Z flanks appear on.

## 9. Native state (compared with PCSX2_ref)
- `sticker_tune_state`, `sticker_tune_art`: all 16 points, list, both popups 36.8..48 dB. In memory only.
- 19627 is drawn over 19628 and stays in states 1 and 2 without its carousel (title, plate, "POINT n", marks). Both carousels are cut at x = 408.
- The bonus figures are black (bank 0), CP dark blue. The car figures (19304) are not on this screen.
- Popup 0xC80 = the sponsor is already on this car, one sticker per sponsor and car (capture). CANCEL in state 3 only moves to NO.
- Not compared: the frames of the scroll itself, saves with one or two contracts.
