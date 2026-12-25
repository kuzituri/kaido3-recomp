#pragma once
// 2D art of PARTS SHOP (screen 0x18, native/docs/scenes/parts_shop.md), drawn with the HOME kit and shared helpers.
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/parts_shop_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace partsshop {

class PartsShopArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Whole screen of label L with fades; black outside its time.
    // Returns the number of leading layer-15 draws that lie under the 3D preview (0 when there is no preview).
    static size_t draw(const home::HomeArt& kit, int64_t L, const PartsShop& v, const game::DealerData& data,
                       const SeqLens& lens, const IFileSource* game, const saveio::SaveData* save,
                       const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    struct Util;
    static void draw_top_and_sell_sub(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                      const PartsShop& v, const SeqLens& lens, bool under_dlg);
    static void draw_cat_and_rows(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                  const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                  bool on_rows, bool under_dlg);
    static void draw_maker_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                bool under_dlg, bool skip_layer15);
    static void draw_item_or_muffler_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                          const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                          const IFileSource* game, bool under_dlg, bool skip_layer15);
    static void draw_option_or_tip(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                   const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                   const IFileSource* game, bool under_dlg, bool skip_layer15);
    static void draw_tyre_side(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                               const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                               bool under_dlg, bool skip_layer15);
    static void draw_wing_options(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                  const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                  const IFileSource* game, bool under_dlg, bool skip_layer15);
    static void draw_wheel_brands(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                  const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                  bool under_dlg);
    static void draw_wheel_strip_and_opts(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                          const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                                          bool under_dlg, bool skip_layer15);
    static void draw_sell_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                               const PartsShop& v, const game::DealerData& data, const SeqLens& lens,
                               const IFileSource* game, bool from_store, bool under_dlg);
    static void draw_sell_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                const PartsShop& v, const game::DealerData& data, const SeqLens& lens);
    static void draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                           const PartsShop& v, const game::DealerData& data, const SeqLens& lens);
};

}  // namespace partsshop
