#pragma once
// 2D art of DRESS UP SHOP (screen 8, native/docs/scenes/dress_up_shop.md), drawn with the HOME kit and shared helpers.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/dress_up_state.h"
#include "scenes/home_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace dressup {

class DressUpArt {
public:
    // Draws the flat sheet preview right after the side panel (false = placing in the first box,
    // true = work in the second box; in state 7 only the first).
    using SheetCallback = std::function<void(home::HomeArt::Ctx&, std::vector<GsDraw>&, bool second)>;

    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);

    // Whole screen of label L with fades; black outside its time.
    // Returns the number of leading draws of the full-height stage: behind the 3D car (full car view) or the sheets (editor).
    static size_t draw(const home::HomeArt& kit, int64_t L, const DressUp& v, const SeqLens& lens,
                       const GpuTexture& fb, std::vector<GsDraw>& out, const SheetCallback& sheet = {});

    // Shared helpers reused by BodyColorArt (same widget rules, groups and sequences).
    static void draw_header_and_help(const home::HomeArt& kit, home::HomeArt::Ctx& cx, bool with_header,
                                     bool with_help, bool with_strip, uint32_t help);
    static void draw_hsv_picker(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L, uint32_t pk_id,
                                int seq_in, int seq_out, int64_t len_in, int64_t t, bool leaving,
                                int row, int h, int s, int val, int64_t blink_from);

private:
    struct Util;
    static void draw_menus(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                           const DressUp& v, const SeqLens& lens, bool under_dlg);
    static size_t draw_editor(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                            const DressUp& v, const SeqLens& lens, const SheetCallback& sheet,
                            std::vector<GsDraw>& out);
    static void draw_picker(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                            const DressUp& v, const SeqLens& lens);
    static void draw_strip_menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                const DressUp& v, const SeqLens& lens, bool under_dlg);
    static void draw_overwrite(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                               const DressUp& v, const SeqLens& lens);
    static void draw_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                           const DressUp& v, const SeqLens& lens);
    static size_t draw_full_car(const home::HomeArt& kit, home::HomeArt::Ctx& cx, int64_t L,
                                const DressUp& v, const SeqLens& lens, bool on_dlg,
                                std::vector<GsDraw>& out);
};

}  // namespace dressup
