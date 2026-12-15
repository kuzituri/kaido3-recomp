#pragma once
// Race HUD (race_start.md section 24.2 / 24.4 / 24.5): static 1P layout at the start of the race, drawn over the 3D
// course composite and under the countdown and black fade-in overlay.
//
// Resources read at runtime from BUILD.TOC:
// - 19190: HUD package (group 6 shadows, group 2 right gauge: MT, gear, speed digits, hubs; root 37..39 TIRE/BRAKE)
// - 19272: top-left label package (part 3 car icon, text boxes 0..2)
// - 19122: tachometer dial face (112x112 TIM2)
// - 19101: boost dial face (64x64 TIM2)
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/mode_select_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace race {

struct HudState {
    int speed_kmh = 0;         // 0..999
    int gear = 0;              // 0 = N (frame 17), 1..8 = '1'..'8' (frames 8..15), -1 = R (frame 18), 9 = D (frame 16)
    bool mt = true;            // true = MT (frame 20), false = AT (frame 19)
    double tach_deg = 176.0;   // idle angle (+X=0, +Y=90): measured ~175..176 deg on oracle F4500
    double boost_deg = 147.0;  // idle angle (+X=0, +Y=90): measured ~147..148 deg on oracle F4500
    double tire_frac = 1.0;    // 0..1 bar width fraction
    double brake_frac = 1.0;   // 0..1 bar width fraction
};

class RaceHud {
public:
    bool load(Renderer& r, const IFileSource& game, home::HomeArt& kit, std::string& err);
    void unload(Renderer& r);

    void draw(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out,
              bool odd_field = false) const;
    // Race-start countdown overlay (package 19191, motion bank 19077 seq 27 at c_seq = n - 2).
    void draw_countdown(const home::HomeArt& kit, int64_t n, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    bool loaded_ = false;
    uint32_t car_model_ = 0;
    uint8_t maker_id_ = 0;
    GpuTexture tach_tex_, boost_tex_;
    std::map<int, modesel::MotionSeq> hud_seqs_;
};

}  // namespace race
