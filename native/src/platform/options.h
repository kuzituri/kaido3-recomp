#pragma once
#include <cstdint>
#include <string>

// Command line: kaido_native.exe [--game <folder-or-iso>] [--frames N] [--capture-dir DIR]
//                                [--fixed-step] [--stats] [--driver <sdl gpu driver name>]
struct Options {
    std::string game_path;    // folder or ISO image; empty = search for a game folder
    uint64_t frames = 0;      // quit after this many rendered frames; 0 = run until closed
    std::string capture_dir;  // write the 640x448 target of every frame as PPM; empty = off
    bool fixed_step = false;  // one logic tick per rendered frame, no vsync wait
    bool stats = false;       // print fps and tick rate once per second
    std::string driver;       // optional SDL_GPU driver name (e.g. "direct3d12")
    bool help = false;
};

// Returns false and sets err on a bad command line.
bool parse_options(int argc, char** argv, Options& out, std::string& err);
const char* usage_text();
