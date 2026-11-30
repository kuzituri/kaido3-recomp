# kaido3-recomp

[日本語](README.ja.md)

A private working fork of [PS2Recomp](https://github.com/ran-j/PS2Recomp), the PlayStation 2 static recompiler. It is used to get one game, KAIDO -Touge no Densetsu- (KAIDO-峠の伝説-, `SLPM_660.22`), running natively on Windows. Along the way it adds runtime, IOP and GS features.

The original upstream README is kept as [PS2Recomp/README.md](PS2Recomp/README.md). See it for the general recompiler workflow: `ps2xAnalyzer`, `ps2xRecomp` and the TOML configs.

> No game data is included. You need your own legally obtained copy of the game, and the generated game code (`ps2xRuntime/src/runner/sub_*.cpp`, `register_functions.cpp`) is not committed.

## What this fork adds

- **IOP / audio:** a native SPU2, libsd and cdvdstm modules, and IOP-to-EE `sceSifCallRpc`. The game's sound driver uses these to stream and loop the menu BGM.
- **MPEG HLE:** a correct end of stream. The opening movie finishes, and then the title, PRESS START and movie loop runs.
- **EE scheduler:** RPC end callbacks are deferred while SBUS interrupts are masked.
- **GS:** fixes to the CPU renderer, plus an experimental **OpenGL 4.3 hardware renderer**. It is validated pixel by pixel against the CPU renderer.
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

## Environment variables

| Variable | Meaning |
|---|---|
| `PS2X_GS_BACKEND` | `cpu` (default) or `gl` (experimental OpenGL 4.3 renderer) |
| `PS2X_GS_GL_SHADOW=1` | GL renderer only. A CPU shadow renderer checks every GPU result against VRAM; slow, for debugging |
| `PS2X_SHOW_FPS=0` | Hide the FPS overlay. F3 also toggles it |
| `PS2X_INPUT_SCRIPT` | Scripted pad input, `sec:button:holdMs[:repeat:count],...` |
| `PS2X_INPUT_SCRIPT_VSYNC=1` | Script times count in emulated seconds (vsync/60), not wall-clock time |
| `PS2X_FRAME_DUMP_DIR`, `_EVERY`, `_LIMIT` | Dump presented frames |
| `PS2X_AUDIO_DUMP` | Dump audio output (48 kHz stereo s16le) |
| `PS2X_PROFILE_SECONDS`, `PS2X_PROFILE_DELAY` | Host sampling profiler |

## Status

- Boot, the opening movie, the title, the menu, and the CONQUEST to GARAGE path work on the CPU renderer. Menu BGM plays and loops.
- The GL renderer produces identical output, but it is still slower than the CPU renderer: about 24 vs 60 vsync/s in the movie. Readbacks for transfers and CLUT loads are the remaining cost.
- The GARAGE screen drops to about 40 vsync/s on the CPU renderer because of its 3D rendering cost.

## License and credits

This fork is based on [ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) and its contributors. It is distributed under the same license; see [LICENSE](LICENSE) (GNU GPL).
