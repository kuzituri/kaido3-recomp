#include "platform/options.h"

#include <algorithm>
#include <cstdlib>

bool parse_options(int argc, char** argv, Options& out, std::string& err) {
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](std::string& dst) -> bool {
            if (i + 1 >= argc) {
                err = "missing value after " + a;
                return false;
            }
            dst = argv[++i];
            return true;
        };
        if (a == "--game") {
            if (!next(out.game_path)) return false;
        } else if (a == "--frames") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            out.frames = std::strtoull(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0') {
                err = "bad --frames value: " + v;
                return false;
            }
        } else if (a == "--capture-dir") {
            if (!next(out.capture_dir)) return false;
        } else if (a == "--capture-from") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            out.capture_from = std::strtoull(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0') {
                err = "bad --capture-from value: " + v;
                return false;
            }
        } else if (a == "--fixed-step") {
            out.fixed_step = true;
        } else if (a == "--load-waits") {
            if (!next(out.load_waits)) return false;
            if (out.load_waits != "on" && out.load_waits != "off") {
                err = "--load-waits must be on or off, not '" + out.load_waits + "'";
                return false;
            }
        } else if (a == "--film-delay") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            out.film_delay = static_cast<int>(std::strtol(v.c_str(), &end, 10));
            if (v.empty() || *end != '\0') {
                err = "bad --film-delay value: " + v;
                return false;
            }
        } else if (a == "--stats") {
            out.stats = true;
        } else if (a == "--show-fps") {
            out.show_fps = true;
        } else if (a == "--fullscreen") {
            out.fullscreen = true;
        } else if (a == "--aa") {
            if (!next(out.aa)) return false;
            if (out.aa != "none" && out.aa != "fxaa" && out.aa != "msaa" && out.aa != "taa" && out.aa != "ssaa") {
                err = "--aa must be none, fxaa, msaa, taa or ssaa, not '" + out.aa + "'";
                return false;
            }
        } else if (a == "--render-scale") {
            std::string v;
            if (!next(v)) return false;
            if (v == "auto") {
                out.render_scale = 0;
            } else if (v.size() == 1 && v[0] >= '1' && v[0] <= '5') {
                out.render_scale = v[0] - '0';
            } else {
                err = "--render-scale must be auto or 1 to 5, not '" + v + "'";
                return false;
            }
        } else if (a == "--driver") {
            if (!next(out.driver)) return false;
            if (out.driver != "direct3d12" && out.driver != "vulkan") {
                err = "--driver must be direct3d12 or vulkan, not '" + out.driver + "'";
                return false;
            }
        } else if (a == "--prefer-low-power") {
            out.prefer_low_power = true;
        } else if (a == "--scene") {
            if (!next(out.scene)) return false;
            if (out.scene != "boot" && out.scene != "test") {
                err = "bad --scene value: " + out.scene;
                return false;
            }
        } else if (a == "--dump-entry" || a == "--dump-tim2") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            const long long n = std::strtoll(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0' || n < 0) {
                err = "bad " + a + " value: " + v;
                return false;
            }
            (a == "--dump-entry" ? out.dump_entry : out.dump_tim2) = n;
        } else if (a == "--ui-check") {
            out.ui_check = true;
        } else if (a == "--dump-env-b") {
            out.dump_env_b = true;
        } else if (a == "--out") {
            if (!next(out.dump_out)) return false;
        } else if (a == "--audio") {
            out.audio = true;
        } else if (a == "--no-audio") {
            out.no_audio = true;
        } else if (a == "--audio-dump") {
            if (!next(out.audio_dump)) return false;
        } else if (a == "--input-script") {
            if (!next(out.input_script)) return false;
            out.input_script_set = true;
        } else if (a == "--net-host") {
            out.net_host = true;
        } else if (a == "--net-join") {
            if (!next(out.net_join)) return false;
        } else if (a == "--net-session" || a == "--net-port") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            const unsigned long long n = std::strtoull(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0' || n == 0 || (a == "--net-port" && n > 65535)) {
                err = "bad " + a + " value: " + v;
                return false;
            }
            if (a == "--net-port") out.net_port = static_cast<int>(n);
            else out.net_session = n;
        } else if (a == "--net-local") {
            out.net_local = true;
        } else if (a == "--net-trouble") {
            if (!next(out.net_trouble)) return false;
        } else if (a == "--net-fast") {
            std::string v;
            if (!next(v)) return false;
            out.net_fast = std::clamp(std::atoi(v.c_str()), 1, 16);
        } else if (a == "--net-keys") {
            if (!next(out.net_keys)) return false;
        } else if (a == "--net-ask") {
            out.net_ask = true;
        } else if (a == "--net-log") {
            out.net_log = true;
        } else if (a == "--selftest-net") {
            out.selftest_net = true;
        } else if (a == "--input-script-2") {
            if (!next(out.input_script2)) return false;
        } else if (a == "--input-vsync-offset") {
            std::string v;
            if (!next(v)) return false;
            out.input_vsync_offset = std::atoi(v.c_str());
        } else if (a == "--input-log") {
            out.input_log = true;
        } else if (a == "--enable-mode-select") {
            out.enable_mode_select = true;  // default; kept for old command lines
        } else if (a == "--disable-mode-select") {
            out.enable_mode_select = false;
        } else if (a == "--log-scene") {
            out.log_scene = true;
        } else if (a == "--selftest-mode-select") {
            out.selftest_mode_select = true;
        } else if (a == "--memcard-write") {
            out.memcard_write = true;
        } else if (a == "--selftest-save-write") {
            out.selftest_save_write = true;
        } else if (a == "--memcard") {
            if (!next(out.memcard)) return false;
        } else if (a == "--dump-save") {
            out.dump_save = true;
        } else if (a == "--selftest-model" || a == "--car-id") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            const long long n = std::strtoll(v.c_str(), &end, 10);
            if (v.empty() || *end != '\0' || n < 0) {
                err = "bad " + a + " value: " + v;
                return false;
            }
            (a == "--selftest-model" ? out.selftest_model : out.car_id) = n;
        } else if (a == "--selftest-car") {
            out.selftest_car = true;
        } else if (a == "--dev-garage3d") {
            out.dev_garage3d = true;
        } else if (a == "--dev-garage3d-n" || a == "--dev-garage3d-stages" || a == "--dev-garage3d-ui" ||
                   a == "--dev-car") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            if (v.empty() || *end != 0) {
                err = "bad " + a + " value: " + v;
                return false;
            }
            if (a == "--dev-garage3d-n") out.dev_garage3d_n = static_cast<int>(n);
            else if (a == "--dev-garage3d-stages") out.dev_garage3d_stages = static_cast<int>(n);
            else if (a == "--dev-car") out.dev_car = static_cast<int>(n);
            else out.dev_garage3d_ui = n != 0;
        } else if (a == "--dev-race") {
            out.dev_race = true;
        } else if (a == "--dev-race-raw") {
            out.dev_race = true;
            out.dev_race_raw = true;
        } else if (a == "--dump-xform") {
            if (!next(out.dump_xform)) return false;
        } else if (a == "--field-phase-odd") {
            out.field_phase_odd = true;
        } else if (a == "--road-filter") {
            out.road_filter = true;
        } else if (a == "--dev-battle") {
            std::string v;
            if (!next(v)) return false;
            char* end = nullptr;
            const long n = std::strtol(v.c_str(), &end, 10);
            if (v.empty() || *end != 0 || n < 0) {
                err = "bad --dev-battle value: " + v;
                return false;
            }
            out.dev_battle = static_cast<int>(n);
        } else if (a == "--log-phys") {
            if (!next(out.log_phys)) return false;
        } else if (a == "--help" || a == "-h") {
            out.help = true;
        } else {
            err = "unknown argument: " + a;
            return false;
        }
    }
    return true;
}

