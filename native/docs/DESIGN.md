# KAIDO native port: design memo

Status: draft for review. Scope: the native (no-PS2-code) port of KAIDO -Touge no Densetsu- (SLPM-66022).

Reference study: GT3-revisited (https://github.com/matt-pulsipher/GT3-revisited), commit
`b17ea203e025dfcad5731b88276ae4d711e29026` (2026-12-02), read from a shallow clone. Its
`LICENSE` is MIT, "Copyright (c) 2026 Matthew Pulsipher and the GT3 Revisited contributors".
All paths in section 2 and section 8 are relative to the root of that repository.
Anything not marked "GT3:" is our own proposal.

Files the brief named that exist in GT3-revisited: `README.md`, `docs/ARCHITECTURE.md`,
`docs/dev/RENDERING.md`, `CMakeLists.txt`, `src/`, `cmake/Dependencies.cmake`,
`docs/dev/MOVIES.md`, `docs/formats/pss.md`, `docs/dev/TESTING.md`, `docs/dev/DIFF_HARNESS.md`,
`THIRD-PARTY-NOTICES.md`. Nothing requested is missing.

---

## 1. Goal and non-goals

### Goal
- A PC executable that runs KAIDO from the user's own disc (ISO or CHD) or from an extracted
  folder (`<repo>\game\`), with no PS2 code, no EE/IOP/VU emulation and no GS emulation at runtime.
  Game logic is rewritten in C++; graphics are drawn by a new renderer (NVRHI, section 20) from the game's own
  disc assets.
- Milestone 1: the boot copyright/logo screens, shown natively.
- Milestone 2: the opening movie (`MOV\*.PSS`, MPEG-2 program stream), decoded with FFmpeg.
- Milestone 3 onward: title and menus, then gameplay scenes, each compared with the oracle below.

### Non-goals
- No runtime dependence on PS2Recomp, its recompiled code, or its GS backends. They are the
  oracle, not a component.
- No byte-exact output. Acceptance is numeric (below), not pixel equality.
- No modding framework, online play, or VR in the first milestones (GT3 has all three; we skip them).
- No shipping of game data. Extracted data under `<repo>\game\` is never committed, and the native
  build never writes game data to disk.

### Oracle and acceptance

Since 2026-12-22 the accepted picture reference is PCSX2_ref, see `pcsx2_compare.md` (rules, scores). The oracle rules below are history; the 35 dB bar stays.
- The oracle is the existing static recompiler plus GS emulation (`PS2Recomp\`), run with
  `PS2X_GS_BACKEND=gl` and `PS2X_FRAME_DUMP_DIR` set. Its frame dumps are the "correct picture".
- Acceptance per scene: **PSNR >= 35 dB** between the native frame and the oracle frame for the
  same scene and the same frame index, computed on RGB at the oracle's resolution. The metric and
  the frame-matching rule are in section 7.
- Text-heavy screens (HOME, the CONQUEST sub menu): the same 35 dB bar on everything EXCEPT the text
  regions, which are left out of the dB check and get a visual check instead (section 7, "Text-exclusion rule").

---

## 2. Lessons from GT3-revisited

### 2.1 Layering of `src/`

GT3: `docs/ARCHITECTURE.md` (diagram and "Modules" table), directory listing of `src/`.

| Directory | Role in GT3 | Note for us |
|---|---|---|
| `base/` | logging, `File` (SDL_IOStream), INI, zlib, SHA-256, frame clock, game RNG, PS2 float helpers | Keep the small, generic parts (file, reader, log, INI, clock). Skip PS2-specific math (`ee_*`, `ps2_float`). |
| `disc/` | ISO9660, disc identification, `CORE.GT3`, `GT3.VOL` packing, CHD (libchdr) | ISO9660 and disc open are reusable. `GT3.VOL` and `CORE.GT3` are GT3-specific; KAIDO's archive layout is ours to write. |
| `vfs/` | mods layered over `GT3.VOL` (`files/` mirroring paths overrides, priorities) | Only a pattern. GT3 has no loose-folder game source. We add one (section 3). |
| `formats/` | decoders: textures (`Tex1` + GS memory model), music (`.ads`), sound banks, models, courses, menus, text, databases, movies, saves | KAIDO formats are documented in our `docs/FORMATS.md` (other agent). GT3's code is a model for structure only. |
| `video/` | own MPEG-2 decoder, PSS demux, movie player on a worker thread (~2,557 lines) | See 2.5 and section 8: we use FFmpeg, GT3's decoder is only a reference. |
| `audio/` | SDL audio streams; SPU2-style voice mixer, reverb, sequencer, ADS music streaming | Pattern: the audio thread pulls from a copy of the voice state (ARCHITECTURE.md, "Threading"). |
| `input/` | virtual DualShock 2, bindings, rumble, touch | Implemented for the pad, with vibration while driving (section 16). Touch not needed. |
| `render/`, `scene/` | SDL_GPU device, shaders, model upload, showroom, views | Section 2.3 and 2.4. |
| `platform/` | tilt, display insets, render scale, recent discs, Discord status | Only the parts we need (window/user dirs). |
| `menu/`, `race/`, `sim/`, `track/`, `game/`, `net/` | game flow and gameplay | Not relevant to our milestones; they show the scope of the original rewrite. |
| `app/` | screens and main menu; `App` owns a screen stack | Pattern for the scene state machine (section 6). |

Dependency direction (GT3: `docs/ARCHITECTURE.md`): `app/` sits at the top and calls `input/`,
`audio/`, `formats/`, `vfs/`. `vfs/` sits on `disc/`, which sits on `base/`. Rendering and scenes
are reached from `app/`. Principle worth keeping: "Everything through the VFS" (engine code asks
for `"bgm/race_a05.ads"`, never for "the disc").

Threads (GT3: `docs/ARCHITECTURE.md`, "Threading"): the main thread runs input, logic and
rendering; SDL's audio thread pulls decoded audio; movie playback decodes on a worker; a background
thread builds GPU pipelines (`GpuContext::warm_pipelines`, `src/render/gpu_context.h`). `File::read_at`
is mutex-protected so the disc can be read from two threads (`src/base/file.h`).

### 2.2 Disc image reading and VFS

- **Opening.** `Disc::open(path)` in `src/disc/disc.cpp` (line ~66): opens the file with `File::open`
  (SDL_IOStream, so Android `content://` URIs work), detects CHD by content (`ChdImage::is_chd`,
  `src/disc/chd_image.*`, via libchdr), then parses the ISO9660 layers (`iso_layers`, dual-layer
  aware). There is no folder-based source: `Disc::open` takes an image file only.
- **ISO9660.** `src/disc/iso9660.h` and `src/disc/iso9660.cpp` (about 150 lines together). Read-only,
  2048-byte sectors. `Iso9660::list(path)` lists a directory, `find(path)` looks a file up with a
  case-insensitive comparison and strips the `;1` version suffix (`iso9660.cpp` around line 80-90),
  `read(entry)` reads a whole file, `offset(entry)` gives the byte offset (for streaming).
  The comment in the header says PS2 discs are ISO9660 plus a UDF bridge and that the ISO9660 view
  is sufficient. This is a direct candidate for reuse.
- **SYSTEM.CNF.** `Disc::open` reads `SYSTEM.CNF`, takes `BOOT2`, strips the `cdrom0:\` prefix and
  the `;1` suffix to get the serial, and reads `VER` and `VMODE` (`src/disc/disc.cpp` lines ~86-96).
  The same idea gives us the KAIDO serial check (SLPM_660.22).
- **Virtual file system.** `src/vfs/vfs.h`: a `Vfs` that layers enabled mods over the base volume
  (`scan_mods`, priorities, `files/` mirroring the archive's paths). The base is GT3's `Volume`
  (`src/disc/volume.h`: a custom packed archive with gzip entries, `read`, `read_range` for
  streaming). Base files are reached by path through one object, so overrides work everywhere.
- **Concurrency.** `File::read_at` holds a mutex; `Volume::read_range` gives partial reads for
  streaming audio and video (`src/disc/volume.h`).

What GT3 does **not** have, and we need: a loose-folder base source. `<repo>\game\` (SLPM_660.22,
SYSTEM.CNF, BUILD.DAT, BUILD.TOC, IRX\, MOV\) should be a second implementation of the same
`read(path)` / `list(dir)` interface. `DiscSource` (ISO9660) and `FolderSource` (host folder) are
both needed, and the rest of the engine sees only the interface. See section 3.

### 2.3 SDL_GPU initialisation, frame loop and pacing

**Device and renderer** (GT3: `src/render/gpu_context.cpp`, `GpuContext::init` and `open_sdl_gpu`,
about lines 50-175; `docs/dev/RENDERING.md`, "Frame structure" and "Fallback"):
- `SDL_CreateGPUDeviceWithProperties` with `SDL_PROP_GPU_DEVICE_CREATE_SHADERS_SPIRV_BOOLEAN` and
  `..._SHADERS_MSL_BOOLEAN` set. **Only SPIR-V and MSL are offered.** No DXIL; GT3's own note says
  "we don't ship DXIL yet" (RENDERING.md, Fallback).
- Optional features are switched off to accept more GPUs: clip distance, depth clamping and
  indirect draw with first instance (`..._FEATURE_*_BOOLEAN` = false). Anisotropy is requested,
  and a second attempt with it off is made if the device refuses (the `for (bool aniso : {true,
  false})` loop). Comment in the source: SDL rejects GPUs such as Mali that lack
  `shaderClipDistance`, so GT3 avoids needing it.
- Debug layers follow a config flag (`SDL_PROP_GPU_DEVICE_CREATE_DEBUGMODE_BOOLEAN`).
- The 2D renderer is created on the same device with `SDL_CreateGPURenderer(device, window)`
  (SDL >= 3.4; `gpu_context.cpp` line ~140). It owns the swapchain. GT3 therefore does not call
  `SDL_ClaimWindowForGPUDevice` or `SDL_SetGPUSwapchainParameters` itself; a grep of
  `src/render/gpu_context.cpp` finds neither.
- Fallback on failure: 2D only, or OpenGL ES 3.0 via their own `gpu_gles.*` (for PCs without a
  Vulkan driver: NVIDIA GeForce 400/500, Intel HD 2000-4000, AMD HD 2000-6000; RENDERING.md,
  "OpenGL ES").

**Frame structure** (GT3: `docs/dev/RENDERING.md`, "Frame structure"): per frame, 3D views render
into their own command buffer and offscreen RGBA8 targets; the 2D renderer then composites them as
textures (`SDL_PROP_TEXTURE_CREATE_GPU_TEXTURE_POINTER`); `SDL_RenderPresent` submits last. UI is
drawn with `SDL_Renderer`, not with a custom sprite pipeline. Our milestone 1 does not need
GT3's UI layer; it needs a textured-quad pipeline on SDL_GPU.

**Frame loop** (GT3: `src/app/main.cpp`, 46 lines): `#define SDL_MAIN_USE_CALLBACKS 1`, then
`SDL_AppInit` / `SDL_AppIterate` / `SDL_AppEvent` / `SDL_AppQuit`. `App::iterate` (`src/app/app.cpp`,
line ~855) reads `SDL_GetTicksNS` and computes the frame time.

**Pacing** (GT3: `src/app/app.cpp`, `App::apply_frame_limit`, lines ~575-600):
- Vsync is a flag (`[video] vsync`, default 1) applied through `SDL_SetRenderVSync` on the GPU
  renderer (`gpu_context.cpp` line ~173).
- The 60 fps limit is `SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, ...)`, set to the display refresh
  divided by an integer (so 120 Hz gives 60) when `limit_60fps` is on. Otherwise the loop runs at
  every refresh.
- The game logic runs at a fixed 60 steps a second (GT3: `docs/dev/DIFF_HARNESS.md`, which cites
  `docs/specs/physics.md` section 12). Rendering is decoupled from it.
- A fixed-step clock for deterministic captures: `src/base/frame_clock.h` (`frame_clock::set_fixed`,
  `step(ns)`). With `--shot`, each frame is exactly 1/60 s of game time, so frame N is the same
  picture on every run (`docs/dev/TESTING.md`, "--shot" and "--pace" section, lines ~93-112).
  This is what makes a PSNR comparison repeatable.

### 2.4 Shaders and build integration

GT3: `docs/dev/RENDERING.md` ("Shaders"), `src/render/shaders/compile_shaders.py` (header comment,
lines 1-18), `src/render/shaders/` (`model.vert`, `model.frag`, `gamma.*`, `present.*`, `no_color.frag`).

- **Source language: GLSL (Vulkan dialect), not HLSL.** GT3 writes GLSL and does not use
  SDL_shadercross anywhere (a search of the repository for "shadercross" returns nothing).
- **Offline only.** The pipeline is
  `GLSL --glslangValidator--> SPIR-V --spirv-opt--> SPIR-V`, plus
  `SPIR-V --spirv-cross--msl--> MSL` and `SPIR-V --spirv-cross--es--> GLSL ES 3.00` (the last for
  their OpenGL ES backend). The script writes C headers into `src/render/shaders/generated/`
  (`model_vert.h` etc.), each a 4-byte-aligned SPIR-V byte array plus MSL and GLSL ES strings.
- **Committed outputs.** The generated headers are committed, so CI and the Android build need no
  shader tools (`compile_shaders.py` header, and RENDERING.md "Shaders").
- **Binding conventions** (RENDERING.md, "Shaders"): vertex uniforms `set = 1`, fragment samplers and
  textures `set = 2`, fragment uniforms `set = 3`; MSL uses `--msl-decoration-binding` so the
  buffer and texture indices match SDL's Metal slots.
- **D3D12 (DXIL) not done.** RENDERING.md "Shaders" gives the recipe: `spirv-cross --hlsl
  --shader-model 60`, remap bindings to D3D12 spaces (vertex `b0 space1`; fragment `t0/s0 space2`
  and `b0 space3`), compile with `dxc -T vs_6_0 / ps_6_0`, and add `SDL_GPU_SHADERFORMAT_DXIL` to
  the device. Note the consequence on Windows: "On Windows, SDL picks Vulkan because we only
  offer SPIR-V and MSL" (RENDERING.md, Shaders). See open question 1.
- **Embedding.** The headers are compiled into the binary as byte arrays, and the GLSL ES /
  MSL variants come with the blob; `CreateGPUShader` is called with the format the driver accepts
  (`GpuContext::create_shader`, `src/render/gpu_context.cpp` around line 257: it tries PRIVATE,
  then SPIR-V, then MSL, with entry point `main` or `main0`).

### 2.5 Dependencies: how they are fetched

GT3: `cmake/Dependencies.cmake`, `CMakeLists.txt`, `THIRD-PARTY-NOTICES.md`.
- **SDL3:** `FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.4.12 GIT_SHALLOW TRUE)`, used only if `find_package(SDL3 CONFIG)` fails, with
  `SDL_STATIC ON` and two patches applied through `cmake/ApplyPatches.cmake`. Windows packages
  ship `SDL3.dll` instead (`GT3R_SDL_SHARED`). The pinned tag is in one variable,
  `GT3R_SDL_TAG`.
- **libchdr:** FetchContent, `GIT_TAG v0.3.0`, `EXCLUDE_FROM_ALL`.
- **zlib:** `find_package(ZLIB)` first, else FetchContent `v1.3.1`.
- **FFmpeg:** not used. GT3's decision is recorded in `docs/dev/MOVIES.md` ("Decoder choice"): they
  rejected FFmpeg for licence (LGPL/GPL) and for the autotools build not fitting CMake FetchContent.
  Our repo already depends on FFmpeg (per the brief), so that objection does not apply to us. See
  section 4 and open question 4.
- **Licence file:** `THIRD-PARTY-NOTICES.md` lists each dependency with its version and licence
  and quotes the texts. We copy that practice.

### 2.6 Verification and docs conventions

**Verification:**
- `gt3tool video-psnr` (`tools/gt3tool/cmd_video.cpp`, function `cmd_video_psnr` around line 178):
  decodes a movie and compares it frame by frame with a raw YUV file, using
  `psnr = 10 log10(255^2 * bytes / sum_sq_error)` (line ~217), 99 dB when the error is zero. It
  reports frame count match, min and mean PSNR, max sample difference and identical-frame count
  (`docs/dev/MOVIES.md`, table at lines ~180-199). This is the template for our frame comparer.
- The decoder accuracy claim for the movies is "PSNR above 77 dB" against FFmpeg's decode, and
  for the IPU stills "PSNR >= 87.7 dB" (`docs/dev/MOVIES.md` line ~195; `docs/formats/pss.md`
  lines ~115-118). They compare against FFmpeg, not against the console.
- The differential harness (`docs/dev/DIFF_HARNESS.md`) runs original code from the user's disc in
  a small R5900 interpreter and compares numbers with GT3's own code. It is for physics and
  logic. We have no equivalent, and we do not need one for rendering.
- Their rendering check is "the pictures match Vulkan's: 0.2% of pixels differ by more than 16 of
  255" for OpenGL ES against Vulkan (RENDERING.md, "OpenGL ES", measured section). That is a
  cross-backend check, the same idea as our oracle comparison.
- Unit tests: `gt3r_tests` (CMake), run with `ctest` (README, "Building"); the test plan by tier
  is in `docs/dev/TESTING.md`.

**Docs conventions:**
- `docs/` holds topic files (ARCHITECTURE.md, ROADMAP.md) and `docs/dev/` the developer notes
  (RENDERING.md, MOVIES.md, TESTING.md) with a "measured" line and file paths for each claim. Each
  dev doc names the source file it describes (`src/render/shaders/compile_shaders.py`, and so on).
- `docs/formats/` holds one file per format, with byte-level tables. Our `native/docs/FORMATS.md`
  follows the same idea.
- Our rule is the same: every claim in a design or format note names a file or a measurement.

---

## 3. Proposed layout for `native\`

```
native\
  CMakeLists.txt             top level; the gt3r-style project name is replaced by ours
  cmake\
    Dependencies.cmake       SDL3 (FetchContent), FFmpeg (see section 4)
  src\
    main.cpp                 SDL_MAIN_USE_CALLBACKS entry (adapted from GT3 src/app/main.cpp)
    platform\                window, user dirs, config file, logging, frame clock, crash log
    vfs\                     source interface; DiscSource (ISO9660 + CHD later), FolderSource (game\)
    formats\                 decoders; KAIDO archive and texture formats per native\docs\FORMATS.md
                             movie.cpp: FFmpeg-based PSS playback (milestone 2)
    render\                  SDL_GPU device, pipelines, quad/sprite batcher, texture cache, present
    scenes\                  scene state machine (section 6): boot, movie, title, ...
  shaders\
    *.hlsl                   single source (see section 4 for the decision)
    generated\               compiled blobs or headers, committed (no shader tools needed to build)
  tools\
    shadercross\             script that builds the SDL_shadercross CLI at a pinned commit (dev-only)
    psnr\                    frame comparer (section 7)
    dump_compare\            helpers for PS2X_FRAME_DUMP_DIR output
  tests\                     unit tests (format parsers, VFS, PSNR tool)
  docs\
    DESIGN.md                this file
    FORMATS.md               owned by the other agent; not touched here
```

Rules:
- `src/platform` is the only place that calls SDL windowing and file dialogs. Other code gets paths
  from `platform`.
- `src/formats` does no file I/O: it parses byte spans handed to it by `vfs`. This keeps it testable
  without a disc (GT3 does the same with `base/reader.h`, the `Reader` interface with `read_at`).
- `src/render` never includes game logic. Scenes build a draw list; render draws it.
- Game data is read at runtime from either the ISO or `<repo>\game\`, chosen by the VFS, so the
  rest of the code is unaware of the source. Extracted data is never committed (`.gitignore` must
  cover `game\`; this is part of milestone 1).

---

## 4. CMake plan

### 4.1 SDL3

- **Recommended:** FetchContent with **`release-3.4.12`**, the tag GT3 ships and tests on Windows,
  macOS, Linux and Android (GT3: `cmake/Dependencies.cmake`, `GT3R_SDL_TAG`). Use it with
  `find_package(SDL3 CONFIG QUIET)` first, as GT3 does.
- **Upgrade candidate:** `release-3.4.22` (published 2026-12-01, GitHub `libsdl-org/SDL`). Move to it
  once it is about two weeks old and our milestone 1 runs on it.
- SDL 3.4 is needed only for `SDL_CreateGPURenderer`. We use the SDL_GPU device directly, so 3.2 would
  work, but the pinned version is the one GT3 has tested with the same API surface. We do not
  patch SDL. GT3 carries two patches (`cmake/patches/`) for an AMD fullscreen issue and a haptic
  issue; neither applies to us yet.

### 4.2 SDL_shadercross (the brief's choice)

**Status (2026-12-03): SPIR-V is now produced, and the Vulkan path is verified.** The shadercross
CLI was not used. The shaders are compiled by `tools\compile_shaders.ps1` with two compilers:
- DXIL: Windows SDK dxc 10.0.26100.0. Its output for the current HLSL is byte-identical to the
  committed `shaders_gen\*_dxil.h`.
- SPIR-V: DirectXShaderCompiler **v1.10.2611** (GitHub release, published 2026-12-02, not a
  prerelease), asset `dxc_2026_11_26.zip`, SHA-256
  `c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113`. `tools\fetch_dxc.ps1`
  downloads it into `build\tools\dxc\`, checks the hash and extracts it. Target `vulkan1.0`.

The binding layout below is the one of the removed SDL_GPU renderer; section 20 has the current one.

The HLSL carries `[[vk::binding]]` and `[[vk::combinedImageSampler]]` attributes that give
SDL_GPU's set layout (VS uniforms set 1; PS combined image sampler set 2). The DXIL compile ignores
them. The renderer requests both formats and uses the blob that matches the driver SDL creates:
`direct3d12` gets DXIL, `vulkan` gets SPIR-V. A 992-frame capture on Vulkan is byte-identical to the
D3D12 capture, so SDL's Vulkan backend already handles the Y convention; the shaders are unchanged.

The notes below are the original shadercross investigation, kept for the record.

What we found (2026-12-03):
- **No releases and no tags.** `gh api repos/libsdl-org/SDL_shadercross/releases/latest` returns
  404 and `git ls-remote --tags` returns nothing. The only ref is `HEAD`, commit
  `44d743a8035bb1fb888ffd86c3b1ec30d4ddb2a6`, from 2026-12-02. **So we pin the commit, not a tag.**
- Its CMake (`CMakeLists.txt`) finds SDL3 with `find_package`, and for SPIR-V translation depends on
  SPIRV-Cross, SPIRV-Headers and SPIRV-Tools, which it vendors under `external/` with the
  `SDLSHADERCROSS_VENDORED` option. Its README says DXIL needs `dxcompiler.dll` and `dxil.dll`
  from DirectXShaderCompiler releases, and that SPIRV-Cross comes from the Vulkan SDK. Its CLI is
  built with `SDLSHADERCROSS_CLI` (default ON).
- The runtime library is optional for us: we only need the CLI, offline, to produce blobs.

Trade-off:

| | A. shadercross CLI, offline, committed blobs (brief's choice) | B. GT3's way: GLSL + glslangValidator + spirv-cross, committed headers | C. Precompiled blobs only, no tool in the repo |
|---|---|---|---|
| Output formats | SPIR-V, DXIL, MSL from one HLSL source | SPIR-V, MSL, GLSL ES; no DXIL | whatever is committed |
| Build of the tool | Heavy: DXC (LLVM) and SPIRV-Cross/Tools, a vendored set of submodules, DXIL DLLs | Light: glslang, spirv-tools, spirv-cross from the Vulkan SDK | none |
| Runtime in the game | none | none | none |
| Risk | Pinned to an unreleased commit; DXC version churn | No DXIL, so Windows without a Vulkan driver is out | Cannot change shaders without the original tool |
| Fit with "write once" | Yes | Partly | No |

**Recommendation: A, with B's habit of committing the generated outputs.**
- Write shaders once in HLSL (`shaders\*.hlsl`). Run the shadercross CLI from `tools\shadercross\`
  to generate SPIR-V, DXIL and MSL. Commit the outputs in `shaders\generated\`. The game build
  never runs a shader tool.
- Reason for DXIL: the i7-4790K / Windows 10 machine the user tests on (their notes say "Win10,
  i7-4790K") probably has an Intel HD 4600 or an older GPU. GT3 documents that Intel HD 2000-4000
  and similar parts have no Vulkan driver for Windows, and it falls back to OpenGL ES. Our
  equivalent of that path is D3D12 with DXIL. This is a hypothesis to verify on that machine (open
  question 1).
- Fallback if DXC is too heavy at milestone 1: option B for SPIR-V and MSL only, with DXIL added
  later. The shader source changes little, since GT3 shows the binding rules are the same.

**Decision: shaders (2026-12-03, milestone 0 build).** SDL_shadercross is deferred. Its CLI
pins an unreleased commit and needs a DXC build with DXIL and SPIR-V tooling. For milestone 0 we
write HLSL in `native\shaders\*.hlsl`, compile it offline with the Windows SDK `dxc` (10.0.26100.0)
through `native\tools\compile_shaders.ps1`, and commit the DXIL as byte arrays in
`native\src\render\shaders_gen\`. The game build never runs a shader tool. The SDK's `dxc` has no
SPIR-V codegen (`dxc -spirv` fails with "SPIR-V CodeGen not available"), and no Vulkan SDK or glslang
is installed, so only DXIL is built. The device requests `SDL_PROP_GPU_DEVICE_CREATE_SHADERS_DXIL`
and runs on Direct3D 12 on the dev machine. A SPIR-V blob (for Vulkan) and SDL_shadercross are
the next step, once a Vulkan-capable compiler is available.

### 4.3 How to fetch and pin

```cmake
# Game build (native\cmake\Dependencies.cmake): SDL3 only.
FetchContent_Declare(SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG release-3.4.12
  GIT_SHALLOW TRUE)

# Tools build (tools\shadercross, a separate CMake project or an option that is OFF by default):
FetchContent_Declare(SDL_shadercross
  GIT_REPOSITORY https://github.com/libsdl-org/SDL_shadercross.git
  GIT_TAG 44d743a8035bb1fb888ffd86c3b1ec30d4ddb2a6   # pinned commit: no release tags exist
  GIT_SUBMODULES_RECURSE TRUE)                         # if its external/ deps are submodules
set(SDLSHADERCROSS_VENDORED ON CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_CLI ON CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_SHARED OFF CACHE BOOL "" FORCE)
set(SDLSHADERCROSS_DXC ON CACHE BOOL "" FORCE)
```

- Keep the tools build separate from the game target so that `cmake --build` for the game does not
  build LLVM. A top-level option `NATIVE_BUILD_SHADER_TOOLS` (default OFF) includes the subdirectory.
- Check whether `external/` is a set of git submodules at the pinned commit. `FetchContent` does not
  fetch submodules unless `GIT_SUBMODULES_RECURSE` is set, and the vendored build may need them
  (open question 2).
- Generator: `Visual Studio 18 2026`, x64, from the brief.

---

## 5. Frame loop and pacing plan

- **Entry:** `SDL_MAIN_USE_CALLBACKS`, the GT3 pattern (`src/app/main.cpp`).
- **Per frame** (inside `SDL_AppIterate`):
  1. Pump events (`SDL_AppEvent` queues input; no game logic runs inside it).
  2. Advance the fixed logic clock: an accumulator adds the frame's real time and runs whole
     steps of 1/60 s (GT3: `docs/dev/DIFF_HARNESS.md`; `frame_clock.h`). In capture mode
     (`--capture N`) the accumulator is replaced by exactly one step per frame.
  3. Run the active scene's `update(step)`.
  4. Acquire the swapchain texture and draw the scene's list (`scenes` -> `render`).
  5. Submit. Present with vsync on by default (see below).
- **Vsync and present mode.** GT3 gets vsync from its 2D renderer (`SDL_SetRenderVSync`). We own the
  swapchain, so we call `SDL_SetGPUSwapchainParameters` ourselves: `SDL_GPU_PRESENTMODE_VSYNC` by
  default, `SDL_GPU_PRESENTMODE_IMMEDIATE` when the user turns vsync off, `..._MAILBOX` where
  supported. Confirm the names against the SDL 3.4 headers.
- **60 fps cap.** Use `SDL_HINT_MAIN_CALLBACK_RATE` as GT3 does. Default 60, or the refresh rate
  divided by an integer when it is higher, so a 120 Hz screen runs at 60.
- **Device loss.** GT3 closes the game with a message (`App::iterate`, RENDERING.md "Fallback").
  We do the same in milestone 1 and make it recoverable later.
- **Capture mode.** `--capture <frame>` writes the presented frame to a PNG (or raw RGBA) at a fixed
  frame index, without a window size dependency (the offscreen target is the oracle's size). Used
  by section 7.

---

## 6. Scene state machine plan

GT3's screens are a stack owned by `App` (`src/app/app.cpp`, `screens_`, `Screen::on_event`,
`Screen::render`). We take the idea, but use a simpler single-active-scene machine with explicit
transitions, since the early flow is linear.

```
Boot
 -> CopyrightLogos   (disc art: the copyright and publisher screens, milestone 1)
 -> OpeningMovie     (MOV\MV?, PSS, milestone 2; skippable with a button, as on the disc)
 -> Title            (milestone 3)
 -> MainMenu, ...    (later; the scenes the oracle shows)
```

Interface (proposal):

```cpp
struct Scene {
    virtual ~Scene() = default;
    virtual void enter(SceneContext&) {}
    virtual void update(SceneContext&, float dt_seconds) = 0;  // fixed step
    virtual void draw(render::Frame&) = 0;                    // builds a list, no GPU calls
    virtual void exit(SceneContext&) {}
    virtual std::optional<SceneId> next() const { return std::nullopt; }
};
```

- `SceneManager` owns one active scene and one pending scene. `next()` is polled after `update`, and
  a transition runs `exit` on the old scene, `enter` on the new one, and a fade overlay if the
  design asks for one.
- Movie playback runs on a worker thread (as GT3's `MoviePlayer` does) and hands frames to the
  scene through a lock-free queue of decoded RGBA textures. The scene never waits on the decoder.
- Audio is owned by the platform layer, not by scenes.
- Which boot screens exist, in which order, and how long each stays, is not known yet. It has to be
  taken from the disc (the program or the movie table) and checked against the oracle. See open
  question 5.

---

## 7. Verification plan (PSNR)

- **Metric:** PSNR over RGB, `10 log10(255^2 / MSE)`, the formula of `gt3tool video-psnr`
  (`tools/gt3tool/cmd_video.cpp`, line ~217). Identical frames give 99 dB.
- **Acceptance:** PSNR >= 35 dB per scene, measured on the frames the oracle dumped with
  `PS2X_FRAME_DUMP_DIR` and `PS2X_GS_BACKEND=gl`.
- **Matching:** the scene and frame index are the same on both sides. Our fixed-step clock
  (section 5) gives frame N = N/60 s. The oracle must be captured with the same frame index. How
  to get the same index on the oracle side is open question 6.
- **Sizes:** compare at the oracle's size (640x448 for NTSC game area, per
  `docs/formats/pss.md` "Regional releases"; the screen in our own dumps may differ). Scale our
  output to the oracle's size with a stated filter before comparing, and record the filter in the
  test output.
- **Output:** one line per scene: frame index, PSNR, max sample difference, number of pixels
  differing by more than 16. The same shape as GT3's `video-psnr` table.
- **Not byte-exact.** Differences in texture filtering or blending between SDL_GPU and the GS
  emulation will sit below 35 dB only if something is wrong. A per-scene report lets us see which.

---

## 8. Reuse list (MIT, GT3-revisited)

Attribution rule (from the brief): every adapted file carries a comment at its top, and every commit
that brings such code in names it in the commit message. The format:

```
// Adapted from GT3-revisited (MIT, (c) 2026 Matthew Pulsipher and the GT3 Revisited contributors),
// <path in their repo> at b17ea203e025dfcad5731b88276ae4d711e29026.
```

Commit message line: `Adapted from GT3-revisited (MIT, (c) 2026 Matthew Pulsipher and the GT3 Revisited
contributors), <path>`. Keep the MIT notice text in `THIRD-PARTY-NOTICES.md` in our repo with the
copyright line above. Also check the MIT text in GT3's `LICENSE` is included when we copy whole files.

| Priority | GT3 file(s) | Lines (approx.) | What it does | What we do with it |
|---|---|---|---|---|
| High | `src/base/file.h`, `src/base/file.cpp` | 75 + 196 | `File` over `SDL_IOStream`, `read_at` under a mutex, host file helpers | Adapt: our `platform` file layer and the `vfs` disc source |
| High | `src/base/reader.h`, `src/base/reader.cpp` | 16 + 12 | `Reader` interface: `size`, `path`, `read_at` | Copy the interface idea |
| High | `src/disc/iso9660.h`, `src/disc/iso9660.cpp` | 53 + 100 | Read-only ISO9660: list, find (case-insensitive, `;1` stripped), read, offset | Adapt: `vfs/disc_source` (KAIDO ISO) |
| High | `src/disc/disc.cpp`, function `Disc::open` (line ~66) | 200 (whole file) | Opens an image by content, reads SYSTEM.CNF for serial, version, mode | Adapt the open and serial parts only |
| High | `tools/gt3tool/cmd_video.cpp`, `cmd_video_psnr` (line ~178) | part of a larger file | PSNR per frame against a reference, summary table | Adapt: `tools/psnr` |
| High | `src/app/main.cpp` | 46 | `SDL_MAIN_USE_CALLBACKS` entry, shutdown order | Adapt almost verbatim |
| High | `src/app/app.cpp`, `App::apply_frame_limit` (line ~575) | ~25 | Frame cap through `SDL_HINT_MAIN_CALLBACK_RATE`, refresh divided by an integer | Adapt |
| High | `src/base/frame_clock.h`, `src/base/frame_clock.cpp` | 25 + 29 | Wall clock or fixed steps for deterministic captures | Adapt: `platform/frame_clock` |
| Medium | `src/render/gpu_context.cpp`, `open_sdl_gpu` (lines ~50-100), `create_shader` (line ~257) | selected parts of 1013 | Device properties, feature opt-outs, retry on anisotropy, shader format choice | Adapt the logic, not the file (it is tied to GT3's pipelines) |
| Medium | `src/render/screen_batch.h`, `src/render/screen_batch.cpp` | 67 + 97 | One texture object for two renderers; screen-space triangles | Pattern for our texture class |
| Medium | `src/base/config.cpp` (INI) | 112 | INI parser for `config.ini` | Adapt if we want a plain INI; otherwise skip |
| Medium | `src/base/log.cpp` | 32 | Logging with levels | Adapt |
| Medium | `cmake/Dependencies.cmake`, SDL and zlib blocks | ~70 of 150 | FetchContent for SDL3 with a single tag variable, system package first | Adapt for our SDL3 block |
| Medium | `cmake/ApplyPatches.cmake` | small | Applies patches during FetchContent | Only if we need an SDL patch |
| Low | `src/disc/chd_image.*` (libchdr) | 209 + 74 | CHD reading via libchdr (BSD-3) | Later, only if users have CHD images |
| Reference only | `src/video/*` (~2,557 lines), `src/formats/pss.*`, `src/formats/ads.*` | large | Own MPEG-2 decoder, PSS demux, PS-ADPCM audio | Do not copy the decoder: FFmpeg is our decoder (section 4). Read `pss.*` only as a reference for the demux quirks, e.g. the field-split frames in `docs/formats/pss.md` lines ~60-72 |
| Reference only | `src/render/shaders/*`, `compile_shaders.py` | small | GLSL shaders and the offline compile script | Read for the binding rules; our shaders are HLSL |
| Reference only | `docs/dev/RENDERING.md`, `docs/dev/MOVIES.md` | doc | Measured numbers and decisions | Cite, do not copy |

Not reusable as they are: `src/render/gpu_gles.*` (OpenGL ES backend, no need), `src/sim/*`,
`src/race/*`, `src/menu/*`, `src/game/*` (their game logic and file formats are GT3's).

---

## 9. Open questions

1. **Windows GPU backend.** Which GPU does the i7-4790K test machine have (iGPU or discrete)? Does
   it expose a Vulkan driver? If not, DXIL (D3D12) is required on that machine, and the shader
   pipeline in 4.2 must produce DXIL at milestone 1. Check with `vulkaninfo` or the Device Manager.
2. **SDL_shadercross build.** Does the pinned commit need git submodules for `external/`
   (SPIRV-Cross, SPIRV-Tools, SPIRV-Headers)? Is the DXC version it expects available? Do we
   build it with `SDLSHADERCROSS_VENDORED=ON` or use a Vulkan SDK install? Decide before writing
   any shader.
3. **Shader language.** Is the HLSL + shadercross path worth it for two milestone-1 shaders
   (a textured quad and a fade)? The fallback in 4.2 (GLSL + glslang) would be faster to start.
   Recommend starting with A and re-evaluating after milestone 1.
4. **FFmpeg.** Answered in part: the recomp fetches the LGPL shared prebuilt `n7.1-241205`
   (`PS2Recomp/ps2xRuntime/CMakeLists.txt`), not GPL. The native build does not link it yet. GT3
   avoided FFmpeg for licence and build reasons (`docs/dev/MOVIES.md`). Our licence position
   (LGPL dynamic link, shipped DLLs, notices) must be written down before we ship. Also confirm that FFmpeg's MPEG-PS demuxer and `mpeg2video` decoder handle
   KAIDO's PSS files, including the field-split frames that GT3 documents for its own discs
   (`docs/formats/pss.md` lines ~60-72). GT3 notes FFmpeg decodes these files with identical frame
   counts (39,307 frames across 51 files), which is a useful sign for our case.
5. **Boot sequence.** Answered for screens B-F (FORMATS.md 5, 4a) and for the opening movie file
   (`MOV\MV0\00_OP.PSS`, FORMATS.md 8). Open: how the game chooses the movie, and whether the
   opening can be skipped (FORMATS.md 8.7).
6. **Oracle frame index.** How do we obtain the oracle frame for a given scene frame index: does
   PS2X's dump carry a frame counter, or do we need a timing reference? Also the dump's resolution
   and whether it is the GS output before any scaling.
7. **Texture formats.** Does KAIDO use PS2 GS swizzled textures (PSMT4, PSMT8) that need a GS-memory
   model to decode, as GT3's `formats/` does for `Tex1` (`docs/ARCHITECTURE.md`, "Principles")? That
   decides whether we need an equivalent of `GsMemory` in the native code.
8. **Saves and config location.** Where do user config and saves live on Windows: `%APPDATA%`, or
   next to the executable? GT3 uses a user-data directory (`platform/user_files.*`); we need to pick.
9. **Licence of KAIDO assets.** The `game\` folder and the disc are the user's; confirm our repo
   never includes any of them, including test fixtures (the tests should use generated data only,
   as GT3's test policy does, `docs/dev/DIFF_HARNESS.md` "Running").

---

## 10. Implemented: boot scene (milestone 1)

- `src/formats/toc.*`: BUILD.TOC index and entry reader (64-bit offsets, through the VFS).
- `src/formats/nrv2e.*`: NRV2E decoder, a port of `tools/kaido_extract.py`.
- `src/formats/tim2.*`: TIM2 to RGBA8 (PSMT8, PSMT4, PSMCT32 image; CT32/CT16 CLUT, CSM1 for 256 colours).
- `src/scenes/boot_timeline.*`: the single screen table (frame ranges, TOC pictures, fade windows) and
  `boot_modulate()` (per-field GS MODULATE factors, FORMATS.md 4a). Screen B-F only. Screen A (the
  memory-card screen, FORMATS.md 4b) is not a copyright screen; it has no entry and draws black.
- `src/scenes/boot_scene.*`: decodes the pictures once; each tick draws the active screen as two
  320x448 sprites at x=0 and x=320. The MODULATE is applied per row parity in `shaders/sprite_ps.hlsl`
  (even and odd rows get different factors). The default scene; `--scene test` selects the checkerboard.
- Checks: `--dump-entry N --out F` and `--dump-tim2 N --out F` (hidden) match `kaido_extract.py` byte for
  byte on 27 entries. `tools/compare_native.py` compares a `--fixed-step` capture with the oracle frames.

---

## 11. Implemented status (2026-12-03)

Legend as in FORMATS.md: **[fact]** measured or read from code; **[proposal]** not built yet;
**[guess]** inferred. Section 3 above is the original layout proposal. This section gives the tree as built.

### 11.1 What exists in `native\`

| Path | Role |
|---|---|
| `src/main.cpp` | SDL3 callbacks (`SDL_MAIN_USE_CALLBACKS`), window, frame loop, scene owner, hidden `--dump-entry` / `--dump-tim2` |
| `src/platform/options.*` | command line: `--game`, `--frames`, `--capture-dir`, `--fixed-step`, `--stats`, `--driver`, `--scene boot\|test` |
| `src/platform/frame_clock.h`, `log.h` | fixed-step clock; logging |
| `src/vfs/file_source.h` | `IFileSource`: `exists`, `size`, `read(path, offset, dst, len)`, case-insensitive paths |
| `src/vfs/folder_source.*`, `iso_source.*`, `game_source.*` | folder and ISO9660 image back ends; `open_game_source()` picks one; `find_default_game_folder()` looks for `game\BUILD.TOC` |
| `src/formats/toc.*` | BUILD.TOC index and entry reader (FORMATS.md 2) |
| `src/formats/nrv2e.*` | NRV2E decoder (FORMATS.md 3) |
| `src/formats/tim2.*` | TIM2 to RGBA8: PSMT8, PSMT4, PSMCT32; CT32 CLUT; CSM1 (FORMATS.md 4) |
| `src/render/renderer.*`, `sprite_batch.h` | SDL_GPU device, 640x448 RGBA8 offscreen target, sprite pipeline; `shaders_gen/sprite_{vs,ps}_dxil.h` (DXIL only) |
| `src/scenes/scene.h` | `Scene`: `load`, `tick` (60 Hz), `draw(SpriteBatch&)`, `finished` flag |
| `src/scenes/boot_timeline.*`, `boot_scene.*` | screens B-F with the per-field fade (FORMATS.md 4a, 5); the default scene |
| `src/scenes/test_scene.*` | checkerboard (`--scene test`) |
| `shaders/sprite_{vs,ps}.hlsl` | HLSL source; compiled by `tools/compile_shaders.ps1` with the Windows SDK `dxc` (DESIGN 4.2) |
| `tools/kaido_extract.py` | reference decoder (TOC, NRV2E, TIM2) that the C++ decoders match byte for byte |
| `tools/compose_boot.py` | model of the boot screens; PSNR against the oracle, per screen and per frame |
| `tools/compare_native.py` | per-frame PSNR of a native `--fixed-step` capture against the oracle dumps |

Not built: the movie, the memory-card screen (A), title and menus, input, audio, SPIR-V shaders,
SDL_shadercross. The `--scene boot` path needs the game data (`--game <folder>` or `game\` near the
working directory).

### 11.2 Build, run, compare **[fact]**

```
cmake -S native -B build/native -G "Visual Studio 18 2026" -A x64     (configure; generator from DESIGN 4.3, exact flags [guess])
cmake --build build/native --config Release
build/native/Release/kaido_native.exe --game game                    (live; 60 fps cap, window title names the path)
build/native/Release/kaido_native.exe --game game --fixed-step --frames 992 --capture-dir <out_dir>
python -I native/tools/compare_native.py --native <out_dir> --oracle build/native_ref/frames_boot --from 0 --to 991
python -I native/tools/compose_boot.py --game game --frames build/native_ref/frames_boot --table --all
```

Optional: `--stats` prints fps and tick rate once per second; `--driver direct3d12` pins the GPU driver.

Interlaced oracle scenes (game-mode select): `compare_native.py --deinterlace-aware` (opt-in; defaults unchanged) is the
acceptance metric. Oracle frame F rows of parity F & 1 are field A (native frame F), the other rows field B (native frame
F - 1); each oracle field row r (either parity) is compared with native row 2r, because both fields hold the same
half-height image (a fixed rule, not a per-frame best score, independent of the parity), x = 639 dropped. It prints
combined PSNR (squared error over both fields / pixel count), per-field PSNR and the plain full-frame PSNR.
`--field-aware` (oracle rows of parity p vs the same-parity native rows) remains for movie content (the select
screen's fade-out window). The native port stays progressive AND stable (no frame-parity dependent geometry); only the
evaluation is interlace aware.
Timing rule and window results: `docs/scenes/mode_select.md` sections 17-18.

**Text-exclusion rule (text-heavy screens, from 2026-12-04) [fact: rule; numbers measured on the Python references].**
Small text is where a progressive native frame cannot follow the oracle's two half-height fields (glyph edges differ per
field, see home.md 9.3), so for screens dominated by text the acceptance is: PSNR >= 35 dB (deinterlace-aware, x = 639
dropped, as above) on all pixels OUTSIDE the text rectangles; the text rectangles are not dB-checked but must pass a
visual check (side-by-side crops of oracle and native, enlarged 3x).
- Rectangle source: the scene's OWN draw list, never an oracle pixel. A draw is text by its source, not by its pixels:
  glyph-font cell draws (fonts 19067 / 19068 / 19069 / 19072: item labels, nickname, FAN, CP number, car panel rows, unit
  labels, help line, sub menu rows) and, on HOME, the 19301 header digit pictures (days / month / week) and the weekday
  picture. Icons, panels, art, the NIGHT/DAY word picture, the banner, bitmaps with baked-in text (help bar buttons, logo)
  are NOT text and stay scored.
- Rectangle = screen-space bounding box of the draw (progressive geometry: x - 0.5, y - 1 for field-stage items), grown
  by ONE constant margin `TEXT_MARGIN_X = 2` columns and `TEXT_MARGIN_Y = 2` rows on every side (compose_modesel.py;
  covers the point-sampling of the field rows at glyph edges). A glyph cell is its whole texture cell (e.g. 32 x 16), so
  rects are generous. Oracle frame F uses the union of the rects of both candidates it is woven from (V = F + 10 and F + 9).
- Scoring: the mask is on ORACLE full-frame pixels, applied to both fields alike (an oracle row inside a rect is dropped
  from the field it belongs to); combined PSNR = sum of squared errors over the kept pixels / kept sample count.
- Tools: `compare_native.py --deinterlace-aware --exclude-rects FILE` (JSON `{frame: [[x0, y0, x1, y1], ...]}` with oracle
  frame keys and half-open pixel rects, or one list for every frame; prints the excluded fraction per frame);
  `compose_home.py` / `compose_submenu.py --text-mask` score the Python reference the same way and `--write-rects FILE`
  writes the rects the native comparison must use (identical by construction). Python reference with mask:
  home.md 9.3 and conquest_submenu.md section 5.

### 11.3 Measured **[fill in: parent measurement]**

- Live run, boot scene (2026-12-03, dev PC: Ryzen 7 9800X3D 8C/16T, Radeon RX 9070 XT, D3D12):
  native 60.06 / 59.80 fps, CPU about 7% of one core (0.4-0.5% of the machine), GPU about 0.5%.
  Same window in the recomp (`remote_run.ps1 -Scene copyright -Local`, PS2X_GS_BACKEND=gl):
  57.7 fps, CPU about 40% of one core (2.5% of the machine), GPU about 4.8%.
  CPU = process user+kernel time / wall time from start to exit (includes startup).
  Haswell PC (i7-4790K, GTX 1050 Ti): not measured yet; run `remote_run.ps1 -Scene copyright -Native`
  once `run_watch.bat` (watcher version 2) is running there.
- Copyright milestone result: see FORMATS.md 7a (B-F all frames >= 37.2 dB; native output is
  pixel-identical to `compose_boot.py`).

---

### 11.4 Attract cycle and field copy (2026-12-03)

- The movie pass is the exact GS field copy (`title.md` section 4), not a fitted kernel: integer taps in
  `shaders/movie_ps.hlsl`, one picture per output row parity. Bit-exact against the oracle for 00_OP and the restart.
- `MovieScene` plays the attract cycle (00_OP, black, 01_TITLE, black, period 8592 from frame 960); the title is a
  second PSS clip with its own audio track on one device timeline. Details and measurements: `scenes/title.md` section 8,
  `scenes/opening_movie.md` (update). The cycle is an assumption beyond frame 10099 (not verified).

## 12. Next: opening movie (plan)

Input facts: FORMATS.md section 8 (container, audio, video, timing). Everything below is a
**[proposal]** unless marked otherwise. The movie is `game\MOV\MV0\00_OP.PSS`, 129,712,132 bytes,
about 108 s of 640x448 video at 29.97 fps and 109 s of 48 kHz stereo audio.

### 12.1 Decoder choice: FFmpeg `mpeg2video` or our own decoder **[proposal: FFmpeg]**

| | A. FFmpeg libavcodec (`mpeg2video`), our own PSS demux | B. Own MPEG-2 decoder (GT3-style, about 2,500 lines in `src/video/`) |
|---|---|---|
| Same decoder as the oracle | Yes. The recomp decodes the movie with FFmpeg too, so a mismatch points at our pipeline, not at the decoder | No. GT3 checked its own decoder against FFmpeg (PSNR above 77 dB, `docs/dev/MOVIES.md`); we would need the same check |
| Licence | LGPL shared build (same build the recomp fetches). Ship the DLLs and the LGPL notice, dynamic link only | None beyond our own code |
| Build | Prebuilt zip (the recomp's ExternalProject pattern); no source build | No dependency |
| Work | Glue only: send raw ES packets, receive `AVFrame` (yuv420p) | Full decoder plus its tests; bit accuracy is the risk |
| Demux | Ours in both cases. `ffprobe` does not expose the BD audio of `00_OP`, so libavformat's PS demuxer is not used | Ours (GT3 has `pss.*` as a reference) |

**Recommendation: A.** Link `avcodec` and `avutil` only. Do not use `libavformat` (it misses the BD
audio) or `swscale` (YUV to RGB is done on the GPU, section 12.3). Keep B as the fallback if the LGPL
packaging is refused. [fact: the recomp's FFmpeg build is LGPL shared, `PS2Recomp/ps2xRuntime/CMakeLists.txt`.]

### 12.2 PSS demux: `src/formats/pss.*` **[proposal, with facts from FORMATS.md 8.2-8.3]**

- Read through `IFileSource::read` in chunks of about 64 KiB. Never load the 130 MB file whole.
- Walk the packs (14-byte header; stuffing in the last byte); skip the system header.
- `E0`: video PES payload goes to the decoder. `BD`: audio PES; strip the 4-byte sub-header `FF A0 00 00`
  from every packet (checked: the 4 bytes per packet give exactly 20,928,552 bytes of `.ads`).
- PTS: 33 bits, 90 kHz, from the PES header when the PTS flag is set. Every audio packet carries one;
  video has one per picture start only (3,238 of 26,524 packets).
- Output two queues: video packets (PTS, bytes) and audio bytes (the `.ads` stream, PTS per packet).
- Parse the `SShd` header and reject anything but codec 1, 2 channels, 512-byte interleave, 48 kHz for
  now (other codecs would need the PS-ADPCM decoder; not needed for `00_OP`).

### 12.3 Video: decode, upload, YUV to RGB on the GPU **[proposal]**

- `avcodec_send_packet` with the raw ES; `avcodec_receive_frame` gives yuv420p 640x448. Keep the
  frame as is: it already holds both 224-row fields (FORMATS.md 8.4).
- Upload per picture: Y as 640x448 R8, Cb and Cr as 320x224 R8, through an SDL_GPU transfer buffer and a
  copy pass. Use a ring of 2-3 transfer buffers so the upload does not stall. About 430 KB per picture, at 29.97 pictures a second.
- New shader `shaders/yuv_ps.hlsl` (three `Texture2D<float>`), BT.601 limited range **[guess: the
  sequence header carries no colour description; verify against FFmpeg's RGB output]**. Compile with
  `tools/compile_shaders.ps1` (DXIL only, as the sprite shader).
- The renderer target is already 640x448, so the picture is a full-target quad at 1:1, no scaling.
- The `Scene` interface draws only `SpriteBatch` sprites. A movie needs its own draw call with
  three textures: extend the render interface (`render/renderer.*`), do not force YUV through `SpriteBatch`.

### 12.4 Audio: SDL3 audio stream **[proposal]**

- `SDL_OpenAudioDeviceStream` with `{ SDL_AUDIO_S16, 2 channels, 48000 Hz }` on the default playback
  device. The worker thread pushes converted frames with `SDL_PutAudioStreamData`, keeping about 0.5 s queued.
- Conversion: each 1,024-byte block is `[512 bytes L][512 bytes R]`. Read 128 frames per channel per
  block as int16 little-endian; interleave L/R for the device.
- Master clock (live): played samples = samples written minus `SDL_GetAudioStreamQueued`, in 48 kHz units.
  In `--fixed-step` captures there is no audio device; use the tick clock.

### 12.5 A/V sync and presentation **[proposal; cadence guess from FORMATS.md 8.5]**

- Both streams start at PTS 0.042 s. Movie time `t = (tick - 992) / 60` s when the master is the
  tick clock, or the played-audio time when live. Show the newest picture with PTS <= first PTS + t.
- Pictures are 3,003 ticks of 90 kHz apart (29.97 fps), which is 2.002 vsyncs at 60 Hz. The picture
  changes every 2 vsyncs, with one 3-vsync gap about every 500 pictures. **[guess: confirm on oracle frames 992-1010.]**
- If the decoder falls behind, skip forward to the picture for time `t` (no catch-up at speed).
- The movie does not own the 60 Hz clock: it reads the tick. Logic and draw stay on the main thread.

### 12.6 Threads and buffers **[proposal, after GT3 `docs/ARCHITECTURE.md` "Threading"]**

- Worker thread: read chunk, demux, decode, and queue. Bounded picture queue of about 8 decoded
  pictures (the recomp allows 32 ahead; a smaller queue is enough at 30 fps). Audio pushed from the same worker.
- Main thread: at each tick pick the picture for the current time, upload it once (only when it changes),
  and draw it.

### 12.7 Comparing with the oracle **[proposal, with facts from FORMATS.md 7a and 8.5]**

- The oracle dumps already cover the movie: `build/native_ref/frames_boot/frame_00000.ppm` to
  `frame_05999.ppm` (640x448 PPM, one per vsync). Frames 992-5999 are movie frames (about 83 s of 108 s).
- Frame index = vsync tick. The native `--fixed-step --frames N` run gives frame N = tick N, so compare
  native frame N with oracle frame N, as for the boot scenes (offset 0).
- Add a movie phase to `compare_native.py` (the TIMELINE table is for screens A-F only): label
  frames 992 on as `movie`, and report PSNR per frame against the 35 dB bar (DESIGN section 7).
- First checks: frame 992 should be black, and the picture changes must fall where the cadence of
  12.5 says. Then decode the first movie pictures with ffmpeg (the same decoder) and compare
  with the native YUV-to-RGB output. The expected PSNR is near 99 dB, and any gap is the colour matrix or range.

### 12.8 Scene transition: BootScene to MovieScene **[proposal, facts from `boot_scene.cpp:59`]**

- Current code: `BootScene::tick()` sets `finished = true` when `current_frame() >= 992`. `main.cpp` does not
  read `finished` yet, so the boot scene keeps running.
- Proposal: a scene owner in `main.cpp` that replaces the scene when `finished` is set. Boot
  `finished` -> `MovieScene("MOV/MV0/00_OP.PSS")`. The movie's tick 0 is boot frame 992.
- The movie file is fixed to `00_OP` for now. How the game chooses it is **[open]** (FORMATS.md 8.7).
- `MovieScene` ends when its picture list ends (about 108 s) or when the game would move on. The state
  after the movie is **[open]**: hold the last frame until it is known.
- Skipping: do not add input skip until the game's own behaviour is traced (FORMATS.md 8.7 item 2).

### 12.9 Done criteria for the movie milestone **[proposal]**

1. `kaido_native --game game --fixed-step --frames 1100 --capture-dir <dir>` writes frames 992-1099.
2. `compare_native.py` reports PSNR >= 35 dB on every movie frame, with the per-frame list in a CSV.
3. Live: audio in sync with the picture (checked by eye at the start: picture 0 at the first audio sample).
4. Write the sync result in FORMATS.md section 8 and the decoder choice in section 4 above.

---

## 13. Implemented: LOAD SYSTEM DATA screen (boot screen A, frames 52-168)

- `src/ui/ui_resource.*` ports `kaido_ui.py` (UI container, font, messages) and `picture_tex()`; `src/ui/gs_memory.*`
  and `src/ui/gs_tables.h` give the GS block/column addressing (tables copied from the runtime headers
  `ps2_gs_psmt4/psmt8/psmct32.h`, as `compose_load.py` does) used to un-swizzle the swizzled pictures.
- `src/ui/gs_draw.*` converts the draw records of `compose_load.py` to GPU triangles (triangle and sprite rules of
  the Python model, see the comment in the header). `src/scenes/load_scene.*` ports `kaido_ui_scene.py` and the
  per-vsync lists of `compose_load2.py`.
- Renderer: `render(batch, gs, ...)` runs the GS ops first (targets: fb0 640x448 and two 640x224 fields, persistent
  across vsyncs), then the sprite pass with LOAD. Blend states: ALPHA_BLEND, ALPHA_HALF, ALPHA_ADD (GLOW40 taps).
  The output frame is composed from the two fields by row parity (even rows from FBP 210, odd from FBP 140).
- Deviations from the Python model: float blending instead of the GS integer blend. The pixel shader offsets the
  colour by -0.5 / As for partly transparent sources so that the rounding matches the GS floor; the remaining
  differences are +-1 LSB. Texture sampling is the GPU bilinear filter (same weights to 1/256). The last field row
  samples fb0 row 448 as clamp-to-edge, where the GS reads VRAM.
- Verified: D3D12 and Vulkan captures are identical (992 frames). LOAD frames 52-168 against the oracle: min 47.75 dB,
  mean 50.2 dB (Python model: 51.9 / 57.8). Native against the Python frames: min 48.3, mean 50.6 dB.
  B-F and black frames unchanged (static 99 dB, fades as before).
- Hidden check: `kaido_native.exe --ui-check --out <file>` prints counts and per-picture/CLUT FNV-1a hashes of the
  five UI packages; identical to `kaido_ui.py` + `kaido_ui_scene.picture_tex` except one picture (TOC 19654 #7,
  168x40, img_size larger than w/2*h) that the Python reader cannot reshape and that no scene draws.

## 14. Implemented: opening movie (MovieScene)

- `native/src/formats/pss.*` (PSS demux), `formats/mpeg2_decoder.*` (pinned LGPL FFmpeg: avcodec, avutil,
  swscale; `native/CMakeLists.txt` copies the DLLs next to the exe and fails with a fetch hint if the FFmpeg
  folder is missing), `scenes/movie_scene.*` and `scenes/main_scene.*` (boot, then the movie from frame 960),
  `platform/audio_out.*` (SDL3 audio stream, `--audio-dump`, `--audio`, `--no-audio`), `shaders/movie_ps.hlsl`
  (row weave and 4x4 kernel). Colour conversion is swscale on the CPU (the GPU YUV path was not done).
- Verified against the oracle in `opening_movie.md` section 11: movie min 36.59 / mean 45.86 dB (the Python
  reference's numbers), boot unchanged, Vulkan identical to D3D12, audio sample-exact for 10 s.

## 15. Implemented: FPS overlay (`--show-fps`, F3)

- `--show-fps` (default off) or F3 at run time draws two lines at the top-left of the window: the average fps and
  frame interval over 0.5 s windows (`platform/fps_counter.h`), and the API name. The text uses the sprite pipeline
  in the swapchain pass after the letterbox, with an integer scale of round(height / 360) and the public-domain
  font8x8 glyphs in `render/debug_font8x8.h`. It is never drawn into the 640x448 target, so captures are unchanged.

## 16. Implemented: pad input (`input/`, `--input-script`, `--input-log`)

No scene reacts to input yet. This section provides a per-tick PS2 pad state that scenes can read.

### 16.1 Pad state and where scenes read it

- `input/pad_state.h`: `pad::k*` constants use the PS2 pad status bit layout (bit set = pressed), the same bit
  positions as the oracle (`ps2_pad_script.cpp`, `ps2_pad.cpp`). `PadFrame` holds `tick`, `pressed` (held in this
  tick) and `triggered` (pressed in this tick and not in the previous one). `PadTracker::advance()` computes
  `triggered`.
- Scenes read the pad through `Scene::pad()` (returns `const PadFrame&`). `main.cpp` calls `Scene::set_pad()`
  before every `Scene::tick()`. `Scene` had no context object before, so the accessor lives in the base class
  (`scenes/scene.h`) and no scene subclass changed.
- Tick numbering: the first logic tick is 0. `PadFrame::tick` is the same number used for script time.

### 16.2 Sources

- Without `--input-script`: live keyboard and gamepad, sampled once per logic tick (`input/live_input.*`).
- With `--input-script`: the script is the only source. Live keyboard and gamepad are not sampled, so the run is
  deterministic.
- Gamepad hotplug: SDL_EVENT_GAMEPAD_ADDED opens a pad when none is active, SDL_EVENT_GAMEPAD_REMOVED of the
  active pad closes it and opens another connected pad if one exists. Only one pad is used at a time (the first).
  The gamepad subsystem is not initialised in scripted runs.

### 16.3 Keyboard and gamepad mapping (live input)

Keyboard keys are read by scancode, so they keep their position on any layout. Several sources set the same
bit, so they are ORed.

| PS2 button | Keyboard | Gamepad (SDL_Gamepad name) |
|---|---|---|
| Up / Down / Left / Right | Arrow keys | D-pad; left stick past 0.5 deflection |
| Cross | Z | South (bottom face, A on Xbox layout) |
| Circle | X | East (right face, B) |
| Square | A | West (left face, X) |
| Triangle | S | North (top face, Y) |
| Start | Enter | START |
| Select | Backspace | BACK |
| L1 | Q | LEFT_SHOULDER |
| R1 | W | RIGHT_SHOULDER |
| L2 | 1 | LEFT_TRIGGER past 50% (axis > 16384 of 32767) |
| R2 | 2 | RIGHT_TRIGGER past 50% |

L3 and R3 (stick clicks) are not mapped; the oracle maps them but no scene needs them yet.

Vibration: `Scene::vibration()` gives the strength of the large motor after each tick and `LiveInput::set_vibration` sends it to the
gamepad (rules of the game: scenes/race_driving_stage2.md section 11). It is off in `--fixed-step` and `--input-script` runs, and while
the window has no focus. Each command lasts 500 ms and is repeated while the value stays, so the motor stops by itself when the calls stop while the main loop still pumps events.

### 16.4 `--input-script` syntax and timing (same as the oracle)

Syntax is the oracle's `PS2X_INPUT_SCRIPT` with `PS2X_INPUT_SCRIPT_VSYNC=1`:

```
<startSec>:<button>:<holdMs>[:<repeatEverySec>[:<count>]]     entries separated by ','
buttons: start cross circle square triangle up down left right select l1 r1 l2 r2
native only: lx=<0..255> (left stick, 0 left, 127 centre, 255 right), l2=<1..255>, r2=<1..255> (pressure)
```

- Script time of logic tick n is `n / 60.0` (double). This matches the oracle's vsync counter / 60, which is the
  number of vblanks so far. Native tick n is assumed to correspond to oracle vsync count n (one tick = one presented
  frame, 1:1).
- Hold is `holdMs / 1000.0`. Entry is pressed at time `now` when `now >= startSec` and
  `now - occStart < hold`, where `occStart = startSec + k * repeatSec` and `k = (uint32)((now - startSec) / repeatSec)`
  clamped to `count - 1` (`k = 0` when there is no repeat). The arithmetic is the oracle's (same double operations),
  so boundary ticks come out the same.
- Rejected entries (wrong field count, unknown button, hold <= 0, negative start or repeat) print
  `[input-script] ignoring bad entry` and are skipped, as the oracle does. The whole run is not refused.
- Count is `max(1, atoi(count))`. It is ignored without a repeat.

Tick table, computed with the code above and checked against the binary (`--input-log`, `--fixed-step`):

| Script | Pressed ticks (inclusive) | Times | Log lines |
|---|---|---|---|
| `20:start:150` | 1200 to 1209 | 20.0000 s to 20.15 s (tick 1209 is still pressed, see notes) | tick 1200 mask 0x0008; tick 1210 mask 0x0000 |
| `1:start:150` | 60 to 69 | 1.0000 to 1.1500 s | tick 60; tick 70 |
| `2:down:100:1:3` | 120 to 125, 180 to 185, 240 to 246 | presses at 2, 3, 4 s, 0.1 s each | ticks 120, 126, 180, 186, 240, 247 |
| `1:start:150,2:down:100:1:3` | start 60 to 69; down as above | | ticks 60, 70, 120, 126, 180, 186, 240, 247 |

Notes on the table:

- The end of a hold is not at a round tick. 1209/60 is 20.15 in exact arithmetic, but the double nearest to it is
  below 20.15, so the hold check still passes there. This is the oracle's behaviour, and it is why the table is
  computed with the same arithmetic instead of an exact rational.
- The repeat example `2:down:100:1:3`: presses start at 2, 3 and 4 s. The third press is the last one: from tick 300
  (5 s) on the index k would be 3, and the clamp to `count - 1 = 2` keeps it at the third press, whose hold
  ends after tick 246 (tick 247 is the first released tick). Without the clamp the script would repeat forever.
- Within a tick the mask is constant; `--input-log` prints a line only when the pressed mask changes.

### 16.5 Options

- `--input-script "<script>"`: described above. An empty string means no presses (no entries).
- `--input-log`: prints `input: tick N t=<s> mask=0x.... (names)` whenever the pressed mask changes. Off by default.
  Ticks are logical ticks, so the log is the same in fixed-step and live runs.

### 16.6 Checks run (2026-12-03)

- `--fixed-step --frames 200` with and without `--input-script "1:start:150"`: all 200 PPM frames identical to a run
  of the build before this change (SHA-256 per file).
- `--input-script "1:start:150,2:down:100:1:3" --input-log --fixed-step --frames 400`: the log matches the table above.
- Live mode: connected Xbox pad detected (`input: gamepad "Xbox One Controller" connected`); no spurious input
  without key or pad presses.

## 17. Implemented: attract skip and game-mode select (default; `--disable-mode-select` turns it off)

Spec and measurements: `docs/scenes/mode_select.md` (sections 13-18, "C++ port"). The flow is on by default. Without
input the skip never starts (it needs a Start / Cross / Circle press): frames 52-823 are SHA-256 identical with and
without the flow (`--disable-mode-select`).

### 17.1 Flow

`MainScene` (`scenes/main_scene.*`) runs one state machine on top of the boot and movie scenes:

- `kMovie`: the movies play. Start, Cross or Circle (`pressed`, level) starts the skip once (the game's skip flag);
  presses before frame `MovieScene::kStartFrame` (960) are ignored. The clip (00_OP or 01_TITLE) is taken from
  `MovieScene::is_title_frame()`.
- `kSkipFade`: a black quad with GS-style alpha `modesel::skip_fade_alpha(k)` = round(128*k/30) is drawn over the
  still running movie. k is counted with the display lag (see 17.2), so the fade runs input ticks P+6 .. P+36.
- `kBlack`: from input k = 36 (= 30 + kDisplayLag) the screen is black and the movie is not drawn.
- `kSelect`: `ModeSelectScene` ticks from its constructor tick C = P+91 (title) / P+109 (opening), c = 0 at C.
  Its picture is GS draws (17.2). The screen request 0xF is logged at P+67 / P+85 (no effect).
- Sub menu CONTINUE (`kHome`): OK on CONTINUE (`SubmenuState`, 40-frame fade-out to black) hands the screen to
  `home::HomeScene` at its first draw label = select label + 55 (`home.md` 8.6 / 8.7; `home_cpp_port.md`). The save is read once
  at load (read-only, `formats/save_data.*`). HOME draws black before its first label, as the faded select screen does.

All offsets are named constants in `scenes/mode_select_scene.h` (namespace `modesel`).

### 17.2 Clock and drawing

- Input clock: the pad of tick T is read at game vsync V = T + 16 (`kInputVsyncOffset`); the Start press at tick 7904
  is read at P = 7920. Oracle frame F shows vsync V = F + 10 (`kFrameVsyncOffset`), so the frame drawn at tick F shows
  the logic state of tick F - `kDisplayLag` (6). Labels: label = tick + 17 (`kLabelOfTick`).
- `ModeSelectScene::draw_gs(gs, F)` draws reference label L = F - 6 + 17 for the progressive candidate of frame F
  (parity F & 1), exactly as `native/tools/compose_modesel.py` (mode 'prog'): one state per frame, drawn into a
  640x448 frame target and copied 1:1 into the output with the GS opaque-copy flag (bit 5 of `gs_ps.hlsl`).
- `scenes/mode_select_art.*` loads the game data at runtime (TOC 19298 / 19299 / 19241 packages, motion bank 19297,
  font atlas 19072, glyph widths 19073, messages 19075), runs the motion-bank sequences (smoothstep keys, looping
  slots), the object-tree walk (positions, scale, alpha, CLUT bank select = property 23, wipe = property 7), the
  label text, the help bar, the blink, the VS icon alpha and the car-art fade of each cursor move. Items are emitted as
  `GsDraw` records and go through the same `emit_draw` path as the LOAD screen.
- `ModeSelectState` (the logic) is unchanged: cursor state machine, input lock, auto-repeat, blink origin. The scene
  records each cursor move with its label (`Timeline::moves`).
- CONQUEST MODE sub menu (entry 0): `scenes/mode_select_submenu.*` (`SubmenuState`, pure logic, port of
  `native/tools/modesel_submenu.py`): OK opens it (sequence 7 of 19299 pops the icon row out, sequence 5 of 19300 opens
  the bars, texts and gold highlight from L + 38), Up / Down move with wrap-around, Triangle cancels (sequence 6, icon
  row re-enters after 15 labels, locked for 37 more), OK on an item starts the 40-frame fade-out A = floor(128 k / 40).
  While it is open the icon row sees no pad input. `ModeSelectArt` loads TOC 19300 and draws the rows (kind 0x12 text
  boxes centred). The help bar picture (TOC 19241) uses the tight row stride of the Python side (the padded-stride rule
  sheared the CANCEL bitmap).

### 17.3 Options and checks

- Default: the flow above. `--disable-mode-select` returns to the movie-only path; `--enable-mode-select` is accepted
  as a no-op.
- `--log-scene`: prints `flow:` and `mode-select:` lines with the tick.
- `--memcard DIR` / `--dump-save`: HOME save root (default `<game>/mc0`, then the protected snapshot) and a dump of the
  HOME fields; the save is only read.
- `--capture-from N`: frames before N are rendered but not written (keeps long captures small).
- `--selftest-mode-select`: runs `modesel::run_mode_select_selftest()` (lock, cursor sequence 0,1,2,4,5,0,1,0,5,
  Up/Down, repeat, cross targets, second pad, blink, fade curves, sub menu open / move / wrap / cancel / lock / select /
  fade) and exits 0 on pass.
- Checks (2026-12-04, Release, default options, no input, oracle `frames_*` of native_ref; field-aware for the
  select screen): see mode_select.md "C++ port". Mode select 7904-10125: every window >= 36.59 dB (deinterlace-aware, min 36.59, 8504-8549; fade-out window field-aware 50.75).
  No-input regression (default compare, no `--drop-last-col`): LOAD 52-168 min 48.21; copyright 180-823 min 37.23;
  00_OP 960-7357 min 99.00 except frame 7357 at 65.85 (the documented half-brightness transition frame, FORMATS.md
  8.6; identical with and without the flow); title 7574-9327 min 50.54; restart 9552-10099 min 99.00. Vulkan and
  Direct3D 12 frames 8290-8310: 21 SHA-256 identical.

### 17.4 Open

- The movie's teardown is not the oracle's: the oracle stops the movie over 14 (title) / 32 (opening) ticks after P+30,
  and the audio cut is not modelled.
- The movie's own initial fade-in (oracle state 0) and a button held from before the movie starts are not modelled.
- The sub menu of entry 2 (RECORD TOUR), the target scenes (HOME = screen 0x0D is a TODO hook: the screen stays black
  after the item fade) and the screen request 0xF are not implemented (a cross is logged). Cancel = Triangle and the
  wrap-around are GUESSes (conquest_submenu.md section 4).
- The fade-out (7904-8000) is the movie scene's skip overlay (SpriteBatch alpha), not the GS model; its field-aware
  min is 50.75 dB, the same as the reference.
- Deviation: the display lag (`kDisplayLag` = 6) is applied to the whole skip (fade and black phase), not only to the
  select screen. It is needed for the fade and the select screen alike, and the input clock (lock window, move times)
  stays on the pad ticks. The opening-skip constants (`kRequestDelayOpening`, `kCtorDelayOpening`) are unchanged and the
  opening path is not scored (`build/native_ref/frames_opskip` exists for a check).

## 18. Implemented: HOME cursor, OK-fade and GARAGE placeholder (2026-12-04)

Spec: `scenes/home.md` section 10; port and scores: `scenes/home_cpp_port.md` section 7.

- One timeline in both languages: `native/src/scenes/home_state.*` (`home::HomeTimeline`) and `HomeTimeline` in
  `native/tools/home_scene.py`. A press at vsync V has label V + 1; LEFT / RIGHT move over the item mask 0xF7 (item 3
  skipped, wrap), CANCEL jumps to END GAME, OK on GARAGE starts a 40-frame fade-out (overlay floor(128 k / 40)), UP / DOWN do nothing.
  Presses before first + 62 are ignored, and nothing is accepted after the OK.
- Art cross-fade (sequence 903) and blink phase restart are per move; the highlight is hidden from the OK label + 1.
- GARAGE (`native/src/scenes/garage_scene.*`): black placeholder entered at OK label + 53; no input; TODO for the 3D milestone.
  Other HOME items do nothing on OK.
- Options: none new. Native run: `kaido_native.exe --fixed-step --frames 11935 --capture-from 8980 --capture-dir DIR
  --input-script "<script with :150 on each entry>" --memcard build/native_ref/save_snapshot/mc0 --log-scene`.
  Python: `python -I native/tools/compose_home.py --oracle build/native_ref/frames_garage --range 8990 11922
  --first 8756 --script "<script>" --text-mask [--write-rects FILE]`.
- Checks: `--log-scene` prints the press labels and the placeholder label (see home_cpp_port.md 7.2). Shaders unchanged.

### Regression 2026-12-04 (39c343e)

Build: `scripts/build_native.ps1` RC=0. Native runs: `--fixed-step`, default options, no input unless stated; oracle dirs one per window. Now = min dB (mean where given); status against the recorded value (tolerance 0.02 dB). Scratch and tables under `build/native_ref/regress/`.

| window | oracle | baseline (recorded) | now | status |
|---|---|---|---|---|
| LOAD 52-168 (default compare; `--drop-last-col` identical) | frames_boot | 48.21 | 48.21 (mean 50.50) | OK |
| copyright 180-823 | frames_boot | 37.2 min, static bit-exact | 37.23; 335 static frames all 99 dB | OK |
| 00_OP 960-7356 | frames_movie | 99 (bit-exact) | 99.00 | OK |
| 00_OP F 7357 | frames_movie | 65.85 (documented, DESIGN 17.3) | 65.85 | same |
| title 7574-9327 (`--drop-last-col`) | frames_title | 50.5 (50.54) | 50.53 | OK |
| restart 9552-10099 | frames_title | 99 | 99.00 | OK |
| fade-out 7904-8000 (field-aware) | frames_modesel | 50.75 | 50.75 | OK |
| fade-in 7995-8100 (deinterlace) | frames_modesel | 37.07 (mode_select.md C++ table) | 37.85 | higher |
| select static 8100-8500 | frames_modesel | 37.83 | 37.83 | OK |
| cursor 1 8504-8549 | frames_modesel | 36.59 | 37.29 | higher |
| cursor 2 8684-8729 | frames_modesel | 37.37 | 38.21 | higher |
| cursor 3 8864-8909 | frames_modesel | 37.97 | 38.96 | higher |
| cursor 4 9044-9089 | frames_modesel | 38.15 | 39.18 | higher |
| cursor 5 9224-9269 | frames_modesel | 36.95 | 37.71 | higher |
| cursor 6 9404-9449 | frames_modesel | 36.59 | 37.29 | higher |
| cursor 7 9584-9629 | frames_modesel | 36.99 | 37.76 | higher |
| cursor 8 9764-9809 | frames_modesel | 37.07 (section 18) | 37.83 | higher |
| up press 9944-10000 | frames_modesel | 38.75 (section 18) | 39.92 | higher |
| CONQUEST open 8380-8440, unmasked | frames_home | 35.04 | 35.04 | OK |
| CONQUEST open 8380-8440, masked | frames_home | 40.3 (Python 40.31) | 40.20 | new native value, -0.10 vs Python |
| CONQUEST static 8440-8690, unmasked | frames_home | 34.98 | 34.98 | OK |
| CONQUEST static 8440-8690, masked | frames_home | 40.3 (Python 40.36) | 40.30 | OK |
| CONQUEST fade-out 8690-8744, unmasked | frames_home | 35.01 | 35.01 | OK |
| CONQUEST fade-out 8690-8744, masked | frames_home | 40.4 (Python 40.39) | 40.05 | new native value, -0.34 vs Python |
| HOME build 8744-8810, unmasked | frames_home | 27.54 | 27.54 (mean 33.14) | OK |
| HOME build 8744-8810, masked | frames_home | 29.4 (Python 29.41) | 29.37 | new native value |
| HOME static 8808-9084, unmasked | frames_home | 29.10 | 29.10 (mean 29.90) | OK |
| HOME static 8808-9084, masked | frames_home | 34.86 min / 40.8 mean | 34.86 / 40.79 | OK |
| HOME cursor run 8380-9400, unmasked | frames_home2 | 34.98..35.11 | 34.98 | OK |
| HOME build 9400-9470, unmasked / masked | frames_home2 | 27.54 / 29.4 | 27.54 / 29.37 | OK |
| HOME static 9470-9704, unmasked / masked | frames_home2 | 29.11 / 34.88 | 29.11 / 34.88 | OK |
| GARAGE static + first move 8990-9349, masked | frames_garage | 34.86 | 34.86 | OK |
| GARAGE moves 9350-11869, masked | frames_garage | 40.53 | 40.53 | OK |
| GARAGE fade-out 11870-11922, masked | frames_garage | 40.44 | 40.44 | OK |

Notes:
- Masked CONQUEST and HOME values are the native comparison with the text rectangles of `compose_submenu.py --text-mask --write-rects` and `compose_home.py --text-mask --write-rects` (merged); native masked numbers were not recorded before. Two are below the Python reference: open -0.10 and fade-out -0.34 (native and Python differ by the fade's blend rounding, which the native unmasked mean already shows, 56.18 vs 57.12).
- Mode select: every window is at or above the recorded value; the recorded cursor values in mode_select.md (C++ table) predate the stride fix and are not reproduced exactly. Nothing lower.
- D3D12 vs Vulkan (`--driver direct3d12` / `--driver vulkan`): 20 frames of title (8290-8309) and 20 frames of HOME RIGHT 1 (9350-9369): SHA-256 of all 40 frames identical per window (byte-identical).

Regression result: no window dropped below its recorded value (beyond the 0.02 dB tolerance). Below the brief's Python-derived masked figures: CONQUEST open masked 40.20 (vs 40.3), fade-out masked 40.05 (vs 40.4).

## 19. 3D renderer design (GARAGE first; merged from the 2026-12-05 draft)

Status: design only, nothing implemented. Tags: **FACT** = verified in this repository (file or trace), **PROPOSAL** = design
choice, **GUESS** = unverified. Sources: `docs/scenes/garage.md` (sections 5-10), `docs/FORMATS.md` section 10,
`docs/oracle_3d_audit.md` (trust table, sections 6-7). Section numbers "DESIGN 2.x" refer to this file.

**Reference policy for 3D (from oracle_3d_audit.md 7/7.1):**
- object space: disc model == traced VIF UNPACK data (`match_vu.py objects`) - trusted;
- transform math: our transform == oracle VU1 output on the oracle's inputs (`match_vu.py replay/proto`) - trusted as a math check only;
- placement (model/view matrices): from the game's presets and EE logic (garage.md 6), NOT from the oracle, whose EE-built car matrix is garbage;
- pixels: PCSX2_ref screenshots (`build/native_ref/pcsx2_ref_garage_手順.md`); oracle pixels are usable only for the 2D menu, backdrop and bloom.

**Decision 2026-12-05 (user):** PCSX2 is NOT used as a reference. The next step is to make the oracle run correctly: find and fix the
EE-side computation of the car object matrix (oracle_3d_audit.md 7/7.1), then use oracle frames and traces for placement and pixels
as for the 2D scenes. Where this section says PCSX2_ref, read "the fixed oracle".

### 19.1 What the original does per frame (FACT, see garage.md)

1. The EE (game code) builds a DMA chain per drawn object: constants (matrices, lights, material, GS state packet), then
   per vertex batch (at most 50 vertices) one `UNPACK` group (bbox header, positions, UV, normals or colours, flags),
   then `MSCAL` / `MSCNT`.
2. One VU1 microprogram (1802 instructions, one image for the whole GARAGE) transforms the batch: object to screen with a
   pre-multiplied 4x4 (vf01-vf04), a second pre-multiplied clip matrix (vf16-vf19), perspective divide (`DIV`), STQ
   output (`s,t * Q`), vertex colour times material, fog factor, CLIP plus backface test, ADC bit for strip restarts, and
   it kicks a GIF packet (`XGKICK`) of `ST, RGBAQ, XYZF2` per vertex.
3. Lit passes add a Lambert term from three directional lights; a second pass (prim 0x27c, alpha blend) adds an
   environment (reflection) texture from the normal. The GS draws triangle strips with Z test and bilinear textures.

The oracle runs this microcode faithfully on whatever it is given, but **the EE-built object matrix it is given for the
GARAGE car is garbage** (oracle_3d_audit.md sections 7 and 7.1: the bad bytes are already in EE RAM at 0x8bac80; 0 of
61,648 car vertices land on screen). So the oracle's GS vertices only check that our transform reproduces the VU1 math
on the same inputs (`match_vu.py replay/proto`); they do NOT check placement. Placement comes from the game's own
camera presets (garage.md section 6, `tools/garage_preview.py`) and the pixel reference is PCSX2_ref screenshots.

### 19.2 Layering (follows DESIGN 2.1: GT3-revisited `formats/`, `render/`, `scene/`)

| Layer | New files (PROPOSAL) | Role |
|---|---|---|
| `formats/` | `model_pkg.{h,cpp}` | Parse the model package (FORMATS 10): meshes, sub-parts, VIF batches. Pure data, no GPU. Mirrors `tools/kaido_model.py`. |
| `formats/` | `car_db.{h,cpp}` | Car DB id -> model id -> TOC ids (garage.md section 4). |
| `render/` | `model_gpu.{h,cpp}` | Upload a decoded model once into GPU vertex and index buffers (section 3). |
| `render/` | `lights_camera.h` | Camera, projection, light constants (section 5). |
| `render/` | `shaders/model_vs.hlsl`, `model_ps.hlsl` | Section 4. Built like `gs_vs.hlsl` (DESIGN 2.4, SDL_shadercross). |
| `scenes/` | `garage_scene.{h,cpp}` | Scene state machine for screen 0x0A: 2D menu (reuse UI engine) plus the 3D layer (room, car, turntable). |

The 3D layer is a service owned by the scene manager, like in the original (manager-level 3D object persisting between
HOME and GARAGE, garage.md section 1), not by the individual menu screen.

### 19.3 Asset path: VIF/VU1 replaced by buffers built once (PROPOSAL)

Do not emulate VIF or VU1 at run time. Decode at load, draw with the GPU.

1. **Decode**: for each sub-part, walk the DMA chain as `kaido_model.py` does. For every batch keep `n` vertices:
   `pos (3 x float)`, `uv (2 x s16 / 4096)`, `normal (3 x s8 / 127)` or `colour (4 x u8)`, plus the batch flag byte(s) and the
   bbox header (w of the min qword is the winding sign, FORMATS 10.3).
2. **Strip to list**: the oracle replay shows how the microcode decides strips (garage.md 7.4, FACT from the replay):
   per vertex the ADC bit is set when (a) the vertex is one of the first two of the strip (counter), (b) the CLIP history of
   the last three vertices is non-zero, (c) the strip flag is set (LSB of position Y in the V3-32 layout, or the S-8 / V4-8
   byte), or (d) the triangle is back facing (cross product sign times the batch winding). Convert each strip of a batch
   to an index list with the same rule: triangle `(i-2, i-1, i)` for every `i >= 2` whose flag says kicked; alternate the
   winding with `i & 1`. Do the clip rule on the GPU (hardware clipping) and the backface rule with the GPU cull state.
   Keep both winding variants if the batch winding sign is -1.
3. **Vertex buffer**: one static buffer per package: `float3 pos, float2 uv, uint rgba or snorm normal`. One draw call
   per sub-part (a sub-part is one material). Interleaved 32 bytes per vertex is enough.
4. **Y offset**: the EE adds a constant offset to some vertices before upload (car lowered by `-0.1756`, one wheel
   part `-0.0635` in Z; match_vu.py `objects`). Treat it as a per-object translation in the model matrix, not as a data
   patch. The origin of those numbers (car record field) is open (garage.md section 10).
5. **Wheels** are re-oriented by the EE every frame (match_vu.py classifies them as `transformed`); keep one model matrix
   per wheel, upload as a uniform.
6. **Textures**: decode the bank once (kaido_extract / kaido_model: raw TIM2 blocks and TIM2, CSM1 CLUT swizzle) into RGBA8
   GPU textures with mip level 0 only (the GS trace has `TEX1.MXL = 0`, audit section 5). Sampler: bilinear, repeat or
   clamp from the GS `CLAMP` register stored in the sub-part header (not decoded yet, garage.md section 10).

### 19.4 Shaders (PROPOSAL; HLSL, built through SDL_shadercross like `gs_vs.hlsl`, DESIGN section 4.2)

Vertex shader inputs: position, uv, rgba or normal. Uniforms (per object): `float4x4 mvp` (the microcode's vf01-vf04 transposed
for column vectors), `float4x4 model_view_clip` (for the same clip test the microcode uses: not needed when the GPU clips),
`float4 material`, `float3 light_dir[3]`, `float3 light_col[3]`, `float3 ambient`, `float2 fog`, `float winding`.

Per-vertex work, exactly what the microcode does (garage.md 7.3):

```
clip   = mvp * float4(pos,1)            // x,y,z,w with the screen scale folded in: x_scr = 2048 + fx*X/W (garage.md 7.5)
q      = 1.0 / clip.w
stq    = float3(uv * q, q)              // PS: sample at stq.xy / stq.z (perspective correct)
colour = vertex_rgba * material * (1/255)
lit    = ambient + sum_i light_col[i] * max(0, dot(normal_obj, light_dir_obj[i]))   // lit program only
fog    = clamp(255 * (clip.w - fog_z0), 0, 255)                                      // 255 = no fog in GARAGE (garage.md 7.5)
```

Pixel shader: texture * colour (the GS "modulate" TFX = 0, double the result for the 0x80 = 1.0 convention: a texel times
a vertex colour of 0x80 is the texel), alpha test and blend as in the GS registers of the draw (`ALPHA`, `TEST`, from the
sub-part header / the A+D packet at VU address 64, garage.md 7.2). The second car pass (prim 0x27c) is a separate draw with
sphere-map UVs derived from the view-space normal and alpha blend; implement it second.

Do not copy the microcode literally: the double-precision and fixed-point details (`FTOI4`, 12.4 coordinates, Z as an
integer) only matter when comparing vertices (section 6). On the GPU use float clip space and a normal depth buffer.

### 19.5 Per-frame data flow (PROPOSAL)

```
GarageScene::update(dt)        turntable angle, camera (constants in garage.md section 8), selected car
GarageScene::render(frame)
   room  : model matrix = identity; draw sub-parts (day/night package 2857/2858)
   car   : model matrix = rotY(angle) * translate(0,-0.1756,0); draw body LOD by distance (LOD0 / LOD1 as in the trace)
   wheels: four model matrices (per-wheel position and spin), draw
   2D UI overlay: existing sprite path (menu kit)
```

Camera for the garage (FACT, tables 0x3CAB00 / 0x3CAB30): eye `(0, 1.65, 10)`, target `(0, 0.53, 0)` (or `0.45` for the second
preset), horizontal FOV 33 degrees (40 for the second preset), viewport 640 x 448 with the GS 2048 offset. Lights:
three directional lights and an ambient `0.53` (garage.md section 8).

### 19.6 Comparing with the oracle (PROPOSAL, after audit sections 3 and 6)

Stage the comparison; do not start with pixels.

1. **Object space** (`match_vu.py objects`): FACT already, 337 of 399 distinct batches of the trace are the disc vertices
   up to a constant offset (334 same+offset, 3 identical; 59 wheel batches rewritten by the EE; 3 without a disc match). Native check: our decoded buffers equal those, vertex for vertex.
2. **Transform stage** (`match_vu.py proto`, native C++ unit test with the same numbers): for the batches in the trace, our
   `mvp * pos` divided by w, times 16, must equal the oracle XYZ2 within 1 unit in X/Y and a few units in Z; ST within
   1e-6 relative. Stored as a golden file under `build/`, never in tracked paths (game data).
   This feeds the oracle's own (garbage, for the car) matrices into our transform: it checks the math, not the placement.
2b. **Placement** (`garage_preview.py`): model/view/projection built from the game's presets (garage.md 6, 6.1) give an
   upright, centred car of plausible size; confirm position and size against the PCSX2_ref screenshots.
3. **GS state** (`GSTRACE` with ZBUF, TEX0, ALPHA, TEST): our per-draw state matches (audit section 6).
4. **Pixels**: the oracle cannot be the pixel reference for the 3D car (audit section 7). Use PCSX2_ref screenshots
   (visual check, then a masked PSNR if alignment allows); the oracle stays the reference for the 2D menu, backdrop and bloom
   (PSNR >= 35 dB, masked as in audit section 3, x = 639 dropped, field-aware time matching).

Tools: `native/tools/match_vu.py` (stages 1-2), `native/tools/vu1_disasm.py` (reading the microcode), the existing PSNR tool
for stage 4.

### 19.7 Milestones (PROPOSAL)

1. `model_pkg` + unit test: decode TOC 2474 and TOC 2858 and compare against `kaido_model.py` JSON output (counts, bbox).
2. `model_gpu` + one draw: the car body LOD0, flat colour, camera from section 5, turntable angle fixed. Look at it.
3. Textures and vertex colour: body atlas (512x512 PSMT8), wheels, mirrors. Stage 2 comparison (match_vu proto numbers).
4. Backdrop and bloom: the traced GARAGE state has no 3D room. The backdrop is 2D art drawn into the 3D target before the car (garage.md 7.4, draws 40..47), then the 3D target is composited as a texture with an additive fixed-alpha pass and a bloom chain. The sky dome TOC 2857/2858 (V3-32/V3-16 layout) is not drawn in V 9120..9121; implement it only if a later trace shows it. Reproduce the 2D backdrop with the existing sprite path.
5. Lighting and the reflection pass; fog off.
6. Camera spin: turntable angle as a function of time (the spin tables 0x3CA970/0x3CA9C0 and the angles `+-1.5708` at 0x3CAB80),
   compared per frame with the oracle (stage 4).
7. Integrate with the 2D menu of screen 0x0A (garage.md section 9).

### 19.8 Open questions

- Z handling: the oracle Z is the VU product `Z/W * 16` as an integer with a huge matrix scale; confirm the depth range
  and `ZBUF` format of the GARAGE frame before choosing the GPU depth format.
- Origin of the `-0.1756` car Y offset (suspension / ride height field?).
- Room/dome: absent from V 9078..9083 and V 9120..9121 (garage.md 7.4, 10). The shadow is a flat quad of the shared package (2479 mesh 0, program vi09 2075, prim 0x6C), GUESS.
- Wheels: per-car tyre vertex rewrite by the EE (`transformed` batches, not affine) is not decoded; with the per-XGKICK matrix the plain projection of the oracle batch data matches the GS exactly (dXY 0, dZ 0) except 112 hub-axis vertices.
- Matrices: use the vf01..04 at the vertex loop, not the run-start values (garage.md 7.7).

## 20. Implemented: the NVRHI renderer (2026-12-22; SDL_GPU removed 2026-12-23)

The game draws only through NVRHI (user decision). The first renderer, on SDL_GPU, was removed after NVRHI had also run on a GTX 1050 Ti
with both APIs; older sections of this file and of `scenes/` that speak of SDL_GPU describe it. SDL still makes the window and handles
input and audio; its GPU part is not built.

- **Layers:** scenes and loaders draw through `Renderer` (`render/renderer.h`, `render/gpu_types.h`) and see no GPU library type.
  `render/nvrhi/` implements it: `device_d3d12.cpp` and `device_vulkan.cpp` (Vulkan 1.3) own the device and swapchain,
  `renderer_nvrhi.cpp` draws. `render/present_common.*` holds the letterbox and the overlay. Base for hardware ray tracing later (none yet).
- **API:** `--driver direct3d12|vulkan`, default `direct3d12`. There is no fallback: if the start fails, the reason goes to the log and,
  except in `--fixed-step` runs, to a message box; the exit code is 1.
- **Build:** Windows only. NVRHI has no release tags, so a commit is pinned; it is linked statically and fetches the Vulkan and DirectX
  headers. The first configure needs the network.
- **Shaders:** `shaders/*.hlsl`, compiled by hand with `tools/compile_shaders.ps1` into `shaders_gen/*_dxil.h` and `*_spirv.h`. The
  binding layout is described in `sprite_vs.hlsl`.
- **NVRHI details:** samplers use the same min and mag filter. `waitForIdle` does not cover the last Present, so the D3D12 device waits
  on its own fence before it releases back buffers. On Vulkan, NVRHI turns depth clip off but does not clamp depth.
- **Debugging:** `KAIDO_GPU_DEBUG=1` turns on the NVRHI validation layer and the D3D12 debug layer (messages go to the log, without the
  hint about clear values that differ from the creation-time one, which only concerns speed), and the Vulkan validation layer if it is
  installed. The D3D12 debug layer reported nothing up to the driving scene; the Vulkan layer has not been run.
- **Comparing:** `tools/compare_renderers.py` compares two builds or the two APIs byte by byte. Before the removal, NVRHI matched SDL_GPU
  byte for byte in 5,392 frames on both APIs. Run at most eight copies at once: with 14 started together the driver returned
  VK_ERROR_DEVICE_LOST in some Vulkan runs, with either renderer.

## 21. Implemented: loading times (`scenes/load_waits.h`)

The scene documents give the times of the original, and some of them are only the time it reads the disc. A normal run leaves these out;
runs with `--fixed-step` or `--input-script` keep them, so that their frames meet those of PCSX2_ref. `--load-waits on|off` overrides.

| Place | Original | Normal run |
| --- | --- | --- |
| Before the first logo, with LOAD SYSTEM DATA (the save is read already) | 180 | 0 |
| Last logo to the opening film | 136 | 4 (the film is opened) |
| Opening film to title, title to opening film | 51, 32 | 0; the end of the old sound goes on under the new film |
| START in a film to the select screen | 91 / 109 | 31 (length of the fade) |
| CONTINUE to HOME, HOME to GARAGE, GARAGE to HOME | 55, 53, 54 | 41 (fade 40) |
| GARAGE: first label with the car | 25 | 0; turntable and veil follow at the same distance |
| Car change | 37 or more | when the car is read |
| Black before and after the TEST RUN pages | 10 | 1 |
| Preview film: first picture, change of course | 8, 17 | when it is decoded |
| OK on the popup to the race | 197 | fade 40, then the time the course needs |

Fades, entry and exit animations are part of the picture and stay. Menu songs are counted from the first label of their screen, race
sounds from the first label of the race, so both follow a shorter load.

## 22. Implemented: render scale and fullscreen (2026-12-28)

- **Scale:** whole numbers 1..5 of 640 x 448; 5 = 3200 x 2240 covers the 2880 x 2160 picture of a 4K display. `--render-scale auto|1..5`, F10 at run
  time. Auto takes the smallest scale that has enough pixels for the letterbox (up to a quarter step less counts as enough). The default is auto, but
  1 in runs with `--fixed-step` or `--input-script`, so comparisons with PCSX2_ref do not change; captures have the size of the scale.
- **Logical pixels:** scenes keep working in 640 x 448. The renderer makes the output, every 640 x 448 target and the targets created with
  `screen = true` (course map, mirror of the race) larger, and makes them again when the scale changes. Reflection maps, the glow map and the mist
  keep the size of the game.
- **Shaders** that look at pixels get the scale (`rs`): flares, sun, field copy, film, road glow. The 1/16 pixel grid of the vertices gets finer with it.
  Pictures and films are enlarged bilinearly. At scale 1 every formula is the old one.
- **Fullscreen:** borderless at the resolution of the desktop, `--fullscreen`, F11 or Alt+Enter; the 4:3 picture stays, the cursor is hidden.
- **Checked:** scale 1 is byte-identical to the build before in 74 frames of 7 cases (load, film, GARAGE, race). At scale 5 Direct3D 12 and Vulkan
  differ by more than 1 / 255 in at most 916 of 21.5 million values of a frame (cause not looked into).

## 23. Implemented: anti-aliasing (2026-12-28)

`--aa none|fxaa|msaa|taa|ssaa`, F9 at run time, default none. One at a time. It works on targets that follow the render scale and get 3D passes
(GARAGE and course picture, mirror of the race); menus, texts and dials are drawn after it and stay sharp, but for SSAA, which makes everything larger.

- **FXAA:** one pass over the finished 3D picture (`fxaa_ps.hlsl`). "Finished" = the GS op that reads it into a 640 x 448 target, unless that
  target is copied back later in the frame (the ghost car).
- **MSAA:** 4 samples. The 3D passes draw into multisampled twins of the colour and depth target, resolved when a GS op touches the picture (sun, drops on
  the lens). A later 3D pass gets the resolved picture back in every sample; the multisampled depth stays. Edges inside pictures with holes (fences,
  leaves) are not smoothed: they come from the alpha test.
- **TAA:** the camera moves by a part of a pixel each frame (8 places). The `*_taa_*` shaders write the movement of each pixel, from the matrix
  that the same draw (target, buffers, index range, turn) had in the frame before; `taa_ps.hlsl` reads the older picture there, holds it within the
  colours around the pixel and adds a tenth of the new one. Draws without a match and see-through things use what is behind them or start anew.
- **SSAA:** the render scale times two in each direction (up to 6400 x 4480). The window pass averages when the picture has more pixels than its place.
- **Two 3D pictures in one frame:** a target drawn into again after its result was read gets a new FXAA pass; with TAA the second picture is not shifted
  and stays without anti-aliasing (`post_stale`).
- **Checked:** none is byte-identical to the build before in the 74 frames of section 22, on Direct3D 12. Each method on both APIs at scale 2 in GARAGE,
  the map of COURSE INFO, a battle, a drive, the view from the seat with the mirror, and a rival drawn as a ghost (test build), with the NVRHI validation
  layer on and no messages. Direct3D 12 and Vulkan agree to 1 / 255 but for up to about 2200 values of a frame with FXAA (up to 39 / 255) and 450 with TAA (up
  to 24). 60 fps with each at 1920 x 1080 fullscreen on the development PC, and at
  3840 x 2160 (virtual super resolution, not a real 4K display) with each on Direct3D 12 and with all but SSAA on Vulkan (steady speed not measured).

## 24. Implemented: pieces of the 2D pictures fit at every render scale (2026-12-29)

The game cuts bars and frames into pieces (rounded end, middle, other end) whose edges lie between pixels. At 640 x 448 the pixel centres decide,
so they fit; in a larger picture (also in PCSX2) the rest of a pixel shows as a dark gap or a light overlap, and the last half texel of a piece
mixes with its neighbour in the texture. Above render scale 1 (SSAA included):

- `emit_draw` marks each upright or level edge (ends within 2/16 pixel) of triangles in 640 x 448 targets. Marked coordinates move to `ceil(e - 0.5)`,
  the border of the pixels the game fills, and uv moves with them. Corners at one place share their marks within the op (up to 16 triangles back), so
  strips and fans with slanted parts stay joined. The course map of the race (`map_rt_`) is left out: its road is no upright shape.
- Halves of upright rectangles carry the range of uv that the pixel centres of the game read; `gs_ps.hlsl` clamps to it.
- Both travel in the vertex (`GsVertex`), and `gs_vs.hlsl` uses them only for `rs.x > 1`.
- **Checked:** scale 1 is byte-identical to the build before in 20 places (6 frames each), and Direct3D 12 and Vulkan agree to 1 / 255. At scale 5, every
  60th frame of 9 input scripts (menus, GARAGE, shops, SETTING, PRACTICE) against the same frame at scale 1 and at scale 5 without the change: the lines
  are gone, and the middle of each pixel keeps its colour but for slanted lines that move by less than half a pixel (graphs of ROM SETTING, slope of
  PRACTICE). 2D screens are equal on both APIs at scale 5. The parking area has random rivals and was only looked at.
