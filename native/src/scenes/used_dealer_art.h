#pragma once
// 2D art of USED CAR DEALER (screen 0x2E), drawn with the HOME kit and DayShopArt helpers.
#include <cstdint>
#include <string>
#include <vector>

#include "game/dealer.h"
#include "render/renderer.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "scenes/used_dealer_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace dayshop {

class UsedDealerArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Backdrop 19375 for the 3D car target and veil cover (states 1..0x12 with a car).
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out,
                         double weight = 1.0);

    static void draw(const home::HomeArt& kit, int64_t L, const UsedDealer& v, const game::DealerData& data,
                     const SeqLens& lens, const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void draw_top(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                         const SeqLens& lens);
    static void draw_car_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                              const SeqLens& lens);
    static void draw_sell_choice(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const UsedDealer& v,
                                 const SeqLens& lens);
};

}  // namespace dayshop
