#pragma once
#include <cstdint>
#include <string>

// Command line: kaido_native.exe [--game <folder-or-iso>] [--frames N] [--capture-dir DIR]
//                                [--fixed-step] [--stats] [--driver direct3d12|vulkan]
//                                [--scene boot|test] [--show-fps]
//                                [--input-script SCRIPT] [--input-vsync-offset N] [--input-log]
//                                [--disable-mode-select] [--log-scene] [--selftest-mode-select]
struct Options {
    std::string game_path;    // folder or ISO image; empty = search for a game folder
    uint64_t frames = 0;      // quit after this many rendered frames; 0 = run until closed
    std::string capture_dir;  // write the 640x448 target of every frame as PPM; empty = off
    uint64_t capture_from = 0; // --capture-from N: frames before N are rendered but not written
    bool fixed_step = false;  // one logic tick per rendered frame, no vsync wait
    // --load-waits on|off: waits that stand for the disc loading of the original (scenes/load_waits.h). Default: on in runs with
    // --fixed-step or --input-script (comparisons), off otherwise.
    std::string load_waits;
    int film_delay = 0;   // --film-delay N: start of the course preview films in comparison runs (scenes/load_waits.h)
    bool stats = false;       // print fps and tick rate once per second
    bool show_fps = false;    // --show-fps: FPS overlay on the window (F3 toggles it at run time)
    // --render-scale auto|1..5: pixels per pixel of the original in each direction (5 = 3200 x 2240, for 4K). 0 = auto (the window decides),
    // -1 = not given: auto, but 1 in runs with --fixed-step or --input-script (comparisons). F10 changes it at run time.
    int render_scale = -1;
    std::string aa = "none";  // --aa none|fxaa|msaa|taa|ssaa: anti-aliasing (F9 changes it at run time)
    bool fullscreen = false;  // --fullscreen: start in fullscreen (F11 or Alt+Enter toggles it at run time)
    std::string driver;       // GPU API: direct3d12 or vulkan; empty = direct3d12
    bool prefer_low_power = false;  // --prefer-low-power: ask for the low-power GPU (iGPU) if there is one
    std::string scene = "boot";  // "boot" (default) or "test"
    // Hidden developer options (unit checks against native/tools/kaido_extract.py): write the
    // unpacked bytes of TOC entry dump_entry, or the RGBA8 of its first TIM2 picture, to dump_out.
    int64_t dump_entry = -1;
    int64_t dump_tim2 = -1;
    std::string dump_out;
    bool ui_check = false;    // write the UI package check (counts, decoded picture hashes) to dump_out
    bool dump_env_b = false;  // --dump-env-b: write the 128 x 128 RGBA8 of GARAGE environment layer B to dump_out
    // Movie audio: live runs play it; fixed-step runs do not unless --audio. --no-audio turns it off always.
    bool audio = false;       // --audio: open the playback device in fixed-step runs
    bool no_audio = false;    // --no-audio
    std::string audio_dump;   // --audio-dump FILE.wav: the frames pushed to the audio stream, as WAV
    // Pad input. --input-script replaces live input with a deterministic script (same syntax and timing as the
    // oracle's PS2X_INPUT_SCRIPT with PS2X_INPUT_SCRIPT_VSYNC=1, see native/docs/DESIGN.md section 16).
    bool input_script_set = false;
    std::string input_script;
    // VS BATTLE over the network (native/docs/netplay.md): --net-host waits for the other PC, --net-join ADDRESS[:PORT] connects to it; without
    // them F8 and the clipboard do it. --net-session N: number both sides give (default 1 with these options). Tests: --net-local, --net-trouble.
    bool net_host = false;
    std::string net_join;
    uint64_t net_session = 1;
    int net_port = 27015;         // --net-port N
    bool net_local = false;       // --net-local: 127.0.0.1 only
    std::string net_trouble;      // --net-trouble DELAY,JITTER,LOSS: ms, ms, percent of the packets sent
    bool net_log = false;         // --net-log: state of the race after every tick
    bool net_ask = false;              // --net-ask: is the address from outside known? (STUN), then quit
    std::string net_keys;              // --net-keys T,T,..: F8 at these ticks, boxes only in the log (tests)
    int net_fast = 1;                  // --net-fast N: ticks of the menus per 1/60 s (tests)
    bool selftest_net = false;    // --selftest-net
    std::string input_script2;   // the second pad of scripted runs (empty: not connected)
    // --input-vsync-offset N: native tick t reads the script at oracle vsync t + N. The oracle's presented-frame index
    // runs N vsyncs behind its vsync counter (16 in the frames_modesel reference run, 13 in frames_opskip; it varies per
    // oracle run because the oracle paces vblank on host time).
    int input_vsync_offset = 16;
    bool input_log = false;   // --input-log: print tick and pressed mask whenever the mask changes
    // Skip of the attract movies (Start / Cross / Circle) and the game-mode select screen (native/docs/scenes/
    // mode_select.md). On by default; --disable-mode-select restores the movie-only path. Without input the run is
    // byte-identical to the movie-only path (the skip needs a press).
    bool enable_mode_select = true;  // --disable-mode-select clears it; --enable-mode-select is accepted (no-op)
    bool log_scene = false;           // --log-scene: print flow and select-screen events with their ticks
    bool selftest_mode_select = false;  // --selftest-mode-select: check the select-screen logic, then exit
    // HOME screen save (native/docs/scenes/home_cpp_port.md): --memcard DIR overrides the memory-card root the save
    // is read from; --dump-save prints the HOME fields of the save and exits. Saving goes to <game folder>/mc0; a folder
    // given with --memcard is only written with --memcard-write. --selftest-save-write saves once without a window, then exits.
    std::string memcard;
    bool memcard_write = false;
    bool selftest_save_write = false;
    bool dump_save = false;
    // Model decoder self-test (native/src/formats/model_selftest.h): --selftest-model TOC writes the JSON summary of a
    // package; --selftest-car writes the car choice (car id from --car-id, else from the save). Output goes to --out
    // when given, else to stdout. Both exit without opening a window.
    int64_t selftest_model = -1;
    bool selftest_car = false;
    int64_t car_id = -1;
    // --dev-garage3d: starts in the GARAGE 3D shortcut (no boot, no HOME): the save's car, camera preset A, a 3D target
    // with depth, composited into the output (native/docs/DESIGN.md 19.7 step 3). Development only.
    // --dev-garage3d: shows one fixed state of the production GARAGE (scenes/garage_scene.h DevPin) instead of the flow.
    // --dev-garage3d-n N: vsyncs since the turntable reset (default 30 = the oracle's V2160 state, yaw 11.2305 deg).
    // --dev-garage3d-stages MASK: 1 backdrop, 2 mirror + floor + env, 4 shadow + car + wheels (default 7).
    // --dev-garage3d-ui 0|1: draw the 2D UI (default 1). --dump-xform FILE: transformed vertices (check_xform_vs_oracle.py).
    bool dev_garage3d = false;
    int dev_garage3d_n = 30;
    int dev_garage3d_stages = 7;
    int dev_car = -2;   // --dev-car N: car N of the owned cars becomes the current one (-2 = the car of the save)
    bool dev_garage3d_ui = true;
    std::string dump_xform;
    // --dev-race: the TEST COURSE start view alone (scenes/race_course.h), through the GARAGE field composite.
    // --dev-race-raw: the same without the composite (the raw course target is presented; for scoring against the prototype).
    bool dev_race = false;
    bool dev_race_raw = false;
    // --field-phase-odd: the GARAGE composite uses the oracle's odd-field recipe (shader flag 128 with 64): output row y =
    // 15/32 A(y) + 1/2 A(y+1) + 1/32 A(y+2) of the 3D target A. Development only; default off = the even recipe.
    bool field_phase_odd = false;
    bool road_filter = false; // --road-filter: smooth distant road textures against flicker (not in the game)
    int dev_battle = -1;      // --dev-battle RIVAL_ID: start a two-car SP battle directly without menus
    std::string log_phys;     // --log-phys FILE: per-frame race physics log (or env KAIDO_LOG_PHYS=1 to stdout)
    bool help = false;
};

// Returns false and sets err on a bad command line.
bool parse_options(int argc, char** argv, Options& out, std::string& err);
const char* usage_text();
