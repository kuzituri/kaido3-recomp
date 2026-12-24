# GARAGE: DOLL (screen 0x05)

Static analysis only. FACT = seen in code or data, GUESS = inference; statements not marked GUESS or OPEN are FACT. Screen frame, fades, popups, UI packages, motion bank and message
functions: see parts_library.md, rom_setting.md, setting.md, tune_up.md.

The doll is a weather charm (GUESS on the in-game wording): the placed doll decides the weather from the next day/night advance on. **No memory-card write** (all changes
are in RAM; indirect calls not followed).

## 1. Entry, exit, resources

| Item | Value (FACT) |
|---|---|
| From | GARAGE (0x0A) item 8, label 0x3DF, help 0xB13; enabled only when `popcount(sys+0xCDC & 0xF) != 0` |
| Change | GARAGE -> 0x05 with no fade (`FUN_0020B7D0(menu,5,0)`); GARAGE exit uses seq 387 (17 frames) |
| Back | CANCEL in state 0 -> screen 0x0A, no fade; GARAGE cursor on item 8 |
| Ctor / vtable | `FUN_00257BD0` / 0x3E2220 |
| Methods | build 257A90, leave hook 256540, update 256670, redraw 2579F0 (state 1 -> 256DC0, state 0 -> 2570A0), state-enter 2575A0, in-poll 2574B0, out-poll 257310, OK 2562D0, CANCEL 256090, marks 256C00, art index 256830, 3D hook 256A70 |
| Packages | common set; instance 0x123 (backdrop, TOC 19500), instance 0x143 (TOC 19513, this screen), instance 6 (TOC 19306, OK-only popup) |
| 3D layer | kind 2 (GARAGE layer), BGM request 0x19; redraw / enter call only `FUN_0020F230(1, car record)` and `FUN_0020F0E0`; no camera command; **no 3D doll model** |

## 2. Save data

| Offset | Meaning (FACT) |
|---|---|
| `sys+0xCDC` u32 | bits 0..3 = owned dolls |
| `sys+0xCE0` u8 | placed doll 0..3; 4 = none |
| New game | `+0xCE0 = 4`, `+0xCDC = 0` (0x23BA3C..0x23BA40) |

| Doll | Name msg | Weather it forces | Price (CP) |
|---|---|---|---|
| 0 | 0xE74 | 0 FINE | 10,000,000 |
| 1 | 0xE75 | 1 CLOUDY | 8,000,000 |
| 2 | 0xE76 | 2 RAINY | 5,500,000 |
| 3 | 0xE77 | 3 STORMY | 3,000,000 |
| none (4) | 0xE78 "NO" | random | - |

Other messages: 0xE79 "DOLL", 0x3DF "DOLL" (title), 0x35F = "{arg} {arg}".

## 3. State machine

List = owned dolls in index order, then NONE. `scr+0xC8` count = owned + 1; `scr+0xC4` cursor (list position), starts on the placed doll
(NONE position if `+0xCE0 == 4`, or if the current value is not owned); `scr+0xCC` = cursor / placed value; `scr+0xE0` = "replay entry
animation" flag (1 at ctor).

| State | Input | Result | Cue (`FUN_0020CFD0`) |
|---|---|---|---|
| 0 list | LEFT / RIGHT (`FUN_00215570` / `FUN_00215670`, wrap over the count); UP / DOWN nothing | cursor moves | move cue; result "unchanged" -> 4 |
| 0 | OK | state 1 (information popup, history pushed) | 0 |
| 0 | CANCEL | leave to GARAGE | 2 |
| 1 popup | OK | -> state 0 | 0 |
| 1 popup | CANCEL | -> state 0 | 2 |

* The popup is a message, not a question. The **leave hook writes `sys+0xCE0` = doll under the cursor (4 for NONE) whenever state 1 is left,
  by OK or by CANCEL** (FACT `FUN_00256540`). Only CANCEL in state 0 changes nothing.
* Leaving state 1: if the choice differs from the placed doll, `scr+0xE0 = 1` and the change is made with a 40-frame fade
  (`FUN_0020C0C0(menu,0,1)`); the popup has no close animation and the entry animations replay. If it is the same, no fade, popup closes normally.

Popup text (`FUN_0021C7A0`; header drawn; help 0x32E, empty). Message meanings are GUESS from the arguments (Japanese text):

| Cursor vs placed | Message | Args |
|---|---|---|
| NONE, none placed | 0xE73 | DOLL ("none placed") |
| NONE, a doll placed | 0xE71 | placed doll name, DOLL ("remove") |
| same doll | 0xE72 | DOLL ("already placed") |
| other doll | 0xE70 | cursor doll name, DOLL ("placing it") |

## 4. Layout (TOC 19513), state 0

Header drawn. Help = msg 0xE6B + doll, 0xE6F for NONE.

