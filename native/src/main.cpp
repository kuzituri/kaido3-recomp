// kaido_native: entry point. SDL_MAIN_USE_CALLBACKS: SDL calls the SDL_App* functions below.
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
// Declared here instead of including windows.h.
extern "C" __declspec(dllimport) int __stdcall SetWindowPos(void *hwnd, void *insertAfter, int x, int y, int cx, int cy, unsigned int flags);
#endif

#include "audio/sound_system.h"
#include "platform/fps_counter.h"
#include "platform/frame_clock.h"
#include "platform/log.h"
#include "platform/options.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "formats/tim2.h"
#include "formats/model_selftest.h"
#include "formats/save_data.h"
#include "formats/save_writer.h"
#include "formats/toc.h"
#include "game/day_advance.h"
#include "game/new_game.h"
#include "input/input_script.h"
#include "input/live_input.h"
#include "input/pad_state.h"
#include "net/versus_link.h"
#include "scenes/course_preview.h"
#include "scenes/dev_garage3d_scene.h"
#include "scenes/env_layer_b.h"
#include "scenes/load_waits.h"
#include "scenes/main_scene.h"
#include "scenes/race_scene.h"
#include "scenes/mode_select_scene.h"
#include "scenes/test_scene.h"
#include "ui/gs_draw.h"
#include "ui/ui_resource.h"
#include "vfs/game_source.h"

namespace {

constexpr int kWindowW = 1280;
constexpr int kWindowH = 960;

struct App {
    Options opt;
    SDL_Window* window = nullptr;
    std::unique_ptr<Renderer> renderer;
    std::unique_ptr<IFileSource> game;
    std::unique_ptr<Scene> scene;
    FrameClock clock;
    std::vector<uint8_t> capture;

    uint64_t frames = 0;       // rendered frames
    uint64_t ticks = 0;        // logic ticks
    uint64_t stat_start = 0;   // ns
    uint64_t stat_frames = 0;
    uint64_t stat_ticks = 0;
    uint64_t stat_last = 0;    // ns: start of the previous frame
    uint64_t stat_worst = 0;   // ns: longest frame of this second
    uint64_t run_start = 0;

    FpsCounter fps;            // --show-fps overlay (and F3): 0.5 s averages of the frame interval
    bool show_fps = false;

    InputScript script;        // --input-script: the only input source when given
    LiveInput live;            // keyboard and gamepad otherwise
    PadTracker pad_tracker;    // pressed / triggered per tick
    InputScript script2;       // --input-script-2: the second pad
    PadTracker pad2_tracker;
    net::VersusLink link;      // VS BATTLE over the network
    MainScene* main_scene = nullptr;   // the scene, when it is the game itself
    uint16_t logged_mask = 0;  // --input-log: last mask printed
};

// Writes a binary PPM (P6) from RGBA8 pixels, dropping alpha.
bool write_ppm(const std::string& path, const std::vector<uint8_t>& rgba, int w, int h) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << "P6\n" << w << " " << h << "\n255\n";
    std::vector<uint8_t> rgb(static_cast<size_t>(w) * h * 3);
    for (size_t i = 0, j = 0; i < rgba.size(); i += 4, j += 3) {
        rgb[j] = rgba[i];
        rgb[j + 1] = rgba[i + 1];
        rgb[j + 2] = rgba[i + 2];
    }
    out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
    return static_cast<bool>(out);
}

// Hidden developer dumps used to check the decoders against native/tools/kaido_extract.py.
// --dump-entry N writes the unpacked bytes of TOC entry N; --dump-tim2 N writes the RGBA8 of its
// first TIM2 picture. Both go to --out.
bool run_dump(const IFileSource& game, const Options& opt, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    const bool tim = opt.dump_tim2 >= 0;
    const size_t index = static_cast<size_t>(tim ? opt.dump_tim2 : opt.dump_entry);
    if (opt.dump_out.empty()) {
        err = "--out is required with --dump-entry / --dump-tim2";
        return false;
    }
    std::vector<uint8_t> data;
    if (!toc.read_entry(game, index, data, err)) return false;
    std::vector<uint8_t> out;
    if (tim) {
        std::vector<Tim2Picture> pics;
        if (!tim2_parse(data, pics, err) || pics.empty()) {
            if (err.empty()) err = "no TIM2 pictures";
            return false;
        }
        if (!tim2_decode_rgba(data, pics[0], out, err)) return false;
        size_t opaque = 0;
        for (size_t i = 3; i < out.size(); i += 4) opaque += out[i] == 255;
        log_info("tim2 entry %zu: %ux%u psm=0x%02x clut=%u colours, %zu texels, %zu with alpha 255",
                 index, pics[0].width, pics[0].height, pics[0].psm, pics[0].clut_colors, out.size() / 4, opaque);
    } else {
        out = std::move(data);
        log_info("entry %zu: %zu bytes", index, out.size());
    }
    std::ofstream f(opt.dump_out, std::ios::binary);
    f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (!f) {
        err = "cannot write " + opt.dump_out;
        return false;
    }
    return true;
}

