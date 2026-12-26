# BODY COLOR CHANGE (screen 6, reached from DRESS UP SHOP state 3)

Source: static reading (vtable 0x3E32B0, ctor FUN_0036E5A0, update 00370DD0, OK 00370930, CANCEL 003707A0, leave hook
00370C80, draw 00370620, on-enter 00370240, in-poll 0036FF30, out 0036FCB0) and captures `menu/n5.png`, `du5/`.
FACT = read in code/data or seen in a capture (marked). GUESS / OPEN = not settled.
`rec+N` = offset in the 0xD8-byte current-car record, `sys` = save block.

## 0. Reuse
| Need | Native |
| --- | --- |
| host screen, fade 40, money header, help bar, OK and YES/NO popups, price box | scenes/day_shop_state, day_shop_art |
| stats block (FUN_00222AF0(rec, 1, 0x30E)) | scenes/home_art.cpp `HomeArt::car_block` |
| colour count per car (`cardb+0x1BC4`) | game/dealer.cpp |
| paint records for dealer / -1 / -2 | formats/car_setup.cpp `build_paint_records` (already right) |
| 3D car, turntable (view 0), loading cover | GARAGE layer, scenes/parts_preview + parts_library.md 8 |
| HSV picker bars | same widget set as the cutting-sheet picker (dress_up_shop.md 4.3, 7) |
| **Missing** | MAZIORA shading (section 4) |