const char* usage_text() {
    return "usage: kaido_native [--game <folder-or-iso>] [--frames N] [--capture-dir DIR]\n"
           "                    [--fixed-step] [--load-waits on|off] [--film-delay N] [--stats] [--driver direct3d12|vulkan] [--prefer-low-power] [--scene boot|test]\n"
           "                    [--fullscreen] [--render-scale auto|1|2|3|4|5] [--aa none|fxaa|msaa|taa|ssaa]\n"
           "                    [--audio | --no-audio] [--audio-dump FILE.wav]\n"
           "                    [--input-script SCRIPT] [--input-vsync-offset N] [--input-log]\n"
           "                    [--net-host | --net-join ADDRESS[:PORT]] [--net-port N] [--net-ask] [--selftest-net]\n"
           "                    [--disable-mode-select] [--log-scene] [--selftest-mode-select]\n"
           "                    [--selftest-model TOC | --selftest-car [--car-id N]] [--memcard DIR [--memcard-write]] [--out FILE]\n"
           "                    [--selftest-save-write]\n"
           "                    [--road-filter] [--field-phase-odd] [--log-phys FILE] [--dev-battle RIVAL_ID] [--dev-garage3d [--dev-garage3d-n N] [--dev-garage3d-stages MASK] [--dev-garage3d-ui 0|1] [--dump-xform FILE]] [--dev-car N]\n                    [--dev-race | --dev-race-raw]\n";
}
