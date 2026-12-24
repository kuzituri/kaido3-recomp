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

private:
    // Shared helpers (parts_art.cpp)
    static void scrap_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool under_dlg);
    static void scrap_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void scrap_done(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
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