// Hidden developer check of the UI container reader (native/tools/kaido_ui.py): for the five UI packages, the
// counts and an FNV-1a 64 hash of the decoded RGBA8 of every picture and CLUT bank. Written to --out.
bool run_ui_check(const IFileSource& game, const std::string& out_path, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::string text;
    char line[256];
    for (size_t idx : {19669u, 19654u, 19503u, 19298u, 19308u}) {
        std::vector<uint8_t> data;
        UiPackage pk;
        if (!toc.read_entry(game, idx, data, err) || !pk.parse(std::move(data), err)) {
            err = "TOC " + std::to_string(idx) + ": " + err;
            return false;
        }
        std::snprintf(line, sizeof line, "TOC %zu frames %zu t0 %zu t1 %zu t2 %zu t3 %zu pics %zu\n", idx,
                      pk.frames.size(), pk.sprites.size(), pk.groups.size(), pk.shapes.size(), pk.others.size(),
                      pk.pictures.size());
        text += line;
        for (size_t p = 0; p < pk.pictures.size(); ++p) {
            for (int bank = 0; bank < pk.pictures[p].banks; ++bank) {
                std::vector<uint8_t> rgba;
                int w = 0, h = 0;
                if (!ui_decode_picture(pk, p, bank, rgba, w, h, err)) {
                    err = "TOC " + std::to_string(idx) + " pic " + std::to_string(p) + ": " + err;
                    return false;
                }
                uint64_t hash = 0xcbf29ce484222325ull;
                for (uint8_t b : rgba) hash = (hash ^ b) * 0x100000001b3ull;
                std::snprintf(line, sizeof line, "  pic %zu bank %d w %d h %d fnv %016llx\n", p, bank, w, h,
                              static_cast<unsigned long long>(hash));
                text += line;
            }
        }
    }
    std::ofstream f(out_path, std::ios::binary);
    f << text;
    if (!f) {
        err = "cannot write " + out_path;
        return false;
    }
    return true;
}

// Startup self-test for the VFS: BUILD.TOC size and its first 16 bytes.
void log_vfs_selftest(const IFileSource& src) {
    uint64_t size = 0;
    if (!src.size("BUILD.TOC", size)) {
        log_info("vfs: BUILD.TOC not found in %s", src.describe().c_str());
        return;
    }
    unsigned char head[16] = {};
    const uint64_t n = size < 16 ? size : 16;
    src.read("BUILD.TOC", 0, head, n);
    std::string hex;
    for (uint64_t i = 0; i < n; ++i) {
        char b[4];
        std::snprintf(b, sizeof b, "%02x ", head[i]);
        hex += b;
    }
    log_info("vfs: %s: BUILD.TOC size=%llu first16=%s", src.describe().c_str(),
             static_cast<unsigned long long>(size), hex.c_str());
}

}  // namespace

// Save self-test (HOME, native/docs/scenes/home_cpp_port.md): invariants of the parsed save and, when the save is the
// reference save (payload 0x21E28, header word 2 = 0x4EB), its documented values. Skipped when no save is found.
bool run_save_selftest(const std::string& memcard, const std::string& game_dir) {
    saveio::SaveData s;
    std::string err;
    if (!saveio::load_save(memcard, game_dir, s, err)) {
        log_info("save selftest: SKIP (%s)", err.c_str());
        return true;
    }
    bool ok = true;
    auto check = [&](bool c, const char* what) {
        log_info("save selftest: %s %s", c ? "PASS" : "FAIL", what);
        ok = ok && c;
    };
    const saveio::HeaderStrip h = s.header_strip();
    check(s.header[2] == s.sys.size(), "payload size = header word 2");
    check(h.days >= 0 && h.days <= 999, "header days in 0..999");
    check(h.month >= 1 && h.month <= 12 && h.week >= 1 && h.week <= 4 && h.weekday >= 0 && h.weekday <= 6,
          "header month / week / weekday in range");
    check(s.nick_word(0) <= 0xFF && s.nick_word(1) <= 0xFF, "nickname words are bytes");
    const saveio::SaveData z = saveio::SaveData::zeroed();
    const saveio::HeaderStrip zh = z.header_strip();
    check(!z.usable() && zh.days == 0 && zh.month == 1 && zh.week == 1 && zh.weekday == 0 && z.car_model() == 0,
          "zeroed fallback: unusable, header 0 / 1 / 1 / 0, model 0");
    if (s.header[2] == 0x21E28 && s.header[3] == 0x4EB) {
        check(s.usable() && s.days() == 140 && s.night() && s.fan() == 2391 && s.cp_k() == 963498 && s.car_model() == 247,
              "reference save: days 140, night, FAN 2391, CP 963498 (k), car 247");
    }
    log_info("save selftest: %s", ok ? "PASS" : "FAIL");
    return ok;
}