## 1. Entry, exit
- Screen 8 state 3, OK: screen 6 with colour kind k = cursor (0 DEALER, 1 MAZIORA, 2 OPTIONAL). Screen 6 reads it from the persistent
  byte +0x464 of the object returned by FUN_0020DAB0 (screen 8's own colour-menu cursor; screen 6 never writes it).
  **The initial state is k.** (FACT)
- Leaving (CANCEL, or confirmed change): screen 8 with the 40-frame fade (FUN_0020B7D0(8, 1)). Screen 8 reopens state 3 with
  the colour cursor = that byte (k).
- The screen works on a copy of the whole record, taken at construction.

## 2. States
| State | Shown | OK | CANCEL | Keys | Help (msg) |
| --- | --- | --- | --- | --- | --- |
| 0 DEALER | colour dots, title DEALER COLOR | current paint is MAZIORA -> 4; chosen colour's H,S,V equal the current ones -> 3; else 4 | leave | LEFT/RIGHT: colour, wraps | 0xC88 |
| 1 MAZIORA | title and swatch MAZIORA COLOR, preview | current is already MAZIORA -> 3; else 4 | leave | none | 0x32E (blank) |
| 2 OPTIONAL | picker H / S / V / DEFAULT | row DEFAULT: H,S,V = current, stay. Else: current MAZIORA -> 4; same H,S,V -> 3; else 4 | leave | UP/DOWN row (4); LEFT/RIGHT value | 0xC88 |
| 3 | OK popup 0xC89 "same body colour as now" (capture) | -> page k | -> page k | | 0x32E |
| 4 | YES/NO popup: question 0xC8A, price 150 (= 150,000CP), default **YES** | YES: money >= 150 -> leave (write, charge); else -> 5. NO: -> page k | cursor to NO only | UP/DOWN | 0x32E |
| 5 | OK popup 0x3F3 (not enough money) | -> page k (skips the question) | -> page k | | 0x32E |

- Popups 3-5 are drawn over the page of kind k, so the preview stays.
- Dealer colour cursor and H (0..359) wrap; S, V (0..255) clamp (widget code). Wrap of the picker rows and of YES/NO:
  not checked. Which pad axis moves the dots: GUESS LEFT/RIGHT (they are horizontal). Dealer cursor starts at 0 (not at the current colour).
- "Current H,S,V": `rec+0` = -2 -> `rec+4/6/7`; -1 -> dealer colour 0; else dealer colour `rec+0`. The picker starts there
  (hue clamped to 0..359). The test compares H,S,V values, not indices.

## 3. Save writes and money (leave hook, FACT)
Condition: the screen is left from state 4 with the cursor on YES (not towards state 5).

| k | write to the copy |
| --- | --- |
| 0 | `rec+0` (s16) = dealer colour index |
| 1 | `rec+0` = -1 |
| 2 | `rec+0` = -2; `rec+4` u16 hue, `rec+6` u8 sat, `rec+7` u8 val |

Then the whole 0xD8 record goes to the current car (FUN_00258410; FUN_00258590 when `sys+0x387C` = -1) and
`money (sys+0xD70) = max(0, money - 150)`. Nothing else; no memory-card access. Previews never touch the save.
`rec+2` is **not** written by any of the three. With `rec+0` = -2 the DB row `rec+2` still supplies paint records 1 and 3
(records 0 and 2 get the custom colour), so it can be a colour other than the one last shown (FACT of the code path).

## 4. MAZIORA (paint `rec+0` = -1)
FACT: description builder FUN_003617C0 sets a flag (description +0x10) instead of loading DB paint; the paint records keep
their reset value (grey 128, reflection 0, alpha 1). FUN_00178500 then sets state bit 8 on the sub-parts with slot mask
0x1..0x8 of the body meshes; the draw turns it into bit 0x20 of the VU state word (qw53.x). Carbon bonnet / boot
sub-parts (mask 0x10 / 0x20 with the carbon part fitted) are excluded. It is **one fixed effect**, no choice.

The VU1 reflective-paint program (state bit 0x400, entry 0x16A8) replaces the material colour (qw218 x qw54) by a
function of the view-space normal n (= vertex normal / 127 x rotation of Obj x View, qw92..94; the same vector the
reflection uses; not renormalised):

```
m  = min(n.z, 0) ^ 5
q  = n.x^4 + n.y^4
r  = 40 * (1 + m)
g  = 40 * (q - m)
b  = 40 * (1 - q)          alpha = 128
vertex rgba = min(light(n) * (r,g,b,alpha), 255)     // same light sum as for any paint
```
Units are GS vertex colour (128 = 1.0). The reflection pass is unchanged (FACT: the bit is tested only at this point of the
program; the later flag test at 0x2DF8 is bit 0x10, not this one). Sub-parts without state bit 0x400 show plain grey 128 (GUESS: none among body paint). The sign convention of
n.z is that of the game's view matrix; check the hue against a capture.

The car lists draw a special icon for `rec+0` = -1 (car_select.md calls it "no paint"): it is MAZIORA.

## 5. Dealer colours (car DB)
- Count: `cardb[model]+0x1BC4`. Colour table: `cardb[model]+0x1AEC`, 8-byte header, then 0x10 bytes per colour = 4 entries
  of {u16 hue in degrees, u8 sat, u8 val} (entry j = paint record j). HSV to RGB is FUN_001CB1F0 (sat 0 = grey val).
- Dots: one per colour, two halves showing entry 0 and entry 1.

## 6. 3D view (GARAGE layer, kind 2)
| When | Messages (FUN_0020F230) |
| --- | --- |
| every draw | (1, live record with the previewed `rec+0` / custom HSV), (2, 3), (3, 0), (4, 0) |
| once, when the first load is ready | (5, 1) |

Camera preset A (GARAGE, no screen shift), view 0 = the GARAGE turntable (spin 2 -> 1): **the car rotates**
(capture). Environment argument 3 (table 0x3CAAC0 entry {env 5, 0.5, 1.0}). Loading cover = UI instance 0x18 (TOC 19704),
the ring with the KAIDO logo (capture). No camera keys.

## 7. UI
Instances (screen list 0x3C5200): 0xB2 19390, 0xB3 19391 (backdrop, drawn in all states), 0xB 19325 (dots), 0xBA 19630,
0xBB 19631, 0xBC 19632, 0xBD 19651, 0x18 19704, popups 6 (19306) / 7. 0xB9 (screen 8's colour menu) is not drawn here.

| State | in animations (inst: slot seq(len)) | out |
| --- | --- | --- |
| first entry only | 0xB3: 0 0x73(30), 2 0x74(76) | |
| 0 | 0xBA: 0 0x2BE(20); dots open (FUN_0021D9A0), again on each return | dots close (FUN_0021D4D0) when going to popup 3 or 4 |
| 1 | 0xBB: 0 0x2BF(20) | - |
| 2 | 0xBC: 0 0x2C0(20); row light: group 0x17, 4 rows, seq 0x2C1(30) | - |
| 3, 5 | popup 6 open | popup close |
| 4 | 0xBD: 0 0x2E4(24), 1 0x2E5(24); cursor group 0x2A | slot 1 |

Input waits for the in animations (in-poll). No out animation plays when the screen itself is left (only the fade).

| TOC | content (part numbers) |
| --- | --- |
| 19630 | DEALER COLOR title art |
| 19631 | MAZIORA COLOR title art (part 0), 176x64 swatch art (part 1) |
| 19632 | OPTIONAL COLOR title; 0, 1, 2 = slider markers of H, S, V (x = H*248/360, S*248>>8, V*248>>8); 3, 4, 5 = numbers (msg 0x326); 6 = hue ramp; 7 = S gradient, 8 = V gradient (vertex colours set by code) |
| 19325 | 16 dot positions, 24 px apart from (32, 328), ring on the cursor |
| 19651 | YES = 0, NO = 1, 0x27 = price, 0x28 = question, highlight group 0x2A |

Gradients: S bar between HSV(H, 0, V) and HSV(H, 255, V); V bar between HSV(H, S, 0) and HSV(H, S, 255).
Money header (FUN_00227C50), help bar (FUN_00227760) and the car block are drawn in every state.

## 8. OPEN and captures
From day HOME: SHOP, RIGHT x4, OK (DRESS UP SHOP), RIGHT x2, OK (state 3). Never save; a YES changes memory only.
1. MAZIORA: DOWN, OK; wait 2 s and take a frame every 60 vsyncs for one turn (checks section 4). OK (popup 4), DOWN, OK (NO).
2. OPTIONAL: CANCEL, DOWN, OK; wait; DOWN; RIGHT x20 (hold), DOWN, RIGHT, DOWN (DEFAULT), OK; UP x3, RIGHT x5, OK; OK (YES):
   fade and charge; screen 8 state 3.
3. After a MAZIORA purchase: enter MAZIORA again, OK (popup 3).
4. Not enough money: needs money < 150 (memory edit by the capture owner).
5. DEALER on a car with many colours: dot layout and wrap.
Also open: the order of gradient ends on screen (capture 2).

## Native state (compared with PCSX2_ref)
- `body_color_state`, `body_color_art`: DEALER 37..47 dB, MAZIORA 39..40 dB over half a turn, OPTIONAL 36..42 dB, question 41 dB. In memory only.
- A changed H / S / V or OK on DEFAULT does not start the blink of the row again; a move of the cursor does. No row is lit under the question.
- The price of the question is centred (text kind 34). The rows wrap.
- Back in DRESS UP SHOP state 0 the cards play 0x75 again together with 0x76 (title and bar).
