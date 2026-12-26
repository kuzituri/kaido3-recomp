# HOME -> END GAME

Static analysis (no emulator run). FACT = read in the decompiled code or the ELF; GUESS = inferred; OPEN = not followed. Both HOMEs: night 0x0D (FUN_00244AA0, vtable 0x3E1030) and day 0x0C (FUN_0023F460 / 23F340, vtable 0x3E1F90).

## 1. Flow (FACT)

| Where | Key | Night state | Day state | Effect |
|---|---|---|---|---|
| Icon row | OK on END GAME (index 7 of 8, 6 of 7) | -> 2 | -> 5 | question 1, cursor = **NO** |
| Q1 | OK on NO | -> 0 | -> 0 | back to the icon row |
| Q1 | CANCEL | only moves the cursor to NO | (same, GUESS) | measured; the popup stays |
| Q1 | OK on YES | -> 3 | -> 6 | question 2, cursor = **YES** |
| Q2 | OK on NO | screen 0x0F | screen 0x0F | mode select, no save |
| Q2 | CANCEL | back to Q1 | back to Q1 (also clears `scr+0x54C`) | **Q1 comes back with the cursor on YES** on both HOMEs (the byte was reset to 0 = YES on entering Q2; the night HOME does not restore it) |
| Q2 | OK on YES | screen 0x01 | screen 0x01 | **save** entry point: FUN_0031CE40(1) (byte `*0x500220+0x19` = 1) + FUN_0020B7D0(menu,1,1). See save_system_data.md (ported) |

Warning for scripted runs: Q2 opens on YES, so a second OK after Q1's YES writes the memory card. Never script two OKs. After a CANCEL at Q2, Q1 is on YES, so there too OK, OK saves.

## 2. Text and layout (FACT)

| Item | Value |
|---|---|
| Q1 | msg 0xA00 コンクエストモードを終了しますか? |
| Q2 | msg 0xA01 セーブしますか? |
| Buttons | YES 0x2C7, NO 0x2C8 |
| Dialog | instance 7 (TOC 19307), sequences 10 / 11; opened by FUN_0021D2C0(7,-1,-1,0), closed by FUN_0021C220 (close animation); for day state 6 -> target 0x0F or 1 it is hidden at once (FUN_00242AE0: instance+0x1B4 = 0) |
| Cursor byte | night `scr+0x104`, day `scr+0x54C` (1 = NO) |

## 3. Keys and cues (FACT)

| Key | Effect |
|---|---|
| UP / DOWN | move between YES and NO (widget vtable 0x3E1FD0 +0x0C / +0x10 -> FUN_00217800 / 217910) |
| LEFT / RIGHT | nothing (+0x14 / +0x18 are no-ops) |
| OK | cue 0 |
| CANCEL | cue 2 |

## 4. The NO path (FACT)

- Leave hooks do nothing for it; `sys` is not reset or reloaded. Unsaved changes stay in RAM and `sys[0]` stays 1.
- Mode select ctor FUN_0023EE80: cursor on item 0 when the previous screen is 0x0D or 0x0C; no `sys` writes. BGM 0 on screen 0x0F.
- CONTINUE from there returns to the HOME chosen by `sys+0xD14`.

## 5. What the port lacks

Night HOME is ported (native/src/scenes/home_*), but its OK acts only on GARAGE, OPTION and KAIDO THEATER (home_state.cpp `HomeTimeline::press`); CANCEL only moves the cursor to END GAME. Missing: states 2/3, the dialog, the fade to mode select. Day HOME states 5/6 come with screen 0x0C (day_night.md). The YES path needs the save screen.

## 6. Captures (PCSX2_ref; safe, no write)

| Shot | From night HOME |
|---|---|
| Q1 | CANCEL (cursor jumps to END GAME), OK |
| Q2 | then UP (to YES), OK. Stop here: do not press OK again |
| NO path to mode select | at Q2: DOWN (to NO), check the highlight on a capture, then OK |

## 7. Measured in PCSX2_ref (night HOME)

- The popup is the common YES / NO one (19307, in 26, out 24 labels): text, buttons' texts and light appear when the in sequence has ended and are gone at the press that closes it.
- While a popup is there: the golden light of the icon row is off, the item name, the help text of END GAME and the car texts stay, SELECT / SHORT CUT MENU is grey.
- Q1 NO: the popup closes, then the light of END GAME starts again (blink from its start). Q1 YES: the popup closes completely, then Q2 opens. Q2 CANCEL: closes, then Q1 opens with the cursor on YES.
- Q2 NO: the popup stays with its texts, the light is gone; 40 labels fade to black; then the mode select comes in as after leaving GAME OPTION (6 labels of loading), with its fade and entry motion, cursor on CONQUEST MODE.
