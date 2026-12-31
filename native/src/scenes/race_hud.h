#pragma once
// Race HUD (race_start.md section 24.2 / 24.4 / 24.5): static 1P layout at the start of the race, drawn over the 3D
// course composite and under the countdown and black fade-in overlay.
//
// Resources read at runtime from BUILD.TOC:
// - 19190: HUD package (group 6 shadows, group 2 right gauge: MT, gear, speed digits, hubs; root 37..39 TIRE/BRAKE)
// - 19272: top-left label package (part 3 car icon, text boxes 0..2)
// - 19122: tachometer dial face (112x112 TIM2)
// - 19101: boost dial face (64x64 TIM2)
// - 19193: arrows of the corners ahead (race_courses.md)
// - 19247, 19078: plan of the GYMKHANA course
// - 19192: the sign for the wrong way, 19243: the menu of the START button (race_pause.md)
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "game/ca_points.h"
#include "game/corner_arrows.h"
#include "game/race_pause.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/mode_select_art.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace race {

struct HudState {
    int speed_kmh = 0;         // 0..999 (truncated (int)(speed_ms * 3.6f))
    int gear = 0;              // 0 = N (frame 17), 1..8 = '1'..'8' (frames 8..15), -1 = R (frame 18), 9 = D (frame 16)
    bool mt = true;            // true = MT (frame 20), false = AT (frame 19)
    bool has_boost = true;     // true when turbo car (hud+0x68 != 0)
    int drive_icon = 0;        // CarSpec::drive_icon, the picture left of the car name
    bool night = false;        // race+7: lit dial faces
    float throttle = 0.0f;     // 0..1; MT tag CLUT bank 1 when == 1.0f exactly
    double tach_deg = -96.45;  // prop 14 deg (0 up, +clockwise): idle -96.45 at start
    bool seat = false;         // view from the seat: the dials stand in the middle, with a speedometer
    bool mirror = false;       // the frame of the mirror
    bool meter = true;         // METER option (sys+0x21D60)
    bool caution = true;       // CAUTION BAR option (sys+0x21D4C)
    bool corner_arrows = true; // COURSE PICT option (sys+0x21D58)
    bool handbrake = false;
    double speed_deg = -181.0;
    double boost_deg = -126.0; // prop 14 deg (0 up, +clockwise): idle -126 at start
    double tire_frac = 0.0;    // 0..1 consumption overlay fraction (0 = no wear, hidden)
    double brake_frac = 0.0;   // 0..1 consumption overlay fraction (0 = no fade, hidden)
    std::array<game::CornerArrow, 2> arrows;   // corners ahead
    bool plan = false;         // GYMKHANA: the plan with the cones, the car at plan_at (0..1 of its sides), turned plan_deg clockwise from up
    double plan_at[2] = {0.0, 0.0}, plan_deg = 0.0;
    int gym_level = -1;        // GYMKHANA (0..9): draws HUD panel 19202 (TA) or 19201 (CA); -1 = none
    bool gym_ca = false;       // true = CA (19201), false = TA (19202)
    int gym_next_gate = 0;     // next gate index for route line on the plan
    int gym_points = 0;        // CA total points (no caps)
    int64_t time_ms = -1;      // PRACTICE: PLAYER'S TIME at the top right, -1 = none
    int64_t limit_ms = -1;     // battle of kind 1 or 2: CLEAR TIME
    bool record = false;       // RECORD CHALLENGE, TA: BEST TIME, LOSS TIME, HIT
    int64_t best_ms = -1, loss_ms = 0;
    int check = 0;                 // CHECK POINT n that is shown, 0 = none
    int best_points = 0;           // CA ATTACK: the points of the record; check_ms and check_diff are points
    int64_t check_ms = 0, check_diff = 0;
    bool check_best = false;       // there is a record to compare with
    int hits = 0;
    bool tour = false;             // RECORD TOUR in place of it: no BEST TIME, but the last four sections
    std::vector<int64_t> sections;
    int target_points = 0;     // battle of kind 1: CLEAR POINT
    int next_cap = -1;         // test of kind 6: NEXT CAP CLEAR POINT, -1 = none
    double sp = -1.0, sp_trail = 0.0;   // race of kind 5: the SP bar in place of the names (0..1), -1 = none
    bool caps = false;         // CA ATTACK: the points in place of the names
    game::CaView ca;
    int wrong_way = -1;        // ticks since the sign for the wrong way appeared, -1 = none
};

// FUN_001DAFB0 meter formula: linear map [lo, hi] -> [min_deg, max_deg], slew-limited to +-step_deg, clamped.
double step_meter(double prev_deg, double in, double lo, double hi, double min_deg, double max_deg, double step_deg);

// FUN_001FE510: the rev counter has 15 dials, three red lines for each of five ranges.
double tach_max_rpm(int tach_type);
// The speedometer has four dials.
double speed_dial_max(int speed_dial);

class RaceHud {
public:
    // tach_type = CarSpec::tach_type; plan: with the pictures of the GYMKHANA plan; gym_level >= 0 loads route legs 19079+L.
    bool load(Renderer& r, const IFileSource& game, home::HomeArt& kit, int tach_type, int speed_dial, bool plan, std::string& err, int gym_level = -1);
    void unload(Renderer& r);

    // The frame of the mirror; part of draw(), alone in a replay.
    void draw_mirror_frame(const home::HomeArt& kit, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out, bool battle = false) const;
    // Race-start countdown overlay (package 19191, motion bank 19077 seq 27 at c_seq = n - 2).
    enum class Words { kTestRun, kBattle, kPractice, kCategory, kAttack, kSponsor, kTour, kSpeedKing, kCaKing, kSpKing };   // the words beside the digits
    void draw_countdown(const home::HomeArt& kit, int64_t n, Words words, const GpuTexture& fb, std::vector<GsDraw>& out, bool caps = false) const;

    // The menu of the START button over everything else.
    void draw_pause(const home::HomeArt& kit, const game::PauseView& v, const GpuTexture& fb, std::vector<GsDraw>& out) const;

private:
    void draw_plan(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_gym_panel(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_points_panel(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, bool battle, std::vector<GsDraw>& out) const;
    void draw_points(const home::HomeArt& kit, const HudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_wrong_way(const home::HomeArt& kit, int age, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_arrows(const home::HomeArt& kit, const std::array<game::CornerArrow, 2>& arrows, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    bool loaded_ = false;
    std::vector<uint32_t> again_;   // text of the row AGAIN
    uint32_t car_model_ = 0;
    uint8_t maker_id_ = 0;
    GpuTexture tach_tex_[2], boost_tex_[2], speed_tex_[2];   // day, night
    std::array<GpuTexture, 10> plan_tex_;     // numbers of the cones, the car
    std::vector<GpuTexture> route_tex_;       // GYMKHANA route legs (TOC 19079+L)
    std::map<int, modesel::MotionSeq> hud_seqs_;
};

}  // namespace race
