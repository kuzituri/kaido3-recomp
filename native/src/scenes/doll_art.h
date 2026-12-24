#pragma once
// 2D art of GARAGE: DOLL (screen 0x05, doll_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/doll_state.h"
#include "scenes/home_art.h"
#include "scenes/info_text.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace doll {

class DollArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    // Draws package 19513, header 19301, help bar 19241, popup 19306 and any change fade.
    // The caller draws the GARAGE backdrop and 3D car first.
    static void draw(const home::HomeArt& kit, int64_t L, const Doll& v, const SeqLens& lens,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        const std::vector<garage::TextArg>& args = {}, int bank = 0, int alpha = 128);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                         const std::vector<garage::TextArg>& args);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace doll
