# SAVE SYSTEM DATA (screen 0x01, save mode)

Static analysis only (no emulator or game run). **FACT** = read in the decompiled code, the ELF, BUILD.DAT or the
existing save; **GUESS** = inferred; **OPEN** = not followed. Companion: `load_system_data.md`, `option.md` 11 (LOAD),
`end_game.md`. No save bytes are stored here. Scratch: `build/native_ref/re/save/` (job*.c, msg.py, elf.py).

## 1. Entry and exit (FACT)

The ctor `FUN_00369180` picks the job from the previous screen: from 0x16 (OPTION) by `scr+0x1F9` (4 = load,
**5 = save**); otherwise by the mode byte `*(*0x500220+0x19)` (`FUN_0031CE30`), **1 = save**. Callers of
`FUN_0031CE40` (set the byte):

| Caller | Value | Note |
|---|---|---|
| HOME night `FUN_00244AA0`, HOME day `FUN_0023F460` | 1 | END GAME, question 2 YES; `FUN_0020B7D0(menu,1,1)` |
| `FUN_002C5C40` (screen 0x34, see tune_up.md) | 1 | the same kind of "save?" answer |
| `FUN_002CFD20` (called by `FUN_002D0140`) | 1 | the same, on a screen whose id is **OPEN** |
| `FUN_0030AE20` | 9 | a **read** of SYS into the second `sys` buffer (car data). Not a save |

No caller uses this screen to save replays (the RCQ / RTA files are written elsewhere, **OPEN**).

Both entries build the same job `{op 2 = write, file 0 = BISLPM-66022-SYS, source = sys (FUN_00313B20(0)), size
0x21E28, extra size 0}` and set `scr+0xE4 = 1`. Title, panel, texts and states are identical. They differ only here:

| | from OPTION | from END GAME / the other screens |
|---|---|---|
| Transition in | `FUN_0020B7D0(menu,1,0)`, no fade (FACT: `FUN_00292230`) | with fade-out, 40 labels (arg 1) |
| Exit after success (last state 0x18) | OPTION (0x16), no fade | **mode select 0x0F** (previous screen stored by `FUN_0031CED0`), with fade; previous screen 0x0C / 0x0D / 0x1E / 0x21 only, any other returns to itself |
| Exit after NO, error or failure | OPTION (0x16), no fade | back to the previous screen (HOME), with fade |

OPTION item 5 itself writes nothing to `sys`: the page settings were already committed when each page was left with
OK (`FUN_00292560`), and the leave from the main list commits nothing (FACT). Cue 0 is played on leaving. Cancel: there is no direct cancel; CANCEL only moves the cursor to NO, and NO + OK leaves.
There is no "end SAVE?" question (0x412): state 4 is turned into 1 at once (auto-exit argument of `FUN_0033EFC0` = 1).

## 2. State machine

Job state = `job+0x54`, read through a queue (`FUN_00313C60`): each state is shown at least 1 frame, **state 5 at
least 60**. Engine: `FUN_0033EFC0` -> `FUN_0033D580` (card status) -> `FUN_0033DC70` (write questions);
`FUN_0033C9E0` runs states 0x15 / 0x17. Screen: draw `FUN_003694B0`, keys `FUN_0036A4F0`.

### 2.1 Flow (FACT)

1. 2 (card detection, empty message) -> 5 / 6 / 7 "checking".
2. One question, by the card and the slot:

| Card / save | State | YES | NO |
|---|---|---|---|
| no folder, enough space ("new") | 0x0F | 0x17 | leave |
| folder present and valid | 0x10 | 0x17 (overwrite) | leave |
| folder present but broken | 0x11 | 0x17, or 0x1E if no space | leave |
| folder present and valid, not enough space | 0x1E (no question) | OK -> leave | |
| header probe read error (state 7) | 8 | OK -> leave | |
| card not formatted | 0x0E | 0x15 (format, then write) | leave |
| no save and not enough space | 0x1D (from entry) or 0x1E | OK -> leave | |
| no card | 9 | OK -> leave | |
| card error | 0x24 | OK -> leave | |

3. 0x17 "saving" -> **0x18 done**, OK -> leave. An unformatted card goes 0x0E -> 0x15 "formatting" -> 0x17 -> 0x18.
   Write error -> 0x19, OK -> leave; card removed during the write -> 9. Format error -> 0x16, OK -> leave. No
   automatic retry, no automatic advance (auto advance of 0x18 is for boot only).

