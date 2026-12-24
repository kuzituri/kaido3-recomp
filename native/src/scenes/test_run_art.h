#pragma once
// TEST RUN (screen 0x2A) 2D art of one reference label: the course tiles (19601 backdrop, 19602 tiles), START POSITION /
// WEATHER (19605), the shift assist popup (19307). Spec: native/docs/scenes/tune_up.md section 9 (9.1 resources, 9.3 texts,
// 9.5 recipe). The HOME kit (home_art.h) draws the walks, sequences, texts and the help bar, as for TUNE UP.
// The 3D car / room layer is GARAGE's (kind 2, tune_up.md 9.4) and is drawn by garage_scene.cpp under this UI.
#include <cstdint>
#include <map>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/test_run_state.h"
#include "ui/gs_draw.h"

namespace garage {

class TestRunArt {
public:
    // Backdrop of the TEST RUN screens (package 19601; 19603 for the course lists), drawn below the 3D target. Nothing in
    // black mode. film: the preview picture of the course lists.
    void backdrop(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb,
                  std::vector<GsDraw>& out, const GsDraw* film = nullptr) const;
    // 2D UI of the TEST RUN screen of label L, with the fade overlay of v.a128 on top (black mode: full black).
    void ui(const home::HomeArt& kit, int64_t L, const TestRunView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

    using Boxes = std::map<uint32_t, std::pair<double, double>>;  // text box part -> absolute origin
    // Text boxes of package pkid with their absolute origin (group chain of the walker, scale 1).
    static void collect_boxes(const home::HomeArt& kit, uint32_t pkid, int gid, double gx, double gy, Boxes& out);
    // One line of text in box `part` of package pkid, at the origin of collect_boxes.
    static void text_at(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const Boxes& boxes, uint32_t part,
                        uint32_t msg_id, int font, int tint = -1);
    static void question(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, const Boxes& boxes, uint32_t msg_id, uint32_t part = 35);
};

}  // namespace garage