// --dump-save: the HOME fields of the read-only memory-card save (kaido_save.py --dump), then exit.
bool run_dump_save(const Options& opt, const std::string& game_dir) {
    saveio::SaveData s;
    std::string err;
    if (!saveio::load_save(opt.memcard, game_dir, s, err)) {
        log_error("save: %s", err.c_str());
        return false;
    }
    const saveio::HeaderStrip h = s.header_strip();
    log_info("file       : %s", s.path.c_str());
    log_info("header     : 0x%x 0x%x payload=0x%x 0x%x", s.header[0], s.header[1], s.header[2], s.header[3]);
    log_info("usable     : %d  sys+4 = %u  sys+0xCD4 = 0x%x -> %d icons", s.usable() ? 1 : 0, s.u32(4), s.u32(0xCD4),
             s.eight_icons() ? 8 : 7);
    log_info("nickname   : words %d, %d (messages 0x%X, 0x%X)", s.nick_word(0), s.nick_word(1), 0x650 + s.nick_word(0),
             0x688 + s.nick_word(1));
    log_info("days       : %d  (header %d, month %d, week %d, weekday %d)  night = %d  weather = %d", s.days(), h.days,
             h.month, h.week, h.weekday, s.night() ? 1 : 0, s.weather());
    log_info("CP         : %d,000 CP (sys+0xD70 = %d)", s.cp_k(), s.cp_k());
    log_info("FAN        : %u", s.fan());
    log_info("car        : model id %d (short msg 0x%X, full msg 0x%X)", s.car_model(), 0x142 + s.car_model(),
             0x16 + s.car_model());
    return true;
}

// Runs without a player: their window opens behind all others and does not take the focus.
static bool automated(const Options& o) { return o.fixed_step || o.input_script_set; }

static void toggle_fullscreen(SDL_Window* window) {
    const bool on = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0;
    if (!SDL_SetWindowFullscreen(window, on)) {   // borderless, at the resolution of the desktop
        log_error("fullscreen: %s", SDL_GetError());
        return;
    }
    if (on) SDL_HideCursor();
    else SDL_ShowCursor();
}

