#pragma once
// 2D art of STICKER TUNE (screen 7, native/docs/scenes/sticker_tune.md), drawn with the HOME kit and shared helpers.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/sticker_tune_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace stickertune {

class StickerTuneArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Whole screen of label L with fades; black outside its time.
    // Returns the number of leading draws that lie behind the 3D car (19390, 19391).
    static size_t draw(const home::HomeArt& kit, int64_t L, const StickerTune& v, const BonusTable& bonus,
                       const SeqLens& lens, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void draw_points(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                            const SeqLens& lens, bool under_dlg);
    static void draw_equip_or_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                                   const SeqLens& lens, bool under_dlg);
    static void draw_bonus(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                           const BonusTable& bonus, const SeqLens& lens);
    static void draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const StickerTune& v,
                           const SeqLens& lens);
};

}  // namespace stickertune
