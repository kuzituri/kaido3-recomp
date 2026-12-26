#pragma once
// 2D art of BODY COLOR CHANGE (screen 6, native/docs/scenes/body_color.md), drawn with the HOME kit and shared helpers.
#include <cstdint>
#include <string>
#include <vector>

#include "game/dealer.h"
#include "render/renderer.h"
#include "scenes/body_color_state.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace bodycolor {

class BodyColorArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Whole screen of label L with fades; black outside its time.
    // Returns the number of leading draws that lie behind the 3D car (19390, 19391).
    static size_t draw(const home::HomeArt& kit, int64_t L, const BodyColor& v, const game::DealerData& data,
                       const SeqLens& lens, const dayshop::SeqLens& ds_lens, const GpuTexture& fb,
                       std::vector<GsDraw>& out);

private:
    static void draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const BodyColor& v,
                           const SeqLens& lens);
};

}  // namespace bodycolor