// Opens the window and starts the renderer. On failure, both are closed again and err is set.
static bool start_renderer(App& app, std::string& err) {
    app.renderer = create_renderer();
    app.window = SDL_CreateWindow("KAIDO native", kWindowW, kWindowH,
                                  SDL_WINDOW_RESIZABLE | (automated(app.opt) ? SDL_WINDOW_HIDDEN : 0) |
                                      app.renderer->window_flags(app.opt.driver.c_str()));
    if (!app.window) {
        err = std::string("SDL_CreateWindow failed: ") + SDL_GetError();
        app.renderer.reset();
        return false;
    }
    if (automated(app.opt)) {
#if defined(_WIN32)
        // HWND_BOTTOM, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE | SWP_SHOWWINDOW
        void* hwnd = SDL_GetPointerProperty(SDL_GetWindowProperties(app.window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
        SetWindowPos(hwnd, reinterpret_cast<void*>(1), 0, 0, 0, 0, 0x0001u | 0x0002u | 0x0010u | 0x0040u);
#else
        SDL_ShowWindow(app.window);
#endif
    }
    if (!app.renderer->init(app.window, app.opt.fixed_step, app.opt.driver.c_str(), app.opt.prefer_low_power, err)) {
        app.renderer->shutdown();
        app.renderer.reset();
        SDL_DestroyWindow(app.window);
        app.window = nullptr;
        return false;
    }
    app.renderer->set_render_scale(app.opt.render_scale >= 0 ? app.opt.render_scale : automated(app.opt) ? 1 : 0);
    for (int i = 0; i < static_cast<int>(AntiAliasing::kCount); ++i)
        if (app.opt.aa == aa_name(static_cast<AntiAliasing>(i))) app.renderer->set_anti_aliasing(static_cast<AntiAliasing>(i));
    if (app.opt.fullscreen) toggle_fullscreen(app.window);
    return true;
}

// --check-day FILE...: compares game::advance_day (and optionally game::home_events) against a DAY1 dump.
// File format: 'DAY1', u32 rng_before, u32 rng_after, 12 bytes, sys_before (0x21E24), sys_after (0x21E24).
bool run_check_day(const IFileSource& game, const std::vector<std::string>& files, std::string& err) {
    game::DayTables tables;
    if (!game::load_day_tables(game, tables, err)) return false;

    constexpr size_t kDumpSys = 0x21E24;
    constexpr size_t kFullSys = 0x21E28;
    constexpr size_t kHeader = 24;
    bool all_ok = true;

    auto report = [&](const std::string& label, int k, const std::vector<uint8_t>& got, const uint8_t* want) {
        size_t diff = 0;
        std::vector<size_t> first;
        for (size_t i = 0; i < kDumpSys; ++i) {
            if (got[i] != want[i]) {
                if (first.size() < 20) first.push_back(i);
                ++diff;
            }
        }
        std::printf("%s k=%d differing=%zu\n", label.c_str(), k, diff);
        for (size_t off : first) {
            std::printf("  0x%05zx: got 0x%02x want 0x%02x\n", off, got[off], want[off]);
        }
        if (k < 0 || diff != 0) all_ok = false;
    };

    for (const std::string& path : files) {
        if (path.rfind("new:", 0) == 0) {   // new:FILE = NEW GAME with the default name against a payload after it
            std::ifstream nf(path.substr(4), std::ios::binary);
            const std::vector<uint8_t> want((std::istreambuf_iterator<char>(nf)), std::istreambuf_iterator<char>());
            game::NameCells name;
            const game::NameCell typed[] = {{0, 10}, {4, 11}, {3, 6}, {2, 0}, {3, 4}, {3, 1}};
            std::copy(std::begin(typed), std::end(typed), name.begin());
            saveio::SaveData save;
            uint32_t rng = 1;
            game::start_new_game(save, name, false, rng, game);
            for (size_t i = 0; i < want.size() && i < save.sys.size(); ++i)
                if (want[i] != save.sys[i]) std::printf("0x%zX %02X %02X\n", i, save.sys[i], want[i]);
            continue;
        }
        std::ifstream f(path, std::ios::binary);
        if (!f) {
            std::printf("%s error=cannot open\n", path.c_str());
            all_ok = false;
            continue;
        }
        std::vector<uint8_t> buf((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (buf.size() < kHeader + 2 * kDumpSys || std::memcmp(buf.data(), "DAY1", 4) != 0) {
            std::printf("%s error=bad format\n", path.c_str());
            all_ok = false;
            continue;
        }
        auto rd32 = [&](size_t off) {
            return static_cast<uint32_t>(buf[off]) | (static_cast<uint32_t>(buf[off + 1]) << 8) |
                   (static_cast<uint32_t>(buf[off + 2]) << 16) | (static_cast<uint32_t>(buf[off + 3]) << 24);
        };
        const uint32_t rng_before = rd32(4);
        const uint32_t rng_after = rd32(8);
        const uint8_t* before = buf.data() + kHeader;
        const uint8_t* after = buf.data() + kHeader + kDumpSys;

        uint32_t seed = rng_before;
        int found_k = -1;
        std::vector<uint8_t> sys(kFullSys, 0);
        std::vector<uint8_t> first_sys(kFullSys, 0);
        for (int k = 0; k <= 600; ++k) {
            std::memcpy(sys.data(), before, kDumpSys);
            std::memset(sys.data() + kDumpSys, 0, kFullSys - kDumpSys);
            uint32_t rng = seed;
            game::advance_day(sys, rng, tables);
            if (k == 0) first_sys = sys;
            if (rng == rng_after) {
                found_k = k;
                break;
            }
            seed = seed * 0x41C64E6Du + 0x3039u;
        }
        const std::vector<uint8_t>& base_got = found_k >= 0 ? sys : first_sys;
        report(path, found_k, base_got, after);
        if (after[0xD14] == 0) {
            std::vector<uint8_t> with_ev = base_got;
            game::home_events(with_ev, tables);
            report(path + " +home_events", found_k, with_ev, after);
        }
    }
    return all_ok;
}

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
    auto* app = new App();
    *appstate = app;

    {
        bool check_day = false;
        std::string game_arg;
        std::vector<std::string> check_files;
        for (int i = 1; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "--check-day") {
                check_day = true;
            } else if (a == "--game" && i + 1 < argc) {
                game_arg = argv[++i];
            } else if (check_day) {
                check_files.push_back(a);
            }
        }
        if (check_day) {
            std::string err;
            const std::string game_path = game_arg.empty() ? find_default_game_folder() : game_arg;
            auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
            if (!game || check_files.empty()) {
                std::printf("check-day error=%s\n", err.empty() ? "missing game folder or files" : err.c_str());
                return SDL_APP_FAILURE;
            }
            const bool ok = run_check_day(*game, check_files, err);
            if (!err.empty()) {
                std::printf("check-day error=%s\n", err.c_str());
                return SDL_APP_FAILURE;
            }
            return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
        }
    }

    std::string err;
    if (!parse_options(argc, argv, app->opt, err)) {
        log_error("%s\n%s", err.c_str(), usage_text());
        return SDL_APP_FAILURE;
    }
    if (app->opt.help) {
        log_info("%s", usage_text());
        return SDL_APP_SUCCESS;
    }
    if (app->opt.selftest_net) return net::run_selftest() ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    if (app->opt.net_ask) {
        net::VersusLink::Setup ns;
        ns.port = static_cast<uint16_t>(app->opt.net_port);
        app->link.init(ns);
        const bool ok = app->link.ask_outside();
        log_info("net: address from outside: %s", ok ? "known" : "no answer");
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    field_phase_odd() = app->opt.field_phase_odd;
    race::road_filter() = app->opt.road_filter;
    if (app->opt.selftest_mode_select) {
        const bool select_ok = modesel::run_mode_select_selftest();
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        const bool is_dir = !game_path.empty() && std::filesystem::is_directory(game_path);
        const bool save_ok = run_save_selftest(app->opt.memcard, is_dir ? game_path : std::string());
        return select_ok && save_ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    if (app->opt.ui_check) {
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
        if (!game || app->opt.dump_out.empty() || !run_ui_check(*game, app->opt.dump_out, err)) {
            log_error("ui-check: %s", err.empty() ? "no game folder found, or --out missing" : err.c_str());
            return SDL_APP_FAILURE;
        }
        return SDL_APP_SUCCESS;
    }
    if (app->opt.dump_env_b) {
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
        std::vector<uint8_t> px;
        if (!game || app->opt.dump_out.empty() || !garage::make_env_layer_b(*game, px, err)) {
            log_error("dump-env-b: %s", err.empty() ? "no game folder found, or --out missing" : err.c_str());
            return SDL_APP_FAILURE;
        }
        std::ofstream f(app->opt.dump_out, std::ios::binary);
        f.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
        if (!f) {
            log_error("dump-env-b: cannot write %s", app->opt.dump_out.c_str());
            return SDL_APP_FAILURE;
        }
        return SDL_APP_SUCCESS;
    }
    if (app->opt.dump_save) {
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        const bool is_dir = !game_path.empty() && std::filesystem::is_directory(game_path);
        return run_dump_save(app->opt, is_dir ? game_path : std::string()) ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    if (app->opt.selftest_save_write) {   // only into a folder given with --memcard DIR --memcard-write, never the game folder's mc0
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        const bool is_dir = !game_path.empty() && std::filesystem::is_directory(game_path);
        auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
        saveio::SaveData save;
        std::string backup;
        const std::string root = app->opt.memcard.empty() ? std::string() : saveio::save_root(app->opt.memcard, app->opt.memcard_write, {});
        const bool ok = game && saveio::load_save(app->opt.memcard, is_dir ? game_path : std::string(), save, err) &&
                        saveio::write_save(root, *game, save, backup, err);
        log_info("save write selftest: %s %s backup=%s", ok ? "OK" : "FAILED", err.c_str(), backup.c_str());
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    if (app->opt.selftest_model >= 0 || app->opt.selftest_car) {  // model decoder self-test: JSON, no window
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        const bool is_dir = !game_path.empty() && std::filesystem::is_directory(game_path);
        auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
        std::string json;
        bool ok = game != nullptr;
        if (!game) {
            err = err.empty() ? "no game folder found" : err;
        } else if (app->opt.selftest_model >= 0) {
            ok = model_selftest_json(*game, static_cast<size_t>(app->opt.selftest_model), json, err);
        } else {
            ok = car_selftest_json(*game, app->opt.car_id >= 0, static_cast<uint32_t>(app->opt.car_id),
                                   app->opt.memcard, is_dir ? game_path : std::string(), json, err);
        }
        if (!ok) {
            log_error("selftest: %s", err.c_str());
            return SDL_APP_FAILURE;
        }
        if (!app->opt.dump_out.empty()) {
            std::ofstream f(app->opt.dump_out, std::ios::binary);
            f << json;
            if (!f) {
                log_error("selftest: cannot write %s", app->opt.dump_out.c_str());
                return SDL_APP_FAILURE;
            }
        } else {
            std::fputs(json.c_str(), stdout);
        }
        return SDL_APP_SUCCESS;
    }
    if (app->opt.dump_entry >= 0 || app->opt.dump_tim2 >= 0) {
        std::string game_path = app->opt.game_path.empty() ? find_default_game_folder() : app->opt.game_path;
        auto game = game_path.empty() ? nullptr : open_game_source(game_path, err);
        if (!game || !run_dump(*game, app->opt, err)) {
            log_error("dump: %s", err.empty() ? "no game folder found" : err.c_str());
            return SDL_APP_FAILURE;
        }
        return SDL_APP_SUCCESS;
    }

    // Live runs render at 60 fps even on a higher-refresh display (vsync alone would give the refresh
    // rate). Fixed-step runs are not paced: they render as fast as they can, one tick per frame.
    if (!app->opt.fixed_step) SDL_SetHint(SDL_HINT_MAIN_CALLBACK_RATE, "60");

    // Automated runs open behind all other windows and do not take the focus.
    if (automated(app->opt)) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");

    garage::CoursePreview::wait_for_pictures = app->opt.fixed_step;
    load_waits::film_delay = app->opt.film_delay;
    load_waits::reference = app->opt.load_waits.empty() ? automated(app->opt) : app->opt.load_waits == "on";

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        log_error("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    if (!start_renderer(*app, err)) {
        const bool vulkan = app->opt.driver == "vulkan";
        log_error("renderer: the graphics (%s) did not start: %s", vulkan ? "Vulkan" : "Direct3D 12", err.c_str());
        if (!app->opt.fixed_step) {  // automated runs must not wait for a click
            const std::string text =
                std::string("Could not start the graphics (") + (vulkan ? "Vulkan" : "Direct3D 12") + ").\n" + err +
                "\n\nUpdate the graphics driver, or start with " + (vulkan ? "--driver direct3d12" : "--driver vulkan") + "." +
                "\n\n描画を開始できませんでした。グラフィックドライバーを更新するか、" +
                (vulkan ? "--driver direct3d12" : "--driver vulkan") + " を付けて起動してください。";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "KAIDO native", text.c_str(), nullptr);
        }
        return SDL_APP_FAILURE;
    }
    log_info("renderer: GPU driver %s, offscreen %dx%d RGBA8, fixed-step=%d",
             app->renderer->driver_name(), Renderer::kTargetW, Renderer::kTargetH, app->opt.fixed_step ? 1 : 0);
    {
        // Window title names the rendering path so it is never confused with the emulated runner.
        const std::string title =
            std::string("KAIDO native [native port, no emulation | NVRHI / ") + app->renderer->api_name() + "]";
        SDL_SetWindowTitle(app->window, title.c_str());
    }
    app->show_fps = app->opt.show_fps;

    // Pad input: a script replaces live input entirely, so scripted runs do not depend on the keyboard or pads.
    if (app->opt.input_script_set) {
        const size_t n = app->script.parse(app->opt.input_script);
        log_info("input: script with %zu entries (tick n = oracle vsync n%+d, script time vsync/60)", n,
                 app->opt.input_vsync_offset);
        app->script2.parse(app->opt.input_script2);
    } else {
        app->live.init();
    }

    std::string game_path = app->opt.game_path;
    if (game_path.empty()) game_path = find_default_game_folder();
    if (game_path.empty()) {
        log_info("game: no game folder found (looked for game\\BUILD.TOC); continuing without game data");
    } else {
        app->game = open_game_source(game_path, err);
        if (!app->game) {
            log_error("game: %s", err.c_str());
            return SDL_APP_FAILURE;
        }
        log_vfs_selftest(*app->game);
    }

    if (app->opt.scene == "test") {
        app->scene = std::make_unique<TestScene>();
    } else if (app->opt.dev_race) {
        if (!app->game) {
            log_error("dev-race: needs the game data (--game <folder>, or a game folder near the working directory)");
            return SDL_APP_FAILURE;
        }
        app->scene = std::make_unique<race::RaceScene>(*app->game, app->opt.dev_race_raw, app->opt.memcard,
                                                           std::filesystem::is_directory(game_path) ? game_path : std::string());
    } else if (app->opt.dev_garage3d) {
        if (!app->game) {
            log_error("dev-garage3d: needs the game data (--game <folder>, or a game folder near the working directory)");
            return SDL_APP_FAILURE;
        }
        const std::string game_dir = std::filesystem::is_directory(game_path) ? game_path : std::string();
        auto dev = std::make_unique<DevGarage3DScene>(*app->game, app->opt.memcard, game_dir);
        garage::GarageScene::DevPin pin;
        pin.turntable_n = app->opt.dev_garage3d_n;
        pin.stages = static_cast<unsigned>(app->opt.dev_garage3d_stages);
        pin.ui = app->opt.dev_garage3d_ui;
        dev->set_pin(pin);
        dev->set_car(app->opt.dev_car);
        dev->set_dump_xform(app->opt.dump_xform);
        app->scene = std::move(dev);
    } else {
        if (!app->game) {
            log_error("scene boot: needs the game data (--game <folder>, or a game folder near the working directory)");
            return SDL_APP_FAILURE;
        }
        FlowOptions flow;
        flow.enabled = app->opt.enable_mode_select;
        flow.log_events = app->opt.log_scene;
        flow.memcard = app->opt.memcard;
        flow.memcard_write = app->opt.memcard_write || (app->opt.memcard.empty() && !automated(app->opt));   // a scripted run never writes the player's save
        flow.game_dir = std::filesystem::is_directory(game_path) ? game_path : std::string();
        flow.input_vsync_offset = app->opt.input_vsync_offset;
        flow.log_phys = app->opt.log_phys;
        flow.dev_car = app->opt.dev_car;
        flow.dev_battle = app->opt.dev_battle;
        flow.fixed_step = app->opt.fixed_step;
        auto scene = std::make_unique<MainScene>(*app->game, flow);
        net::VersusLink::Setup ns;
        ns.game = app->game.get();
        ns.program = argv[0];
        if (const char* base = SDL_GetBasePath()) ns.program = std::string(base) + std::filesystem::path(argv[0]).filename().string();
        if (std::error_code ec; !std::filesystem::exists(ns.program, ec)) ns.program += ".exe";   // started by its name without the ending
        ns.port = static_cast<uint16_t>(app->opt.net_port);
        ns.local_only = app->opt.net_local;
        ns.quiet = !app->opt.net_keys.empty();
        std::sscanf(app->opt.net_trouble.c_str(), "%d,%d,%d", &ns.trouble.delay_ms, &ns.trouble.jitter_ms, &ns.trouble.loss_percent);
        app->link.init(ns);
        scene->set_link(&app->link);
        app->main_scene = scene.get();
        app->scene = std::move(scene);
        net::Endpoint at;
        if (!app->opt.net_join.empty() && !net::parse_endpoint(app->opt.net_join, at)) {
            log_error("net: --net-join needs a numeric address, not %s", app->opt.net_join.c_str());
            return SDL_APP_FAILURE;
        }
        if ((app->opt.net_host && !app->link.start_host(app->opt.net_session, err)) || (!app->opt.net_join.empty() && !app->link.start_join(app->opt.net_session, {at}, err))) {
            log_error("net: %s", err.c_str());
            return SDL_APP_FAILURE;
        }
    }
    if (app->game) {
        // Sound: live runs play it; fixed-step runs only with --audio. --no-audio always turns the device off.
        audio::SoundOptions so;
        so.device = !app->opt.no_audio && (!app->opt.fixed_step || app->opt.audio);
        so.fixed_step = app->opt.fixed_step;
        so.dump = app->opt.audio_dump;
        so.log = app->opt.log_scene;
        if (!audio::sound().open(*app->game, so, err)) {
            log_error("sound: %s (running without sound)", err.c_str());
            err.clear();
        }
    }
    if (!app->scene->load(*app->renderer, err)) {
        log_error("scene: %s", err.c_str());
        return SDL_APP_FAILURE;
    }

    if (!app->opt.capture_dir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(app->opt.capture_dir, ec);
        if (ec) {
            log_error("capture dir %s: %s", app->opt.capture_dir.c_str(), ec.message().c_str());
            return SDL_APP_FAILURE;
        }
    }

    app->run_start = app->stat_start = SDL_GetTicksNS();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
    auto* app = static_cast<App*>(appstate);

    const uint64_t now = SDL_GetTicksNS();
    app->link.poll(now);
    int due = app->clock.advance(now, app->opt.fixed_step);
    if (!app->link.racing()) due *= app->opt.net_fast;   // tests of the race: the way through the menus takes less time
    for (int i = 0; i < due; ++i) {
        // Pad state of this tick (tick index = app->ticks, the first tick is 0).
        const PadInput raw = app->opt.input_script_set ? app->script.at_tick(app->ticks + static_cast<uint64_t>(app->opt.input_vsync_offset)) : app->live.sample();
        PadFrame both[2];
        const bool net_race = app->link.racing();
        if (net_race && !app->link.frames(raw, now, app->ticks, both)) break;   // the pad of the other player is not there yet
        const PadFrame pad = net_race ? both[0] : app->pad_tracker.advance(app->ticks, raw);
        if (app->opt.input_log && pad.pressed != app->logged_mask) {
            log_info("input: tick %llu t=%.4fs mask=0x%04x (%s)", static_cast<unsigned long long>(pad.tick),
                     static_cast<double>(pad.tick) / 60.0, pad.pressed, pad_mask_names(pad.pressed).c_str());
            app->logged_mask = pad.pressed;
        }
        app->scene->set_pad(pad);
        const bool scripted = app->opt.input_script_set;
        if (net_race) app->scene->set_second_pad(both[1], true);
        else app->scene->set_second_pad(
            app->pad2_tracker.advance(app->ticks, scripted ? app->script2.at_tick(app->ticks + static_cast<uint64_t>(app->opt.input_vsync_offset)) : app->live.sample_second()),
            app->link.connected() || (scripted ? !app->opt.input_script2.empty() : app->live.second_connected()));
        app->scene->tick();
        if (net_race && app->main_scene) {
            const uint32_t h = app->main_scene->net_state_hash();
            app->link.ticked(h);
            if (app->opt.net_log) log_info("nethash %08x", h);
        }
        audio::sound().tick();
        // Only for a person who plays: automated runs never touch the pad, and a window in the background does not get its input.
        if (!app->opt.fixed_step && !app->opt.input_script_set)
        {
            const bool focus = SDL_GetKeyboardFocus() != nullptr;
            app->live.set_vibration(focus ? app->scene->vibration() : uint8_t{0});
            app->live.set_vibration_second(focus ? app->scene->vibration2() : uint8_t{0});
        }
        if (!app->opt.net_keys.empty() && ("," + app->opt.net_keys + ",").find("," + std::to_string(app->ticks) + ",") != std::string::npos) app->link.key();
        ++app->ticks;
        ++app->stat_ticks;
    }

    // FPS overlay text, refreshed every 0.5 s by the counter. It is drawn on the window only (see Renderer).
    app->fps.frame(now);
    {
        char line1[64];
        if (app->fps.value()) {
            std::snprintf(line1, sizeof line1, "%.1f FPS  %.1f ms", app->fps.fps(), app->fps.frame_ms());
        } else {
            std::snprintf(line1, sizeof line1, "-- FPS  -- ms");
        }
        const int scale = app->renderer->render_scale();
        char line2[64];
        std::snprintf(line2, sizeof line2, "%s  %dx%d%s  AA %s", app->renderer->api_name(), Renderer::kTargetW * scale, Renderer::kTargetH * scale,
                      app->renderer->render_scale_setting() == 0 ? " auto" : "", aa_name(app->renderer->anti_aliasing()));
        const std::string net = app->link.status(now);
        app->renderer->set_overlay(app->show_fps || !net.empty(), net.empty() ? line1 : net, app->show_fps ? line2 : "");
    }

    SpriteBatch batch;
    GsBatch gs;
    app->scene->draw(batch);
    app->scene->draw_gs(gs);

    const bool want_capture = !app->opt.capture_dir.empty() && app->frames >= app->opt.capture_from;
    std::string err;
    MoviePass movie;
    app->scene->movie(movie);
    if (!app->renderer->render(batch, gs, movie.active ? &movie : nullptr, app->scene->model_pass(),
                               want_capture ? &app->capture : nullptr, err)) {
        log_error("render: %s", err.c_str());
        return SDL_APP_FAILURE;
    }
    if (want_capture) {
        char name[64];
        std::snprintf(name, sizeof name, "frame_%06llu.ppm", static_cast<unsigned long long>(app->frames));
        const std::filesystem::path path = std::filesystem::path(app->opt.capture_dir) / name;
        if (!write_ppm(path.string(), app->capture, Renderer::kTargetW * app->renderer->render_scale(),
                       Renderer::kTargetH * app->renderer->render_scale())) {
            log_error("cannot write %s", path.string().c_str());
            return SDL_APP_FAILURE;
        }
    }
    ++app->frames;
    ++app->stat_frames;
    if (app->stat_last != 0) app->stat_worst = std::max<uint64_t>(app->stat_worst, now - app->stat_last);
    app->stat_last = now;

    if (app->opt.stats && now - app->stat_start >= 1000000000ull) {
        const double secs = static_cast<double>(now - app->stat_start) / 1e9;
        log_info("stats: fps=%.2f ticks/s=%.2f worst=%.1f ms (frames=%llu ticks=%llu)", app->stat_frames / secs,
                 app->stat_ticks / secs, static_cast<double>(app->stat_worst) / 1e6, static_cast<unsigned long long>(app->frames),
                 static_cast<unsigned long long>(app->ticks));
        app->stat_start = now;
        app->stat_frames = 0;
        app->stat_ticks = 0;
        app->stat_worst = 0;
    }

    if (app->opt.frames > 0 && app->frames >= app->opt.frames) {
        const double secs = static_cast<double>(now - app->run_start) / 1e9;
        if (app->opt.stats) {
            log_info("summary: %llu frames, %llu ticks in %.2f s (avg fps=%.2f, ticks/s=%.2f)",
                     static_cast<unsigned long long>(app->frames), static_cast<unsigned long long>(app->ticks),
                     secs, app->frames / secs, app->ticks / secs);
        }
        return SDL_APP_SUCCESS;
    }
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* event) {
    auto* app = static_cast<App*>(appstate);
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat && app && app->window) {
        const bool alt_enter = event->key.key == SDLK_RETURN && (event->key.mod & SDL_KMOD_ALT) != 0;
        if (event->key.key == SDLK_F11 || alt_enter) {
            toggle_fullscreen(app->window);
            return SDL_APP_CONTINUE;
        }
        if (event->key.key == SDLK_F8 && app->main_scene) app->link.key();   // VS BATTLE over the network
        if (event->key.key == SDLK_F9) {   // none, FXAA, MSAA, TAA, SSAA
            const int next = (static_cast<int>(app->renderer->anti_aliasing()) + 1) % static_cast<int>(AntiAliasing::kCount);
            app->renderer->set_anti_aliasing(static_cast<AntiAliasing>(next));
        }
        if (event->key.key == SDLK_F10) {   // auto, 1, 2, ... 5
            app->renderer->set_render_scale((app->renderer->render_scale_setting() + 1) % (Renderer::kMaxScale + 1));
        }
    }
    if (app) app->live.handle_event(*event);
    if (event->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_ESCAPE) return SDL_APP_SUCCESS;
    if (event->type == SDL_EVENT_KEY_DOWN && event->key.key == SDLK_F3 && !event->key.repeat && app) {
        app->show_fps = !app->show_fps;
    }
    return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult result) {
    (void)result;
    auto* app = static_cast<App*>(appstate);
    if (!app) return;
    audio::sound().close();
    if (app->scene && app->opt.stats) app->scene->report();
    app->link.leave();
    if (app->scene && app->renderer) app->scene->unload(*app->renderer);
    app->live.shutdown();
    if (app->renderer) app->renderer->shutdown();
    if (app->window) SDL_DestroyWindow(app->window);
    delete app;
}
