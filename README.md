# kaido3-recomp

[日本語](README.ja.md)

![Opening movie running natively (OpenGL renderer)](docs/screenshot-opening-s15.png)

*The opening movie running natively on Windows with the OpenGL renderer.*

A fork of [PS2Recomp](https://github.com/ran-j/PS2Recomp), the PlayStation 2 static recompiler, for getting one game, KAIDO -Touge no Densetsu- (KAIDO-峠の伝説-, `SLPM_660.22`), running natively on Windows. KAIDO is the Japanese release of the game known in North America as Tokyo Xtreme Racer: Drift 2. Along the way it adds runtime, IOP and GS features.

The original upstream README is kept as [PS2Recomp/README.md](PS2Recomp/README.md). See it for the general recompiler workflow: `ps2xAnalyzer`, `ps2xRecomp` and the TOML configs.

> No game data is included. You need your own legally obtained copy of the game, and the generated game code (`ps2xRuntime/src/runner/sub_*.cpp`, `register_functions.cpp`) is not committed.

## What this fork adds

- **IOP / audio:** a native SPU2, libsd and cdvdstm modules, and IOP-to-EE `sceSifCallRpc`. The game's sound driver uses these to stream and loop the menu BGM.
- **MPEG HLE:** a correct end of stream. The opening movie finishes, and then the title, PRESS START and movie loop runs.
- **EE scheduler:** RPC end callbacks are deferred while SBUS interrupts are masked.
- **GS:** an **OpenGL 4.3 hardware renderer**, used by default by `run.bat` and `scripts/run.ps1`, plus fixes to the CPU (software) renderer. The OpenGL output is validated pixel by pixel against the CPU renderer.
- **Tooling:** an FPS overlay, scripted input, frame and audio dumps, and a host sampling profiler.

## Layout

```text
/              this game project: README, .recomp.json, .gitignore, .github/
/PS2Recomp/    the PS2Recomp engine: ps2xAnalyzer, ps2xRecomp, ps2xRuntime, ps2xIOP, ps2xStudio, ps2xTest, ...
/config/       kaido3.toml, the recompiler config for the game
/scripts/      build_release.ps1, build_debug.ps1, run.ps1 and small helpers
/tools/        Python analysis helpers, and tools/ghidra/ (Ghidra scripts)
/game/         (not tracked) your game files (see game/README.md)
/build/        (not tracked) build output
```

## Build (Windows)

Requirements: Visual Studio 2022 (MSVC), CMake and Python 3.

```powershell
powershell -NoProfile -File scripts/build_release.ps1
```

The runner is built at `build/ps2xRuntime/Release/ps2EntryRunner.exe`. Regenerate the game code with `ps2xRecomp` first; see the upstream README.

## Run

```powershell
build\ps2xRuntime\Release\ps2EntryRunner.exe <path>\SLPM_660.22
```

Or run `powershell -NoProfile -File scripts/run.ps1`, which runs `game\SLPM_660.22`.

On Windows 10 or 11 you can also double-click `run.bat`. It uses `game\SLPM_660.22` and the gl renderer by default; `run.bat <path to SLPM_660.22> cpu` picks another ELF and the CPU renderer. Logs go to `run.log` and `run_err.log` next to the exe.

## Environment variables

| Variable | Meaning |
|---|---|
| `PS2X_GS_BACKEND` | `gl` (OpenGL 4.3 renderer; set by `run.bat` and `scripts/run.ps1`) or `cpu` (software renderer; used when the variable is unset) |
| `PS2X_GS_GL_SHADOW=1` | GL renderer only. A CPU shadow renderer checks every GPU result against VRAM; slow, for debugging |
| `PS2X_GS_THREAD=0` | Run GS work on the game (EE) thread instead of the dedicated GS thread (on by default) |
| `PS2X_GS_THREAD_VSYNC_AHEAD` | How many vblanks the game thread may run ahead of the GS thread (default 2) |
| `PS2X_GS_SYNCPATH_DRAIN=1` | Make `sceGsSyncPath` wait until the GS thread has drained its queue (the old behaviour) |
| `PS2X_FPS_LOG=1` | Print game and host FPS once per second (`[FPS]`) |
| `PS2X_GS_GL_STATS=1` | GL renderer only. Print readback counts and timings by reason every 5 s (`[GS-GL-STATS]`) |
| `PS2X_GS_GL_MMDBG=1` | GL renderer only, with `PS2X_GS_GL_SHADOW=1`. On a mismatch, dump the recent GS operations that touched the mismatched pages |
| `PS2X_SHOW_FPS=0` | Hide the FPS overlay. F3 also toggles it |
| `PS2X_INPUT_SCRIPT` | Scripted pad input, `sec:button:holdMs[:repeat:count],...` |
| `PS2X_INPUT_SCRIPT_VSYNC=1` | Script times count in emulated seconds (vsync/60), not wall-clock time |
| `PS2X_FRAME_DUMP_DIR`, `_EVERY`, `_LIMIT` | Dump presented frames |
| `PS2X_AUDIO_DUMP` | Dump audio output (48 kHz stereo s16le) |
| `PS2X_PROFILE_SECONDS`, `PS2X_PROFILE_DELAY` | Host sampling profiler |

## Status

- Boot, the opening movie, the title, the game-mode select screen, and the CONQUEST to HOME path work on the CPU renderer. Menu BGM plays and loops.
- The GL renderer produces identical output (0 shadow mismatches in the movie and HOME) and is now faster than the CPU renderer:

  | Scene | gl (vsync/s) | cpu (vsync/s) |
  |---|---|---|
  | Opening movie | about 60 | about 53 |
  | Game-mode select | about 60 | about 50 |
  | HOME | about 60 | about 42 |

- GPU readbacks dropped from about 550/s to about 150/s after fixing false overlap hits (non-indexed CLUT loads, and depth buffers tested with the wrong page geometry).
- The GS runs on its own thread, and the game thread no longer waits for it in `sceGsSyncPath`. Decoded textures are cached by palette contents and revalidated against their source bytes.
- Known issue: the 3D car view (HOME → PLAYER'S CAR) draws garbage geometry and drops to a few vsync/s on both renderers. The bad vertex data is produced by game code on the EE side; the root cause is still being investigated.

## License and credits

This fork is based on [ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) and its contributors. It is distributed under the same license; see [LICENSE](LICENSE) (GNU GPL).
