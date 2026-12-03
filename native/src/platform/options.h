#pragma once
#include <cstdint>
#include <string>

// Command line: kaido_native.exe [--game <folder-or-iso>] [--frames N] [--capture-dir DIR]
//                                [--fixed-step] [--stats] [--driver <sdl gpu driver name>]
//                                [--scene boot|test] [--show-fps]
struct Options {
    std::string game_path;    // folder or ISO image; empty = search for a game folder
    uint64_t frames = 0;      // quit after this many rendered frames; 0 = run until closed
    std::string capture_dir;  // write the 640x448 target of every frame as PPM; empty = off
    bool fixed_step = false;  // one logic tick per rendered frame, no vsync wait
    bool stats = false;       // print fps and tick rate once per second
    bool show_fps = false;    // --show-fps: FPS overlay on the window (F3 toggles it at run time)
    std::string driver;       // optional SDL_GPU driver name (e.g. "direct3d12")
    std::string scene = "boot";  // "boot" (default) or "test"
    // Hidden developer options (unit checks against native/tools/kaido_extract.py): write the
    // unpacked bytes of TOC entry dump_entry, or the RGBA8 of its first TIM2 picture, to dump_out.
    int64_t dump_entry = -1;
    int64_t dump_tim2 = -1;
    std::string dump_out;
    bool ui_check = false;    // write the UI package check (counts, decoded picture hashes) to dump_out
    // Movie audio: live runs play it; fixed-step runs do not unless --audio. --no-audio turns it off always.
    bool audio = false;       // --audio: open the playback device in fixed-step runs
    bool no_audio = false;    // --no-audio
    std::string audio_dump;   // --audio-dump FILE.wav: the frames pushed to the audio stream, as WAV
    bool help = false;
};

// Returns false and sets err on a bad command line.
bool parse_options(int argc, char** argv, Options& out, std::string& err);
const char* usage_text();
