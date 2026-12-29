#pragma once
// 2D art of OPTION / GAME OPTION (option_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/option_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace option {

class OptionArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    // The whole screen of label L with its fades; black outside of its time.
    static void draw(const home::HomeArt& kit, int64_t L, const Option& v, const GpuTexture& fb, std::vector<GsDraw>& out);

    // The panel of the memory card (package 19669), for OPTION and for the replays.
    struct CardPanel {
        bool out = false;      // it closes
        int64_t t = 0;         // frames since it began to open or to close
        uint32_t title = 20;   // picture of the title
        int64_t dots = -1;     // frames since the dots began to move, -1 = none
        bool dots_save = false;
        bool yes_no = false, ok = false;
        int cursor = 0;        // 0 YES, 1 NO
        int64_t blink = 0;
    };
    static void card(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CardPanel& p);

private:
    static void menu(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void game_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void sound_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void view_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void device_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void ctrl_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void wheel_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void buttons_cfg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void dialog(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static void load_card(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const Option& v);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, int bank = 0, int alpha = 128);
    static void put_number(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid, int number, int bank = 0);
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
};

}  // namespace option
