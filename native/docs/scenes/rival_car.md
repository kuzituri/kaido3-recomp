# RIVAL INFO (screen 0x24): taking the rival's car

Static analysis only. FACT = seen in code or data, GUESS = inference, OPEN = not known; unmarked statements are FACT. Only what is
missing in the port; list, sort, rival page and profile are in info_screens.md section 6. **No memory-card write** (RAM only;
indirect calls not followed).

Ctor `FUN_002DA380`, vtable 0x3E2990: leave hook 2D4FE0, update 2D53A0, redraw 2D9990, state-enter 2D8DA0, OK 2D4B70,
CANCEL 2D49D0. YES/NO popup = instance 7, OK popup = instance 6.

## 1. Condition

`scr+0xC4` = previous screen (0x0A GARAGE, 0x0E KAIDO THEATER, 0x11 other). States from GARAGE: 0 list, 1 sort menu,
2 rival page, 3 profile, **4 question, 5 done**. (6, 7: entered from screen 0x11; 8..13: theater rival battle; not studied.)

| State | OK allowed when | Otherwise |
|---|---|---|
| 2 rival page -> 3 | wins against the rival (result `+2`, s16) != 0 | cue 4, help bar pale (`mgr+0x7C = 4`) |
| 3 profile -> 4 | result status byte `+4` >= 3 ("honor", info_screens.md 6.1) | cue 4, help bar pale |

Results: `sys+0x49CC + 6 * rival`. No money, garage place or other test.

## 2. Popups

| State | Popup | Input | Result | Cue |
|---|---|---|---|---|
| 4 | YES/NO (msg 0x2C7 / 0x2C8), msg 0xE55 "このライバルの車に乗り換えますか?"; cursor starts on YES (`scr+0xF0 = 0`) | UP / DOWN | choice | 3 |
| 4 | | OK on YES | state 5 | 0 |
| 4 | | OK on NO | back to profile | 0 |
| 4 | | CANCEL | only moves the cursor to NO | 2 |
| 5 | OK, msg 0xE56 "このライバルの車に乗り換えました。" | OK or CANCEL | back to the **rival page (state 2)**, not the profile; no fade, no entry replay, no car reload; write happens here | 0 / 2 |

Behind the popups: header, the **rival page** layers (instances 0xD2 = TOC 19403, 0xD3 = TOC 19404) and the rival's car on the
turntable; help bar empty. The profile (0xD4 = TOC 19488) is **not drawn** in states 4 and 5.

### Transitions

| Change | Animation |
|---|---|
| 3 -> 4 | profile goes out first (19488, sequence 0x177, 24 frames, polled by the out-poll `FUN_002D84D0`), then the popup opens |
| 4 -> 3 (NO) | popup closes; the profile enters again (sequence 0x176, 20 frames, restarted by every state-enter of 3; in-poll `FUN_002D8A00`) |
| 4 -> 5 | YES/NO closes, OK popup opens |
| 5 -> 2 | popup closes; the rival page is at rest (its sequences are not restarted) |

## 3. Write (leave hook, when state 5 is left): `FUN_00238F50(sys, rival id)`

| Step | Effect |
|---|---|
| `FUN_0032D930(sys+0x3880)` | record defaults (`FUN_00186080`; `+0xC4..+0xD4 = 0`) |
| `sys+0x3944 = 3` | record `+0xC4` = 3, the "rival car" kind |
| `FUN_003273F0(sys+0x3880, row + 0x4C)` | fill from the rival's setup (row of TOC 3101; port: `RivalTable::record`) |
| `sys+0x387C = -1` | the current car is the special record |

* The owned-car list, `+0xE44`, garage places, money and results are unchanged. An earlier rival car in `+0x3880` is overwritten
  without a question; there is no test whether it is the same one.
* Port note: `RivalTable::record` builds only the setup; `+0xC4 = 3` must be set in addition.

## 4. What follows

* Leaving (CANCEL in the list -> GARAGE, fade) the current car is read again: GARAGE, HOME and races show the rival's car
  (same record selection everywhere: `sys+0x387C == -1 ? sys+0x3880 : owned record`).
* The special car lasts until another car is made current: PLAYER'S CAR CHANGE CAR (car_select.md; it can then not be chosen
  again), buying / winning a car (GUESS: `FUN_0028FA30` sets `sys+0x387C = count - 1`), or taking another rival's car. The bytes at
  `+0x3880` stay.
* Restrictions by `+0xC4 = 3` (documented elsewhere): EQUIPMENT page of STATE CAR hidden (car_select.md 8), TUNE UP EQUIPMENT /
  TAKE OFF refused (parts_library.md), ROM SETTING refused and SETTING reduced (setting.md, rom_setting.md). NUMBER PLATE has a
  refusal popup for rival cars (tune_up_state.h).
* Ending a sponsor contract does not strip its stickers from this record (sponsor_cancel.md).

## 5. Port and captures

* Missing: OK on the profile (states 4, 5), the help bar brightening there, the write in memory. Check that the port's GARAGE / HOME /
  race loaders handle `+0x387C = -1` with a record made at run time (and its kind 3 restrictions).
* Capture: GARAGE -> RIVAL INFO (item 4) -> OK on a rival with honor -> OK (profile) -> OK (question) -> CANCEL (to NO) -> UP ->
  OK -> OK -> CANCEL -> CANCEL to GARAGE -> PLAYER'S CAR. RAM only; do not save.
* Reference save: 16 of 357 rivals have status >= 3 (indices from 0: 6, 24, 51, 107, 117, 137, 176, 190, ...); all have wins. Its
  current car is **already the special record** (`sys+0x387C = -1`), so OK replaces that record.
* OPEN: where status 3 is granted; popup position over the profile.
