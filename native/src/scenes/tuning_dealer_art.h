#pragma once
// 2D art of TUNING CAR DEALER (screen 0x2D), drawn with the HOME kit and DayShopArt helpers.
#include <cstdint>
#include <string>
#include <vector>

#include "game/dealer.h"
#include "render/renderer.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "scenes/tuning_dealer_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace dayshop {

class TuningDealerArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Backdrop 19587 for the 3D car target and veil cover (states 1..0xC).
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out,
                         double weight = 1.0);

    static void draw(const home::HomeArt& kit, int64_t L, const TuningDealer& v, const game::DealerData& data,
                     const SeqLens& lens, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void draw_top(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const TuningDealer& v,
                         const SeqLens& lens);
    static void draw_car_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const TuningDealer& v,
                              const SeqLens& lens);
};

}  // namespace dayshop
