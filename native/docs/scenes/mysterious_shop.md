# HOME: MYSTERIOUS SHOP (screen 0x10)

Static analysis only. FACT = seen in code or data, GUESS = inference, OPEN = not known; unmarked statements are FACT. Screen framework,
popups, fades and message functions: see parts_library.md, garage_doll.md, home.md. Message wording below was rendered with font 19069.

The shop sells **only the four DOLLs** (garage_doll.md). No 3D layer, no model; the picture content is one 448x352 2D art per doll.
**No memory-card write** (RAM only; indirect calls not followed).

## 1. Entry, exit, resources

| Item | Value |
|---|---|
| From | HOME (0x0D) icon 1, label msg 0x3D4, help 0x9F5. Always enabled (masks 0xF7 / 0x77, home.md 10.2) |
| Not from | screen 0x0C (day HOME): its targets are 0x0A, 0x27, 0x0B, 0x2B, 0x0D, 0x16, 0x0E, 1, 0x0F (`FUN_0023F460`) |
| In / out | 40-frame fade-out both ways (`FUN_0020B7D0(menu, t, 1)`); no exit animation (out-poll returns 0); HOME cursor returns to icon 1 |
| Ctor / vtable | `FUN_0027D1B0` / 0x3E25E0 |
| Methods | build 27D080, leave hook 27C310, +0x18 27D040, update 27C3F0, redraw 27CFC0 (state 0 -> 27C870, 1..3 -> 27C5D0), state-enter 27CD00, in-poll 27CBE0, out-poll 27CA20, OK 27C110, CANCEL 27BFE0 |
| Resource list | 0x3C5510: instances 0..9, 0x25..0x27, 0xF1..0xF7, 0x143 (TOC 19513, DOLL), 0x174 (TOC 19582), 0x175 (TOC 19583) |
| Used instances | 0x174 backdrop + art, 0x175 title / icons / texts, 7 YES/NO popup, 6 OK popup, header, help bar |
| BGM | as HOME (`FUN_0020CBD0` handles 0x0D and 0x10 alike, home.md 3.3) |

## 2. Goods, prices, unlock

| Cursor | Doll | Name msg | Help msg (state 0) | Table value (0x3DA220) | Price shown |
|---|---|---|---|---|---|
| 0 | FINE | 0xE74 | 0xE7A | 10000 | 10,000,000 CP |
| 1 | CLOUDY | 0xE75 | 0xE7B | 8000 | 8,000,000 CP |
| 2 | RAINY | 0xE76 | 0xE7C | 5500 | 5,500,000 CP |
| 3 | STORMY | 0xE77 | 0xE7D | 3000 | 3,000,000 CP |

* Table values and money `sys+0xD70` are both in units of 1,000 CP and are compared directly. (garage_doll.md section 2 lists them
  without the factor 1,000.)
* Number on sale `scr+0xCC = min(level, 4)`, the list is FINE first. level = `FUN_0023B8D0`: flags `sys+0x49C4` masked by
  `FUN_00327240`, highest set one, mapped by `FUN_00327FB0`: 2,3,4,12,13 -> 2; 5,6,7,14,15 -> 3; 8,9,16 -> 4; 10,17,18 -> 5;
  else 1. So FINE is always sold. (GUESS: the indices are course numbers.)
* `scr+0xC8` = mask of **not owned** dolls (`~sys+0xCDC & 0xF`). Owned dolls stay in the list, their icon at alpha 0.3; OK on them
  only gives cue 4.

## 3. States and keys

`scr+0xC4` cursor (0 at entry), `scr+0xD4` price (refreshed every frame in state 0), `scr+0xD0` YES/NO (0 = YES),
`scr+0xE8` "replay entry" flag (1 at ctor).

| State | Input | Result | Cue (`FUN_0020CFD0`) |
|---|---|---|---|
| 0 list | LEFT / RIGHT (wrap over the count; widget vtable 0x3E1550, 215570 / 215670, as DOLL) | cursor | 3 (count 1: unchanged, none) |
| 0 | OK, owned | nothing | 4 |
| 0 | OK, `sys+0xD70 < price` | state 3 | 0 |
| 0 | OK, else | state 1 (cursor YES) | 0 |
| 0 | CANCEL | HOME 0x0D | 2 |
| 1 YES/NO | UP / DOWN (wrap over 2); LEFT / RIGHT nothing | choice | 3 |
| 1 | OK on YES | state 2 | 0 |
| 1 | OK on NO | -> state 0 | 0 |
| 1 | CANCEL | **only moves the cursor to NO**, stays | 2 |
| 2 "bought" | OK or CANCEL | -> state 0 with fade, entry replays; purchase is written here | 0 / 2 |
| 3 "not enough" | OK or CANCEL | -> state 0, no fade, no replay | 0 / 2 |

## 4. Writes (leave hook 27C310, by the state being left)

