#pragma once
// 2D art of TUNE UP: NUMBER PLATE (screen 0x15, plate_state.h), drawn with the kit of HOME.
#include <cstdint>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/plate_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace plateedit {

class PlateArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    static void draw(const home::HomeArt& kit, int64_t L, const PlateEdit& v, const SeqLens& lens,
                     const GpuTexture& fb, std::vector<GsDraw>& out);

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static const UiComp* children(const home::HomeArt& kit, uint32_t pkid, uint32_t part_no);
    static void light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a);
    static void put_msg(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid,
                        int bank = 0, int alpha = 128);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid);
    static double blink(const home::HomeArt& kit, int seq, uint32_t obj, int64_t t);
};

}  // namespace plateedit
