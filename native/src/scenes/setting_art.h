#pragma once
// 2D art of SETTING (screen 0x26, setting_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "scenes/setting_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace setting {

class SettingArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // Whole screen of label L with fades; black outside its time.
    static void draw(const home::HomeArt& kit, int64_t L, const Setting& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                     int tour_stage = -1, int tour_weather = 0);   // in RECORD TOUR the bar at the top is that of the stage

private:
    static void icons_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool show_icons, bool out_icons, bool out_title);
    static void power_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v);
    static void gear_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady);
    static void torque_lsd_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool is_lsd, bool force_steady);
    static void susp_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady);
    static void align_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady);
    static void others_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v, bool force_steady);
    static void help_page(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Setting& v);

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

}  // namespace setting
