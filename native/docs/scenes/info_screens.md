# Information screens of GARAGE (STATE PLAYER)

Opened by OK on an item of the GARAGE row (garage.md 11.2). Code: `info_screens.*`, `info_text.*`, `garage_scene.cpp` (`tick_info`).
Labels as in garage_state.h. `F` = first label of the screen, `Lp` = press label. Reference: PCSX2_ref, both fields.

## 1. Way in and out

| From | What |
| --- | --- |
| OK in GARAGE | fade to black `128 k / 40`, black for 12 labels (`info_open_delay`), F = Lp + 52 |
| F | fade-in `128 (20 - c) / 20` for c = 1..18 as in GARAGE; the entry animation runs under it from F |
| F + 31 | the texts are written; buttons from F + 32 |
| CANCEL (or OK on STATE PLAYER) | fade to black as above, black for 26 labels (`info_close_delay`), then GARAGE from the start: fade-in, entry animation, cursor on the item |

- The numbers of the car (19305) are there from the first label of GARAGE, unlike the way in from HOME.
- The original reads the car again: the ring of 19705 turns from 18 labels before GARAGE, the car is there 42 labels after it, and the
  turntable begins anew. The black times and the reading are waits of the disc: a normal run has neither (`load_waits.h`).
- The layers: backdrop package, the packages of the screen, header 19301, help bar 19241 (with its own bar: there is no help text on
  STATE PLAYER). SELECT / SHORT CUT MENU is in the faded colours.

## 2. Texts (`info_text.*`)

- Two fonts: 19069 (16 lines) and 19068 (22 lines), CLUT banks of 64 bytes from 0x30 (0 black, 4 blue). The widths of the first 131 glyphs
  are in TOC 19073 (s16): from index 263 for 19069 and from 394 for 19068; all later glyphs are 16 / 22 wide. Text box kinds: 17 left, 18 centre,
  20 right.
- Messages carry codes for values (FUN_002064F0):

| Code | Meaning |
| --- | --- |
| FFFF / FFFE | end / line break |
| FFFD n (plain text), FFFD (with values: next value) | CLUT bank |
| FFFC | alpha, same rule |
| FFFB | next value is a message put in here (-2 = the player's name, `sys+0xC`, ASCII) |
| FFFA - n | next value, n digits wide, filled with spaces (n = 0: as long as it is) |
| FFF0 - n | next value is a double, n decimals |
| FFE6 - n | n digits wide, filled with zeros |
| FFDC - n | CLUT bank n (0..5) |

- Amounts (FUN_00221C80): units of 1,000 CP; messages 0x320 (0), 0x322, 0x323, 0x324 by the number of groups, points between them.

## 3. STATE PLAYER (screen 0x29, FUN_002F6990)

Packages 19425 (backdrop, sequence 0xF8) and 19435 (title, bar, rows, sequence 0x132). The two out sequences (0xF9, 0x133) are not seen: the
screen only fades. OK and CANCEL both leave, with their own sounds.
15 rows, 18 lines apart (FUN_002F6050): value in part i (right-aligned, black), name = message 0xE3F + i in part 15 + i (blue).

| Row | Value | Message |
| --- | --- | --- |
| 0 | name `sys+0xC` | - |
| 1 | nickname, words 0x650 + `+0x17`, 0x688 + `+0x18` | 0x35E |
| 2 | day d = `+0xD10` - 1: month d / 28 % 12 + 1, week d / 7 % 4 + 1 | 0xE4F |
| 3 | won `+0x24`, lost `+0x26` (s16, at most 9999) | 0xE53 |
| 4 | highest speed `+0xC80` (f32, at most 999) | 0xE50 |
| 5 | highest CA points `+0xC74` (at most 99999) | 0x3B1 |
| 6, 7, 8 | money `+0xD70`, earned `+0xC78`, paid `+0xC7C` | amounts |
| 9 | distance `+0xC84` (f32 km, at most 999999) | 0x2F4 |
| 10 | time played: `+0x21E24` / 3600 minutes (at most 999 hours) | 0xE54 |
| 11, 12 | cars `+0xE44`, places in the garage `+0x3878` | 0xE4E |
| 13 | fans `+0xD6C` | 0xE52 |
| 14 | prizes: bits 0..39 of `+0xD03C` | 0xE51 |

Measured against PCSX2_ref: the screen, its fades and its entry 48 to 58 dB, GARAGE after it 41 to 51 dB.
