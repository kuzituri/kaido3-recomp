# kaido3-recomp

[日本語](README.ja.md)

A project to run KAIDO -Touge no Densetsu- (KAIDO-峠の伝説-, `SLPM_660.22`) natively on Windows, lighter than an emulator. KAIDO is the Japanese release of the game known in North America as Tokyo Xtreme Racer: Drift 2.

The repository has two parts:

- **Native port** (`native/`): a C++ re-implementation of the game on SDL3 and NVRHI (Direct3D 12 or Vulkan). It runs no PS2 code at run time: there is no EE, IOP, VU or GS emulation. Each screen is rewritten from the game's own disc assets and logic. This is the goal of the project.
- **Oracle** (`PS2Recomp/`): a fork of the [PS2Recomp](https://github.com/ran-j/PS2Recomp) static recompiler with a GS reimplementation (CPU and OpenGL renderers). It runs the original game code and is used to produce the reference frames and traces that every native screen is compared with.

> No game data is included. You need your own legally obtained copy of the game. Data extracted from the disc, the generated game code (`PS2Recomp/ps2xRuntime/src/runner/sub_*.cpp`) and reference frames are never committed; the native port reads everything from the disc and the memory card at run time.

![Driving on the TEST COURSE in the native port](docs/screenshot-native-test-course.png)

*Driving on the TEST COURSE (TUNE UP -> TEST RUN), drawn by the native port.*

| Title screen | GARAGE |
|---|---|
| ![Title screen drawn by the native port](docs/screenshot-native-title.png) | ![GARAGE drawn by the native port](docs/screenshot-native-garage.png) |

*All frames are drawn by the native port (no PS2 code at run time).*

## Status (native port)

| Screen | State |
|---|---|
| LOAD SYSTEM DATA, copyright, opening movie, title, attract loop | done, compared with the oracle |
| Game-mode select, CONQUEST sub menu | done |
| HOME (screen 0x0D): built from the save, cursor, OK on GARAGE | done |
| GARAGE (screen 0x0A): 3D car (body, wheels from the save, rear licence plate), floor reflection, shadow, 2D menu; front and rear views | done, within 35 dB (car region about 37 dB) |
| TUNE UP (0x2C) -> TEST RUN (0x2A): course select, direction / weather, shift-assist popup, fade | done, within 35 dB |
| TEST COURSE (race 0x34): course and car, START YOUR ENGINE / countdown / GO, HUD (speed, gear, tachometer, TIRE and BRAKE gauges) | start view within 35 dB; driving works |
| Driving on the TEST COURSE: engine, gearbox (MT), throttle / brake / ABS, steering, tyre forces, suspension, road surface, wall collision, tyre smoke, skid marks, dirt, brake glow | in progress: translated from the game's code and checked against oracle traces; a few constants are still fitted |
| Everything else (other courses, races against rivals, shops, ...) | not started |

- Up to HOME it runs at 60 fps on the development PC with a few percent of one CPU core (3D scenes not measured yet); Direct3D 12 and Vulkan output match.
- Saving goes to `<game folder>/mc0` (the previous save is copied to `<game folder>/mc0_backup/<time>/` first); a folder given with `--memcard` is only written with `--memcard-write`.
- No BGM or sound effects yet (only the opening movie has sound; the sound driver is not ported).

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
| `--memcard DIR` | memory card folder (read-only unless `--memcard-write` is given) |
| `--memcard-write` | allow saving to the folder given with `--memcard` (without `--memcard`, saving goes to `<game folder>/mc0`; the previous save is copied to `<game folder>/mc0_backup/<time>/` first) |
| `--driver direct3d12\|vulkan` | GPU API; default `direct3d12` |
| `--show-fps` | FPS overlay (F3 toggles) |
| `--fullscreen` | start in fullscreen (F11 or Alt+Enter toggles it) |
| `--render-scale auto\|1..5` | render resolution as a multiple of 640x448; 5 = 3200x2240, for 4K displays. Default `auto` (follows the window), 1 = the original, and the default of `--fixed-step` / `--input-script` runs. F10 steps through the settings |
| `--aa none\|fxaa\|msaa\|taa\|ssaa` | anti-aliasing of the 3D picture; default `none`. `msaa` = 4 samples, `ssaa` = twice the render scale. F9 steps through them |
| `--fixed-step --frames N --capture-dir DIR [--capture-from F]` | deterministic run that writes frames for comparison |
| `--input-script SCRIPT` | scripted pad input, `sec:button:holdMs,...` (same time units as the oracle's `PS2X_INPUT_SCRIPT`) |
| `--log-scene` | log scene changes and press labels |
| `--dev-garage3d` | development: start in a pinned GARAGE state |
| `--dev-race` | development: start on the TEST COURSE |

Comparison with the oracle: `python -I native/tools/compare_native.py --help`.

## Oracle

### Build and run

```powershell
powershell -NoProfile -File scripts/build_release.ps1
build\ps2xRuntime\Release\ps2EntryRunner.exe <path>\SLPM_660.22
```

Regenerate the game code with `ps2xRecomp` first; see the upstream README kept as [PS2Recomp/README.md](PS2Recomp/README.md). `run.bat` and `scripts/run.ps1` run `game\SLPM_660.22` with the OpenGL renderer.

What the fork adds to PS2Recomp: a native SPU2 / libsd / cdvdstm on the IOP side (menu BGM streams and loops), MPEG end-of-stream handling, an OpenGL 4.3 GS renderer validated pixel by pixel against the CPU renderer (including perspective-textured and alpha-test-with-Z draws for 3D scenes), fixes that make the GARAGE 3D car correct (`sceVu0ecossin` stub, VU1 `JR`/`JALR`), a VU1 microcode to C++ translator (bit-identical to the interpreter in game), and env-gated traces (GS, VU1, calls, memory watch) used to study the game. 3D scenes are slow: with the VU1 microcode translated to C++ (`PS2X_VU1_TRANSLATED=1`) GARAGE runs at about 16-18 game fps and driving at about 18 fps, still bound by the EE thread.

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
