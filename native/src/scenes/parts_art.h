#pragma once
// 2D art of PARTS LIBRARY (screen 0x17, parts_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/parts_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace partslib {

class PartsArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Read all sequence lengths from kit.seqs_ into data.len.
    static void fill_lengths(const home::HomeArt& kit, PartsData& data);
    // Whole screen of label L with fades; black outside its time.
    // Returns the number of leading draws that lie under the 3D preview (0 when the page has no preview).
    static size_t draw(const home::HomeArt& kit, int64_t L, const Parts& v, const PartsData& data,
                       const GpuTexture& fb, std::vector<GsDraw>& out);

    // Reusable helpers shared with PARTS SHOP (scenes/parts_shop_art.cpp).
    struct CategoryPageParams {
        int cat = 0;
        uint32_t pk = 0;
        int seq_in = 0;
        int64_t page_from = 0;
        int64_t text_ready = 0;
        bool is_to = false;
        bool on_rows = false;
        bool under_dlg = false;
        bool shop_mode = false;       // PARTS SHOP: show turbo row 4 (remove bolt-on turbo)
        bool bolt_on_turbo = false;   // PARTS SHOP: row 4 bright when true, dimmed (0.3) otherwise
        int32_t turbo_remove_k = 150;
        int row = 0;
        int row_top = 0;
        int row_prev_top = 0;
        int row_scroll_dir = 0;
        int64_t row_scroll_from = -1;
        bool dress_scrolling = false;
        int total_rows = 0;
        uint32_t rows_enabled = 0;
        int64_t r1_from = -1;
        int64_t blink_from = 0;
        int64_t arrow_from = 0;
        const uint8_t* rec = nullptr;
        const game::PartList* parts = nullptr;
        bool valid = false;
        int entry_mode = 0;
    };
    static void draw_category_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CategoryPageParams& p);
    static void draw_help_overlay(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool is_turbo, int help_page,
                                  int help_prev, int64_t help_enter_from, int64_t help_out_from, int64_t help_turn_from,
                                  int64_t help_in_len, int64_t help_turn_len);
    static int part_pic_index(int cat, int row, int row_cat, const uint8_t* rec);
    static void draw_part_picture(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int cat, int row, int row_cat,
                                  const uint8_t* rec, int64_t from);
    static const game::CarStats* preview_car_stats(const IFileSource* game, uint32_t car_id, const uint8_t* rec,
                                                   int part_id, const int opt[3], const game::PartList& parts);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                         const garage::InfoText::Glyphs& text);
    static void put_glyphs(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                           const garage::InfoText::Glyphs& glyphs, int alpha = 128, double dy = 0.0);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128);
    static bool origin(const home::HomeArt& kit, const home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void hide_child(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int child);
    static void mask_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, uint32_t mask);
    static void light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static garage::InfoText::Glyphs part_value_for_list(const home::HomeArt& kit, const game::PartList& parts,
                                                        const game::Part& p);
    static int entry_at(int c, int lines, int top, int prev, bool moving);

private:
    // Shared helpers (parts_art.cpp)
    static void scrap_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool under_dlg);
    static void scrap_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void scrap_done(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);

    // EQUIPMENT, TAKE OFF, list pages, help overlay, dialogs (parts_pages.cpp)
    static void icon_and_row_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool on_rows, bool under_dlg);
    static void category_subpage(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool on_rows, bool under_dlg);
    static void list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool under_dlg, bool skip_layer15);
    static void help_overlay(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void dialog_19306(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void dialog_19307(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static garage::InfoText::Glyphs full_part_name(const home::HomeArt& kit, const Parts& v, const PartsData& data);
};

}  // namespace partslib
