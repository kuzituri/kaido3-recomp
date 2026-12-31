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
    static void backdrop(const home::HomeArt& kit, int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out, double weight = 1.0, bool record = false, int versus = 0);
    // Backdrop 19331 for the 3D car target and veil cover behind the SHOP menu.
    static void menu_backdrop(const home::HomeArt& kit, int64_t L, const DayShop& v, const SeqLens& lens,
                              const GpuTexture& fb, std::vector<GsDraw>& out, double weight = 1.0);

    // The figures of a new car: those of the catalogue (car database +0x28C), not those of the car on the road.
    static game::CarStats catalogue_stats(const home::HomeArt& kit, int model, const game::DealerData& data);

    // Draws the current SHOP menu or NEW CAR DEALER 2D UI, header, help bar, panels, popups, and fades.
    static void draw(const home::HomeArt& kit, int64_t L, const DayShop& v, const game::DealerData& data,
                     const SeqLens& lens, const game::CarStats* show_stats, const GpuTexture& fb,
                     std::vector<GsDraw>& out, bool with_menu_bg = true);

    // Shared helpers reused by UsedDealerArt.
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static const UiComp* children(const home::HomeArt& kit, uint32_t pkid, uint32_t group_part);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128);
    static void put_price_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, int32_t cp_k, int bank = 0);
    static void put_centred_lines(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                                  const garage::InfoText::Glyphs& text, int y_offset_lines = 0);
    static void draw_car_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int index, int total,
                              int64_t from, int64_t out_from, int64_t blink_from, bool show_arrows, int64_t arrows_from = 0);
    static void draw_colours(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t col_from,
                             int64_t col_out, int64_t blink_from, int model, int colour, int colour_count,
                             int colour_win, const game::DealerData& data, const SeqLens& lens);
    static void draw_name(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int model, int64_t t);   // the plate with the name of the car
    static void draw_price(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int32_t price_k, bool current_mark,
                           bool owned_mode = false, int64_t list_from = -1);
    static void draw_payment_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                   int64_t panel_out, int64_t blink_from, int pay_cursor, bool has_owned,
                                   int maker_msg, int model, const SeqLens& lens);
    static void draw_trade_choice_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                        int64_t panel_out, int64_t blink_from, int cursor, int32_t base_price_k,
                                        int32_t val_all_k, int32_t val_car_k, const SeqLens& lens);
    static void draw_trade_confirm_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                         int64_t panel_out, int64_t blink_from, int cursor, int old_maker,
                                         int old_model, int new_maker, int new_model, const SeqLens& lens);
    static void draw_notice_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                                  int64_t panel_out, const SeqLens& lens, uint32_t mid,
                                  const std::vector<garage::TextArg>& args = {});
    static void draw_ask_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t panel_from,
                               int64_t panel_out, int64_t blink_from, int64_t fade_out_at, int cursor,
                               const SeqLens& lens, uint32_t mid, const std::vector<garage::TextArg>& args = {}, bool no_ok = true);
    static void draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t help,
                                     bool shortcut_greyed = true);
    static void draw_fade(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, int64_t fade_out_at,
                          int64_t fade_in_from);

private:
    static void help_bar(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t help, bool shortcut_greyed);
    static void record_header(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool with_car, uint32_t help, bool exchange, int versus = 0, int kind = 0);
    static void record_points(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part);
    static uint32_t maker_frame(int maker_id);
    static void draw_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                          const SeqLens& lens, bool with_bg);
    static void draw_makers(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, const DayShop& v,
                            const SeqLens& lens);
};

}  // namespace dayshop
