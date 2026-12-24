#pragma once
// 2D art of ROM SETTING (screen 0x25, rom_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/rom_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace romset {

class RomArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Whole screen of label L with fades; black outside its time.
    static void draw(const home::HomeArt& kit, int64_t L, const Rom& v, const RomData& data,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    struct GraphScale {
        double m0 = 1000.0;   // rpm step
        double m1 = 50.0;     // PS step
        double m2 = 5.0;      // kgf m step
        double redline = 8000.0;
    };

    static GraphScale compute_scale(const Rom& v);
    static void graph_layer(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, const GraphScale& sc);
    static void draw_curves(home::HomeArt::Ctx& cx, const Rom& v, const GraphScale& sc);
    static void draw_segment(home::HomeArt::Ctx& cx, double x0, double y0, double x1, double y1,
                             int r, int g, int b, int a);
    static void icons_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool leaving);
    static void menu_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool popup_open);
    static void kinds_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v);
    static void part_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, const RomData& data, bool under_dlg);
    static void slot_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v, bool under_dlg);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                         const std::vector<garage::TextArg>& args);
    static void dialog_layer(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Rom& v);

    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static void mask_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, uint32_t mask);
    static const UiComp* children(const home::HomeArt& kit, uint32_t pkid, uint32_t part_no);
    static void light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128, double dy = 0.0);
    static void put_glyphs(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                           const std::vector<uint32_t>& glyphs, int alpha = 128, double dy = 0.0);
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
};

}  // namespace romset
