#pragma once
// GARAGE screen (screen 0x0A): 2D art of one reference label, built from the UI packages with the HOME engine
// (scenes/home_art.h: walker, emitters, text helpers, header / car panel / help bar kit). Spec: native/docs/scenes/garage.md
// (sections 2, 8, 11) and garage_render.md (section 2.3 UI draws, section 8 recipe).
//
// Packages (TOC ids of the instances of garage.md section 2): 19500 (instance 0x123: backdrop, two 320x224 halves at
// group y 48, a 0.3 full-screen picture and the gradient shape), 19501 (instance 0x124: GARAGE word, title bar, 9 item
// icons and 9 highlight frames, label text box), 19305 (stats block = UI object 4). The header 19301, help bar 19241,
// fonts and the motion bank 19297 are shared with HOME (home_art.cpp). Placement is from the packages only (garage_render.md 11).
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/car_pages_art.h"
#include "scenes/car_select_art.h"
#include "scenes/garage_state.h"
#include "scenes/home_art.h"
#include "scenes/info_screens.h"
#include "scenes/test_run_art.h"
#include "scenes/test_run_state.h"
#include "scenes/tune_up_art.h"
#include "scenes/tune_up_state.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace garage {

class GarageArt {
public:
    bool load(Renderer& r, const IFileSource& game, std::shared_ptr<const saveio::SaveData> save, std::string& err);
    void unload(Renderer& r);

    // Backdrop of label L (package 19500, below the 3D target). Drawn first, from E on.
    void backdrop(int64_t L, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    // 2D UI of label L with the timeline state st (E = the first draw label), then the fade overlays. fade_in: from HOME or an
    // information screen; stats: the stats block is there from the first label (not from HOME).
    void ui(int64_t L, int64_t enter, bool fade_in, bool stats, const GarageState& st, const GpuTexture& fb,
            std::vector<GsDraw>& out) const;
    // 2D UI of TUNE UP (screen 0x2C) at label L; build = its first draw label (tune_up_art.h). The backdrop and the 3D
    // layer stay GARAGE's (drawn by GarageScene before this).
    void tune_ui(int64_t L, int64_t build, const TuneUpState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    // TEST RUN (screen 0x2A, tune_up.md 9): backdrop (19601, below the 3D target), 2D UI with its fades, and a black overlay
    // (over the TUNE UP path while it fades). The 3D car layer is GARAGE's (kind 2).
    void test_backdrop(int64_t L, const TestRunView& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                       const GsDraw* film = nullptr) const;
    void test_ui(int64_t L, const TestRunView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void black_overlay(int a128, const GpuTexture& fb, std::vector<GsDraw>& out) const;

    const CarSelectArt& car_select() const { return car_select_; }
    const InfoArt& info() const { return info_; }
    const CarPagesArt& car_pages() const { return car_pages_; }

    home::HomeArt& kit() { return kit_; }
    const home::HomeArt& kit() const { return kit_; }

private:
    home::HomeArt kit_;  // the HOME kit: owns the TOC packages, fonts and the motion bank (friend access)
    CarSelectArt car_select_;
    InfoArt info_;
    CarPagesArt car_pages_;
    TuneUpArt tune_;     // TUNE UP 2D art (uses kit_; package 19556 is loaded here)
    TestRunArt test_;    // TEST RUN 2D art (uses kit_; packages 19601, 19602, 19605, 19307 are loaded here)
};

}  // namespace garage
