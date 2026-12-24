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
    // Whole screen of label L with fades; black outside its time.
    static void draw(const home::HomeArt& kit, int64_t L, const Parts& v, const PartsData& data,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static void scrap_list_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data, bool under_dlg);
    static void scrap_popup(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void scrap_done(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Parts& v, const PartsData& data);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part,
                         const garage::InfoText::Glyphs& text);
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace partslib
