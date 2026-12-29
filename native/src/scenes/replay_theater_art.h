#pragma once
// 2D art of REPLAY THEATER (replay_theater_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/replay_theater_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace theater {

class ReplayTheaterArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // The whole screen of label L with its fades; black outside of its time.
    static void draw(const home::HomeArt& kit, int64_t L, const ReplayTheater& v, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v);
    static void panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v);
    static void list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v);
    static void race(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplayTheater& v, const replayio::Preview& r);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace theater
