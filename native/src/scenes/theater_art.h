#pragma once
// 2D art of KAIDO THEATER (theater_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/theater_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace theater {

class TheaterArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // The whole screen of label L with its fades; black outside of its time.
    static void draw(const home::HomeArt& kit, int64_t L, const Theater& v, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v);
    static void films(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v);
    static void list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Theater& v);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace theater
