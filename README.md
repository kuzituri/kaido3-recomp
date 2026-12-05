# kaido3-recomp

[日本語](README.ja.md)

A project to run KAIDO -Touge no Densetsu- (KAIDO-峠の伝説-, `SLPM_660.22`) natively on Windows, lighter than an emulator. KAIDO is the Japanese release of the game known in North America as Tokyo Xtreme Racer: Drift 2.

The repository has two parts:

- **Native port** (`native/`): a C++ re-implementation of the game on SDL3 and SDL_GPU (Direct3D 12 or Vulkan). It runs no PS2 code at run time: there is no EE, IOP, VU or GS emulation. Each screen is rewritten from the game's own disc assets and logic. This is the goal of the project.
- **Oracle** (`PS2Recomp/`): a fork of the [PS2Recomp](https://github.com/ran-j/PS2Recomp) static recompiler with a GS reimplementation (CPU and OpenGL renderers). It runs the original game code and is used to produce the reference frames and traces that every native screen is compared with.

> No game data is included. You need your own legally obtained copy of the game. Data extracted from the disc, the generated game code (`PS2Recomp/ps2xRuntime/src/runner/sub_*.cpp`) and reference frames are never committed; the native port reads everything from the disc and the memory card at run time.

| Title screen (native, done) | GARAGE (native, in progress) |
|---|---|
| ![Title screen drawn by the native port](docs/screenshot-native-title.png) | ![GARAGE drawn by the native port](docs/screenshot-native-garage.png) |

*Both frames are drawn by the native port (no PS2 code at run time).*

## Status (native port)

| Screen | State |
|---|---|
| LOAD SYSTEM DATA, copyright, opening movie, title, attract loop | done, compared with the oracle |
| Game-mode select, CONQUEST sub menu | done |
| HOME (screen 0x0D): built from the save, cursor, OK on GARAGE | done |
| GARAGE (screen 0x0A): 3D car with wheels, floor reflection, shadow, composite under the 2D menu; cursor (9 items, wrap), CANCEL back to HOME, re-entry | in progress: runs end to end, but not yet within the 35 dB acceptance (car region about 17 dB) |
| Everything after GARAGE (tune-up, races, ...) | not started |

- Up to HOME it runs at 60 fps on the development PC with a few percent of one CPU core (GARAGE not measured yet); Direct3D 12 and Vulkan output are byte-identical.
- No BGM or sound effects yet (the sound driver is not ported), and no memory-card writes (the save is read only).

Acceptance per screen: PSNR of at least 35 dB against the oracle's frames (interlace handled on the comparison side; text areas are checked by eye). Details: [native/docs/DESIGN.md](native/docs/DESIGN.md), formats in [native/docs/FORMATS.md](native/docs/FORMATS.md), per-screen specs in [native/docs/scenes/](native/docs/scenes/).

## Layout

```text
/native/       the native port: src/ (formats, render, scenes, ui, input, platform), shaders/ (HLSL), tools/ (Python references and comparison tools), docs/
/PS2Recomp/    the oracle: PS2Recomp engine (ps2xAnalyzer, ps2xRecomp, ps2xRuntime, ps2xIOP, ...)
/config/       kaido3.toml, the recompiler config for the oracle
/scripts/      build_native.ps1, build_release.ps1, run.ps1 and helpers
/tools/        Python analysis helpers and Ghidra scripts
/game/         (not tracked) your game files, see game/README.md
/build/        (not tracked) build output, reference frames, traces
```

## Native port

### Build (Windows)

Requirements: Visual Studio (MSVC, with its bundled CMake) and Python 3. SDL3 is fetched by CMake if not installed. The opening movie uses an LGPL shared build of FFmpeg (`native/tools/fetch_ffmpeg.ps1`); shaders are compiled with DXC (`native/tools/fetch_dxc.ps1`, `native/tools/compile_shaders.ps1`; the generated headers are committed).

```powershell
powershell -NoProfile -File scripts/build_native.ps1
```

Output: `build/native/Release/kaido_native.exe`.

### Run

```powershell
build\native\Release\kaido_native.exe --game game --memcard <folder with your memory card data>
```

| Option | Meaning |
|---|---|
| `--game <folder-or-iso>` | game files: an extracted folder or an ISO image (if omitted, a game folder is searched for) |
| `--memcard DIR` | memory card folder; the save is read, never written |
| `--driver direct3d12\|vulkan` | GPU backend |
| `--show-fps` | FPS overlay (F3 toggles) |
| `--fixed-step --frames N --capture-dir DIR [--capture-from F]` | deterministic run that writes frames for comparison |
| `--input-script SCRIPT` | scripted pad input, `sec:button:holdMs,...` (same time units as the oracle's `PS2X_INPUT_SCRIPT`) |
| `--log-scene` | log scene changes and press labels |
| `--dev-garage3d` | development: start in a pinned GARAGE state |

Comparison with the oracle: `python -I native/tools/compare_native.py --help`.

## Oracle

### Build and run

```powershell
powershell -NoProfile -File scripts/build_release.ps1
build\ps2xRuntime\Release\ps2EntryRunner.exe <path>\SLPM_660.22
```

Regenerate the game code with `ps2xRecomp` first; see the upstream README kept as [PS2Recomp/README.md](PS2Recomp/README.md). `run.bat` and `scripts/run.ps1` run `game\SLPM_660.22` with the OpenGL renderer.

What the fork adds to PS2Recomp: a native SPU2 / libsd / cdvdstm on the IOP side (menu BGM streams and loops), MPEG end-of-stream handling, an OpenGL 4.3 GS renderer validated pixel by pixel against the CPU renderer (including perspective-textured and alpha-test-with-Z draws for 3D scenes), fixes that make the GARAGE 3D car correct (`sceVu0ecossin` stub, VU1 `JR`/`JALR`), and env-gated traces (GS, VU1, calls, memory watch) used to study the game. 3D scenes are slow (GARAGE about 4 game fps), bound by the EE thread (recompiled EE code plus the interpreted VU1).

### Environment variables (selection)

| Variable | Meaning |
|---|---|
| `PS2X_GS_BACKEND` | `gl` (OpenGL renderer) or `cpu` (software renderer, default when unset) |
| `PS2X_INPUT_SCRIPT`, `PS2X_INPUT_SCRIPT_VSYNC=1` | scripted pad input; with VSYNC=1 times count in emulated seconds (vsync/60) |
| `PS2X_EXIT_AFTER_VSYNC` | exit after the given vsync |
| `PS2X_FRAME_DUMP_DIR`, `_FROM`, `_EVERY`, `_LIMIT` | dump presented frames |
| `PS2X_TRACE_GS` (`_FROM`, `_TO`, `_DUMPTEX`, `_HOSTDUMP`) | GS draw / register / upload trace for a vsync window |
| `PS2X_TRACE_VU` (`_FROM`, `_TO`, `_RUNMEM`, ...) | VIF1 / VU1 trace (unpacks, runs, XGKICK packets) |
| `PS2X_FPS_LOG=1`, `PS2X_GS_GL_STATS=1` | FPS and GL renderer statistics |
| `PS2X_GS_THREAD=0` | run GS work on the EE thread |

## License and credits

The oracle is based on [ran-j/PS2Recomp](https://github.com/ran-j/PS2Recomp) and its contributors and is distributed under the same license; see [LICENSE](LICENSE) (GNU GPL). The native port's design follows the approach of [GT3-revisited](https://github.com/matt-pulsipher/GT3-revisited) (MIT); see native/docs/DESIGN.md.