A new save has **one** question (0x0F, "SAVE?"), an existing save has **one** question (0x10, "overwrite?").

A folder is "broken" (`FUN_0033ED50`, `0x33EBC0`, `0x33D170`) if icon.sys, icon.00 or the data file is missing, the
icon.sys size is not 964, the icon.00 size differs from the game's icon, the data header size word is not 0x21E28,
the file is not 0x21E28 + 16 bytes, or the header word +4 does not match (section 4). The payload CRC is **not**
checked before overwriting.

Space (`FUN_0019E9F0`, KB clusters): a new save needs 172 free; an overwrite needs free + old >= 169. The message
shows 170.

### 2.2 Messages (TOC 19075, font 19068; FACT, rendered from the glyphs)

`<N>` = file name, message 0x432 "KAIDOのシステムデータ". `<S>` = slot digit (1). "CARD" below stands for
`MEMORY CARD差込口<S>の / "PlayStation 2"専用メモリーカード(8MB)` (two lines). `/` = line break.

| State | Msg | Text | Buttons |
|---|---|---|---|
| 2 | 0x40F | (empty) | none |
| 5 / 6 / 7 | 0x413 / 414 / 415 | <N>を / チェックしています。/ CARDを / 抜かないでください。 | none |
| 8 | 0x416 | CARDの / LOADに失敗しました。 (full text as LOAD) | OK |
| 9 | 0x417 | MEMORY CARD差込口<S>に / "PlayStation 2"専用メモリーカード(8MB)が / 差されていません。 | OK |
| 0x0E | 0x41B | CARDが / フォーマットされていません。/ フォーマット後、KAIDOの / システムデータのSAVEを行いますか? | YES / NO |
| 0x0F | 0x41D | CARDに / <N>をSAVEしますか? | YES / NO |
| 0x10 | 0x41E | CARDに / <N>が既に存在します。/ 上書きしてよろしいですか? | YES / NO |
| 0x11 | 0x41F | CARDにある / <N>が破損しています。/ システムデータ (message 0x433) を上書きしてよろしいですか? | YES / NO |
| 0x15 | 0x423 | フォーマット中です。/ CARDを / 抜かないでください。 | none |
| 0x16 | 0x424 | CARDの / フォーマットに失敗しました。 | OK |
| 0x17 | 0x425 | <N>をSAVE中です。/ CARDを / 抜かないでください。 | none |
| 0x18 | 0x426 | CARDに / <N>の / SAVEが終了しました。 | OK |
| 0x19 | 0x427 | CARDへの / <N>の / SAVEが失敗しました。 | OK |
| 0x1D / 0x1E | 0x42B / 0x42C | CARDの / 空き容量が不足しています。/ <N>をSAVEするには / 170KB以上の空き容量が必要です。 | OK |
| 0x24 | 0x43E | CARDにある / <N>が破損しています。 | OK |

States 0x0A-0x0D, 0x12-0x14, 0x1A-0x1C, 0x1F-0x23 are not reachable for this one-slot write (read, boot,
multi-slot). Exact line breaks of the CARD block are those of the message data (draw from the codes, not from this
table). Argument order per message: handler table at 0x3DEF00 (slot, name, count / KB).

Buttons: 0x2C7 YES, 0x2C8 NO, 0x318 OK (as LOAD).

### 2.3 Keys and cues (FACT: `FUN_0036A4F0`, `FUN_0033D3D0`)

| Pad mask (translated) | Question states | OK states |
|---|---|---|
| 0x400004 / 0x800008 (move; previous / next, wraps over 2) | cue 3 | nothing |
| 0x1000180 (confirm) | cue 0, takes the highlighted answer | cue 0, leave |
| 0x2000240 (cancel) | cursor -> NO, cue 2 | cue 4, nothing else |

Cursor `job+0x6C` (1 = YES), **default 0 = NO** in all four questions. Which pad buttons the masks are: as LOAD (GUESS:
circle / cross confirm, triangle / square cancel). Exact cue conditions depend on the screen's key translation; verify
by ear.

### 2.4 Presentation

As LOAD (`option.md` 11.7): backdrop 19654 (0x2EB, loop 0x2EC), panel 19669 with 0x2FA (30) in, 0x2FB (30) out,
opened at screen init together with the backdrop (FACT: `FUN_00369F60`, normal mode). Differences (FACT):

