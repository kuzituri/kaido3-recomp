#include "platform/options.h"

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
        } else if (a == "--stats") {
            out.stats = true;
        } else if (a == "--show-fps") {
            out.show_fps = true;
        } else if (a == "--driver") {
            if (!next(out.driver)) return false;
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
        } else if (a == "--memcard") {
            if (!next(out.memcard)) return false;
        } else if (a == "--dump-save") {
            out.dump_save = true;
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
           "                    [--fixed-step] [--stats] [--driver NAME] [--scene boot|test]\n"
           "                    [--audio | --no-audio] [--audio-dump FILE.wav]\n"
           "                    [--input-script SCRIPT] [--input-vsync-offset N] [--input-log]\n"
           "                    [--disable-mode-select] [--log-scene] [--selftest-mode-select]\n";
}
