#pragma once
// TUNE UP (screen 0x2C) 2D art of one reference label: the icon row (package 19556, instance 0x151), the PARTS LIBRARY
// sub menu (package 19568, instance 0x15F), the OK-only popup (19306), the top panel and the help bar.
// Spec: native/docs/scenes/tune_up.md section 8 (8.2 package, 8.3 sub list, 8.5 animations, 8.7 recipe).
// The backdrop (19500) and the 3D car / room layer are GARAGE's and are drawn by garage_scene.cpp, under this UI.
// The HOME kit (home_art.h) is owned by GarageArt, which loads package 19556 with the other GARAGE packages.
#include <cstdint>
#include <vector>

#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/tune_up_state.h"
#include "ui/gs_draw.h"

namespace garage {

class TuneUpArt {
public:
    // GS draws of the 2D UI of label L. `build` = first TUNE UP draw label (the entry sequences start there).
    void ui(const home::HomeArt& kit, int64_t L, int64_t build, const TuneUpState& st, const GpuTexture& fb,
            std::vector<GsDraw>& out) const;

private:
    static bool origin(const home::HomeArt& kit, uint32_t pkid, uint32_t part, int gid, double& x, double& y);
    static void light_children(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part_no, int active_idx, double a);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pk, uint32_t part, uint32_t mid);
};

}  // namespace garage