| Content | Parts / objects | Position, size |
|---|---|---|
| Title | p33 | (32,104) 128x32, alpha 0.6 |
| Bar | group 1 (p5,p6) | y 144 |
| Icons, one per list entry | p7..p11 (objects 7..11) | from (32,184), 64x64, x step 72; picture `doll + 2`, NONE = 6 (prop 0) |
| Icon frames | p17..p21 (objects 17..21) | 80x80; icons and frames beyond the count are hidden |
| Cursor highlight | p12..p16 (object 36), `FUN_00221590` + `FUN_00220E50` when steady | 80x80 |
| "Placed" mark | object 28 (p0..p4) | 48x32 from (24,232), x step 72; only the mark under the placed doll; never under NONE |
| Doll art, previous / new | group 6 (p24,p25) / group 7 (p26,p27) | two halves of 320x104 at y 216 |
| Text "name DOLL" (cursor), bank 0 | p29 | (32,153) 192x16, left |
| Text placed name, bank 0 | p30 | (32,256) |
| Text cursor name, bank 3 | p31 | (32,296) |
| Small mark / shapes | p32 16x32 (40,288); group 5 (p22,p23) | y 268 |

* Doll art: k = 1 FINE, 0 CLOUDY, 3 RAINY, 4 STORMY, 2 NONE (`FUN_00256830`); pictures `7+2k` (left) and `8+2k` (right). Art is 2D.
* Art change: `FUN_00220410` crossfade, sequences 0x197 and 0x3B4 (15 frames): previous group alpha 1 -> 0, new group at 1.
* Texts are written only when steady (and during the out animation before the popup) (`FUN_00256A70`).

## 5. Motion

| Sequence | Length | Use |
|---|---|---|
| 0x195 | 40 | entry: icon frames scale in at 0,4,8,12,16; CLUT bank 0 -> 7; p22 / p23 slide -52 / +52 over 10..30; p32..35 fade in 16..33; objects 39/40 30..40 |
| 0x196 | 17 | exit (slot 1); also hides the marks (object 0x1C) |
| 0x197, 0x3B4 | 15 | art crossfade |

In-poll (2574B0): state 0 steps slot 0 and shows object 0x1C when done.

## 6. Header DOLL mark

The header function `FUN_00227C50` shows object 10 of the common header only when `sys+0xCE0 != 4`.

## 7. Gameplay effect (FACT, `FUN_00239940`, day/night advance)

1. Toggle `sys+0xD14` (night -> day also increments the day `sys+0xD10`).
2. If `sys+0xCE0` is 0..3: weather `sys+0xCD8` = that value.
3. Else random (`FUN_00328010(day)`, a new random number for each test): month = `((day-1)/28) % 12`; three moduli m0,m1,m2 per month at 0x3DDB90 (12 x 3 bytes):
   `rand%m0 == 0` -> 3; else `rand%m1 == 0` -> 2; else `rand%m2 != 0` -> 0; else 1.

* The doll is not consumed. Placing one does not change the current weather; it acts at the next advance.
* Callers: HOME (0x0D) leave hook `FUN_002452F0` when leaving state 1 to screen 0x0C; `FUN_0023FC10` when leaving its state 0 to screen
  0x0D (GUESS: the leave hook of screen 0x0C); `FUN_00210BB0` (0x211164, GUESS after a race).

## 8. Getting dolls (SHOP, screen 0x10)

Ctor `FUN_0027D1B0` (vtable 0x3E25E0), OK 27C110, leave hook 27C310.

* Prices (CP): table 0x3DA220, units of 1,000; values in section 2. Money at `sys+0xD70`.
* Number on sale = `min(level, 4)` (FINE first). level = `FUN_0023B8D0`: highest set bit of `sys+0x49C4` and courses 0..10, mapped by
  `FUN_00327FB0`: courses 2-4 -> 2, 5-7 -> 3, 8-9 -> 4, 10 -> 5, otherwise 1.
* Owned -> cue 4; not enough CP -> refusal popup; else YES / NO (msg 0x2C7 / 0x2C8), then the CP is deducted and the owned bit set (RAM).

Other writers / readers of `sys+0xCE0`: screen 0x31 (ctor `FUN_0032F760`, leave hook `FUN_0033BF40`, not studied) also selects the doll;
`FUN_00327900` copies it into a snapshot record; `FUN_0023A3D0` sets all four owned bits.

## 9. Status of the port

Ported: this screen (`doll_state.*`, `doll_art.*`) and the header mark. The port lacks the weather draw with the doll (day/night advance)
and the SHOP doll purchase (mysterious_shop.md).

Seen in PCSX2_ref: the car of GARAGE keeps turning behind the screen and the band of the doll art covers it. The new art is opaque at
once (the old one fades below it, unseen). `sys+0xCE0`, the "Equip" mark and the header mark change behind the black picture after the
popup, not at the press; a popup that changes nothing closes without black. There is no black on the way in and out.

## 10. OPEN

* Cursor highlight blink sequence (generic helper, not identified).
* Screen 0x31; meaning of `FUN_0023A3D0`'s caller.
