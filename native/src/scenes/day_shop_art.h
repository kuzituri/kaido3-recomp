#pragma once
// 2D art of day HOME: SHOP menu (screen 0x27) and NEW CAR DEALER (screen 0x14), drawn with the HOME kit.
#include <cstdint>
#include <string>
#include <vector>

#include "game/dealer.h"
#include "render/renderer.h"
#include "scenes/day_shop_state.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace dayshop {

class DayShopArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Backdrop 19334 for the 3D car target and veil cover (states 1..0xB).
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight = 1.0);

    // The figures of a new car: those of the catalogue (car database +0x28C), not those of the car on the road.
    static game::CarStats catalogue_stats(const home::HomeArt& kit, int model, const game::DealerData& data);

    // Draws the current SHOP menu or NEW CAR DEALER 2D UI, header, help bar, panels, popups, and fades.
    static void draw(const home::HomeArt& kit, int64_t L, const DayShop& v, const game::DealerData& data,
                     const SeqLens& lens, const game::CarStats* show_stats, const GpuTexture& fb,
                     std::vector<GsDraw>& out);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static const UiComp* children(const home::HomeArt& kit, uint32_t pkid, uint32_t group_part);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static uint32_t maker_frame(int maker_id);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128);
    static void put_price_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int32_t cp_k);
    static void put_centred_lines(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                                  const garage::InfoText::Glyphs& text, int y_offset_lines = 0);
    static void draw_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                          const SeqLens& lens);
    static void draw_makers(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                            const SeqLens& lens);
    static void draw_car_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int index, int total,
                              int64_t from, int64_t out_from, int64_t blink_from, bool show_arrows);
    static void draw_colours(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                             const game::DealerData& data, const SeqLens& lens);
    static void draw_price(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int32_t price_k, bool current_mark);
    static void draw_payment(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                             const SeqLens& lens);
    static void draw_trade_choice(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                                  const SeqLens& lens);
    static void draw_trade_confirm(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                                   const SeqLens& lens);
    static void draw_notice(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                            const SeqLens& lens, uint32_t mid);
    static void draw_ask(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                         const SeqLens& lens, uint32_t mid);
};

}  // namespace dayshop