| Left state | Effect |
|---|---|
| 0 | `scr+0xD0 = 0` (YES) |
| 2 | `scr+0xC8 &= ~(1<<cursor)`; `sys+0xD70 -= price` (clamped at 0); `sys+0xCDC |= 1<<cursor`; `scr+0xC4 = 0` |

* The money is **not** taken at YES but when the "bought" popup is closed (by either button).
* `sys+0xCE0` (placed doll) is not touched. Buying the first doll enables GARAGE item DOLL (garage.md 11.2).

## 5. Popups

Header drawn, help = msg 0x32E (empty), backdrop art kept; name and price stay on the screen behind.

| State | Instance | Text |
|---|---|---|
| 1 | 7 (YES/NO, msg 0x2C7 / 0x2C8) | msg 0x35F (name 0xE74+c, 0xE79 "DOLL"), 0x401 (line break), 0x3F4 "を購入しますか?" |
| 2 | 6 (OK) | 0x35F, 0x401, 0x3F5 "を購入しました。" |
| 3 | 6 (OK) | 0x3F3 "購入金額が不足しています。" |

Help lines (state 0): 0xE7A..0xE7D "次のフェイズを「晴れ / 曇り / 雨(雪) / 嵐(吹雪)」にするドールを購入します。"

## 6. Layout

TOC 19582 (instance 0x174):

| Parts | Content | Position, size |
|---|---|---|
| group 14 (p0..p3) | four streaks, picture 7, alpha 0.15 | group y 280; 48x48 |
| group 15 (p4,p5) | pictures 5, 6, alpha 0.4 | (0,128), two halves 320x176 |
| groups 16, 17 (p6..p13) | picture 0 224x224, two stacked, plus shapes | (144,0), (152,-16) |
| p18, p19 | art layers (cross-fade pair) | (192,48) 448x352 |

Art picture = `1 + k`, k = 1, 0, 2, 3 for cursor 0..3 (so FINE = 2, CLOUDY = 1, RAINY = 3, STORMY = 4).
Change on cursor move: `FUN_00220330` -> sequence 0x214 (15 frames): old layer alpha 1 -> 0 while prop 7 (wipe, screen y) 400 -> 48.

TOC 19583 (instance 0x175):

| Parts | Content | Position, size |
|---|---|---|
| p15 | title, picture 0 | (32,152) 272x64, alpha 0.7 |
| p14 | text "name DOLL" (msg 0x35F) | left aligned, (32,233) |
| p17 | price (`FUN_00221C80`, CLUT 4) | right aligned, (304,240) |
| p16 | picture 9 | (416,224) 48x40 |
| group 18 (p0,p1) | bar | y 224 |
| group 19 (p2..p5) | doll icons, pictures 1..4 | (32 + 72 k, 264) 64x64; alpha 1 if not owned, else 0.3 |
| group 20 (p6..p9) | cursor highlight, picture 5 (`FUN_00221590`, blink `FUN_00220E50` when steady) | (32 + 72 k, 264) 80x80 |
| group 21 (p10..p13) | icon frames, picture 6 | centre (64 + 72 k, 296) 80x80 |

Icons p2+c and frames p10+c are hidden for c >= count. Header (`FUN_00227C50`) shows money.

## 7. Motion and polls

| Sequence | Length | Instance / slot | Use |
|---|---|---|---|
| 0x212 | 60 | 0x174 / 1 | entry: streaks fade 30..60; p15 group slides y 160 -> 128 (20..40); group 16 x 640 -> 144 (0..30); group 17 30..45; art alpha 30..60 |
| 0x213 | 140, loop | 0x174 / 2 | streaks cross x -24 -> 664 |
| 0x214 | 15 | 0x174 / 0xD | art change |
| 0x215 | 33 | 0x175 / 1 | entry: frames p10..p13 scale in at 0,4,8,12 with CLUT 0 -> 7; p15, p16, bar, icons fade 16..33 |

* In-poll: state 0 only, steps slot 1 of both instances (input locked until done, 60 frames).
* Out-poll: hides the highlight; if `scr+0xE8 == 0` runs the popup close (`FUN_0021C220`), else nothing.
* State 0 is re-entered after a popup: sequences restart only when `scr+0xE8 != 0` (after a purchase); the highlight is set up and the
  icon alphas are refreshed always.

## 8. Port and captures

* The port lacks the whole screen (and the HOME icon's OK).
* The reference save owns all dolls (`sys+0xCDC = 0xF`): in it only the list, the art changes and cue 4 can be seen. The popups need a
  save (RAM patch or other card) with a doll bit cleared; the refusal also needs `sys+0xD70 < price`.
* Capture path: HOME -> RIGHT (cursor on icon 1) -> OK; LEFT / RIGHT; CANCEL. Popups: OK on an unowned doll -> CANCEL (cursor to NO)
  -> UP -> OK -> OK.
* OPEN: draw order of the two instances and the header; wipe edge of prop 7 (see home.md on the same property); what the popup looks
  like over this screen.
