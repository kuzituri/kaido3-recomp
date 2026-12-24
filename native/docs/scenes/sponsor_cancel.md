# SPONSOR INFO (screen 0x28): ending a contract

Static analysis only. FACT = seen in code or data, GUESS = inference, OPEN = not known; unmarked statements are FACT. Only what is
missing in the port; viewing is in info_screens.md section 7. **No memory-card write** (RAM only; indirect calls not followed).

Ctor `FUN_002F5C10`, vtable 0x3E2B70: leave hook 2F4560, update 2F46F0, redraw 2F5980 (state 0 -> 2F4E80, 1 -> 2F4D30,
2 -> 2F4BB0), state-enter 2F5660, in-poll 2F54D0, out-poll 2F52B0, OK 2F4360, CANCEL 2F4150.
Instances: 0x117 = TOC 19449 (backdrop), 0x119 = 19451 (logos), 0x142 = 19512 (panel), 7 = YES/NO popup, 6 = OK popup.

## 1. States

`scr+0xC4` cursor (n-th set bit of the contracts), `+0xCC` count, `+0xD0` YES/NO (0 = YES), `+0xE0` = fade/replay flag.

| State | Screen | Input | Result | Cue |
|---|---|---|---|---|
| 0 | normal page, help msg 0xE66 "現在契約中のスポンサーです。" | OK | state 1, cursor YES | 0 |
| 0 | | CANCEL | GARAGE (0x0A), 40-frame fade | 2 |
| 1 | YES/NO popup, msg 0xE65 "このスポンサーとの契約を破棄しますか?" | UP / DOWN | YES <-> NO | 3 |
| 1 | | OK on YES | state 2 | 0 |
| 1 | | OK on NO | state 0, no fade, no replay | 0 |
| 1 | | CANCEL | only moves the cursor to NO | 2 |
| 2 | OK popup, msg 0xE64 "このスポンサーとの契約を破棄しました。" | OK or CANCEL | contract removed; state 0 (with fade, entry replays), or state 3 if it was the last | 0 / 2 |
| 3 | OK popup, msg 0xE67 "現在情報を閲覧できるスポンサーはありません。" over the backdrop only | OK or CANCEL | GARAGE, fade | 0 / 2 |

* The ctor starts in **state 3 when the count is 0** (the port shows an empty page).
* Help in states 1..3 is msg 0x32E (empty). YES / NO = msg 0x2C7 / 0x2C8 (UP / DOWN; LEFT / RIGHT do nothing).
* LEFT / RIGHT in state 0: count >= 3 wraps (cue 3). Count 2: no wrap: 0 <-> 1 moves normally (cue 3); a press past either end
  is undone (the widget `FUN_00214040` / `FUN_00214150` wraps, the update flips the cursor back) and gives cue 4. Count 1: nothing.

## 2. Writes (leave hook 2F4560, when state 2 is left)

1. s = sponsor of the cursor. `FUN_00238D20(sys, s)`:
   * `sys+0xCE54` bit s cleared.
   * For **every owned car** (list `sys+0xE40` head, `+0xE44` count, nodes `+0xD74`, records `+0xE48 + 0xD8*r`): each of the 16
     window sticker slots, record bytes `+0x6C .. +0x7B`, that holds the sponsor's sticker id is set to 0xFF
     (`FUN_0032C880`). The id is byte +0x24 of the sponsor record (TOC 3126), which equals s for all 40.
2. `scr+0xCC` recounted. When state 0 is entered again the cursor stays at its place, clamped to count - 1.

* No money, fan or other write. The record `sys+0x3880` (special car, rival_car.md) is **not** in the owned list, so its stickers stay.
* The car in GARAGE is read again on the way back (info_screens.md section 1), so the stickers are gone there (`car_parts.*` already
  draws bytes +0x6C).

## 3. Changes on the screen

| Object | State 0 | State 1 | State 2 |
|---|---|---|---|
| 19512 part 25 (group at (248,352): "O or X", "TI-UP CANCEL") | shown | hidden | hidden |
| 19512 part 26 (104x104 at (136,288)) | frame 0, "契約中" | frame 0 | frame 1, "未契約" |

* State 2 -> 0 (or 3): `FUN_0020C0C0(menu, state, 1)`, the fade used for replays. State 0 entered from state 2 restarts sequences
  0x15B (19449), 0x136 / 0x137 (19451), 0x193 / 0x194 (19512) and the two carousel set-ups (0x138/0x139, 0x14B/0x14C); entered from
  state 1 (NO) it does not.
* In states 1 and 2 the logos, names and money of the sponsor stay drawn behind the popup (`FUN_002F4920`).

### Layout with fewer than 3 contracts (`FUN_002F4E80`)

| Package | Object | Shown when (count < 3) |
|---|---|---|
| 19512 (arrows) | 1 (left) | cursor > 0 |
| 19512 | 0 (right) | cursor < count - 1 |
| 19451 (logos) | 0 (previous) | shown index > 0 |
| 19451 | 2 (next) | shown index < count - 1 |
| 19451 | 3 | never |

The port was compared with 16 contracts only: check these (cancelling is how a player gets there).

## 4. Port and captures

* Missing: OK, the two popups, state 3, the "未契約" stamp, the hint part hidden in popups (check what `sponsor_info.cpp` draws of
  parts 25 / 26), removal of the bit and the stickers in memory.
* Capture: GARAGE -> SPONSOR INFO (item 5) -> OK -> (CANCEL moves to NO) -> UP -> OK -> OK. Run on PCSX2_ref without saving
  (RAM only).
* State 3 needs no contract: 16 cancellations with the reference save, or `sys+0xCE54` (8 bytes) set to 0 in RAM.
* The reference save drives the special record (`sys+0x387C = -1`), which keeps its stickers. To see stickers disappear, first
  change to an owned car that carries that sponsor's sticker (PLAYER'S CAR).
* OPEN: popup open / close lengths here (generic popup, parts_library.md); how contracts are granted: look at the other writers
  of `+0xCE54`, 0x22C860 and 0x2F8E84 (0x23BF24 is the new-game clear); none of them was studied.