- Title picture, part 61: frame **21** (`scr+0xE4 + 20`; LOAD is 20).
- Six dots (part 60) in state 0x17: sequence **0x2FC** (loop, 150) with 0x396 (once, 30). Load state 0x12 uses
  0x2FD. State 0x15 has no dots.
- State change restarts the light blink.

While the panel animates the screen's translated command (cues, the `sys+0xC14` write) is gated; the raw pad bits
passed to the job are not gated there (FACT: `FUN_0036A4F0`). The job also runs ahead of the display queue (state 5 is
held 60 frames), so a confirm during "checking" may act on the not yet shown question, whose default is NO (GUESS). Times of states 0x17 / 0x15 are the card's (no fixed minimum). Before the
card is touched the job spends about 39 frames copying and checksumming (section 3), so 0x17 lasts at least that.

## 3. The job: card operations (FACT)

On OK with YES (states 0x0E-0x11), `FUN_0036A4F0` first sets **`sys+0xC14 = 1`** (`FUN_0023A1A0`), then the job runs
`FUN_0033C9E0`, one step per frame:

1. Copy `sys` into a staging buffer, 0x2000 bytes per frame (17 frames).
2. Header word +0 = extra size (0), word +4 = CRC16 of the first 0 bytes (0xFFFF).
3. Header word +8 = 0x21E28, word +0xC = CRC16 of the **staging copy**, 0x2000 bytes per frame.
4. Card library (`FUN_0019EEC0` -> `FUN_0019F1C0`, state 0xE / 0xF):
   - format first if needed (`sceMcFormat`);
   - space check;
   - folder absent: `mkdir /BISLPM-66022-SYS.00` (`sceMcOpen` with mode 0x40), then `sceMcGetDir` of it;
   - folder present with icon.sys: **delete icon.sys** first (the save is invalid until the end);
   - write, in this order, each file opened with mode **0x202** (`O_WRONLY | O_CREAT`, no truncate), one
     `sceMcWrite` per block (no chunking), closed, then `sceMcGetDir`:
     1. `BISLPM-66022-SYS.00` : header (16 bytes), then payload (0x21E28 bytes), same handle;
     2. `icon.00`;
     3. `icon.sys`.
   - `sceMcGetInfo`, done.

**All three files are rewritten on every save.** That mode 0x202 does not truncate is how the IOP card module behaves
(GUESS, not read here); a native writer should produce files of exactly the listed sizes. An error stops the sequence (state 0x19); nothing is deleted or
retried. Because icon.sys is last, a partial save shows as broken next time.

## 4. Data written

### 4.1 Header (FACT, reproduced)

| Offset | SYS value | Rule |
|---|---|---|
| +0x0 | 0 | size of the preview block (0 for SYS; 0xFB0 for RCQ / RTA) |
| +0x4 | 0xFFFF | CRC16 of `payload[0 : word0]`, zero-extended to u32 (empty -> 0xFFFF) |
| +0x8 | 0x21E28 | payload size |
| +0xC | | CRC16 of the whole payload, zero-extended to u32 |

CRC16: poly 0x1021, init 0xFFFF, MSB first, no reflection, no final xor (table at 0x3C79C0 equals the computed CCITT
table). All words little-endian. Recomputing the four words from the payload matches the existing
`game/mc0/BISLPM-66022-SYS.00` file exactly, and also the RCQ and RTA files. This resolves the "unknown" words in
FORMATS.md 8b. File = header + payload, 138,808 bytes.

### 4.2 Changes to `sys`

- Before writing, by this screen: only `sys+0xC14 = 1` (u32). Its meaning is **OPEN**.
  It is set on YES even if the save then fails.
- `sys+0x21E24` (u32) is the **play time in frames**: +1 per frame in `FUN_0020A4F0` (screen manager) and
  `FUN_001DA0E0`; shown as `v / 3600` minutes. It is saved as it is at copy time, not edited. Zeroed only at
  allocation (`FUN_00313B90` / `FUN_00313E30`) and then replaced by the loaded value. Frame rate and the screens where
  it does not run: **OPEN**.
- `sys+0` (= 1, usable save) is not set by this screen; it is already 1 in a running conquest game.
- No other counters, no checksum inside the payload. Edits by the leave hooks of HOME / OPTION: none seen in the
  paths read, not searched exhaustively (**OPEN**).
- After writing: nothing else in `sys` changes (only job and slot bookkeeping, then the exit of section 1).

**OPEN:** what a save from a game with no loaded profile holds: `sys` then comes from the initialisers
(`FUN_00315980`, `FUN_00316C20`, `FUN_0023B970`, `FUN_00157230`; the last writes non-zero defaults) plus whatever the
allocator left. The port's `SaveData::zeroed()` is not equivalent and must never be written out.

A native writer must therefore write its whole `sys` buffer, with every change (options, cars, day, ...) stored in
it, plus the running play-time counter.

## 5. icon.sys and icon.00 (FACT, verified)

**icon.00** (27,806 bytes) is BUILD.DAT **TOC entry 0** as decoded by the normal reader; byte-equal to icon.00 in all
three save folders.

**icon.sys** (964 bytes) is built at run time (`FUN_0033E840`): zero-filled, then

| Offset | Content | ELF source |
|---|---|---|
| 0x000 | "PS2D" | 0x3DE3E0 |
| 0x006 | u16 title line break = 24 | `*0x3C78A4` |
| 0x00C | u32 transparency = 0x60 | constant |
| 0x010 | 4 x 4 u32 background colours | 0x3C7800 (0x40) |
| 0x050 | 3 light directions (4 floats each) | 0x3C7840 (0x30) |
| 0x080 | 3 light colours | 0x3C7870 (0x30) |
| 0x0B0 | ambient colour | 0x3C77F0 (0x10) |
| 0x0C0 | title, Shift-JIS "峠の伝説　システムデータ" | string at `*0x3C78A0` |
| 0x104 / 0x144 / 0x184 | "icon.00" (list, copy, delete) | name table 0x3B1B50 |

Rebuilt from these ELF bytes it equals the existing SYS `icon.sys` byte for byte (`elf.py`). (RCQ / RTA titles get a
suffix appended; not needed here.) Folder and data file name: "BISLPM-66022-SYS" + ".00".

## 6. Captures still needed (reference emulator)

States that write change the card: they need the user's permission and a disposable copy of the PCSX2_ref card.

- From OPTION: fade / panel entry, checking text, question 0x10 with the cursor on NO; NO -> return to OPTION
  (no write).
- From END GAME: the same, to see the fade and the return to HOME on NO (no write).
- YES: state 0x17 (dots, duration), 0x18, the return (OPTION and mode select).
- New-card question 0x0F (empty card); no card (9); full card (0x1E); unformatted (0x0E); broken save (0x11).
- Title picture frame 21, cue sounds.
- A file comparison of the written folder against a native write from the same `sys` (all three files).

## Native state (2026-12-26)

- Files: `formats/save_writer.*` (slot check, backup, write), `scenes/option_*` (the page, shared with LOAD), `home_state` / `main_scene` (END GAME, question 2 = YES).
- Folder: `<game folder>/mc0`. A folder given with `--memcard`, and any scripted run, is written only with `--memcard-write`; a `save_snapshot` folder never. The old save folder is first copied to `mc0_backup/<time>/` next to `mc0` and compared; if that fails nothing is written and the page ends in 0x19. New files are written beside the old ones, read back, then renamed over them.
- `sys+0x21E24` counts one per tick from the first mode select on.
- Checked on copies: an unchanged `sys` gives the same three files byte for byte; backup impossible, no permission and a write-protected file leave the old save as it was; a save made after buying and painting a car was put on a throwaway card and loaded by the game in PCSX2: HOME and the END GAME question 42 to 47 dB, GARAGE with the painted car 40.8 to 41.7 dB on frames where the turntable angle matches (33.7 where it is half a step off).
- Compared with PCSX2_ref (2026-12-27, SAVE from OPTION on throwaway copies of the card): checking, question NO / YES, saving with the dots, done, panel in and out,
  NO and OK back to OPTION: 45 to 48 dB in both fields, with the native input 8 to 14 frames earlier than the pad of the reference. Checking text 32 labels, saving 151 labels
  (the time of the memory card; a normal run waits only 60). The saved files are the same byte for byte except the play time and its checksum.
- Left out: unformatted card, no card, card full. The END GAME way in uses the same page (its fade was not captured with YES).
