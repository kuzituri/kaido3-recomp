#pragma once
// Computer-driven rival AI (native/docs/scenes/rival_drive.md).
// Ports AiLine (section 2.1), RivalAi memory block A (3.10), states 5 / 6 / 8,
// and the pad-byte quantisation of FUN_001BB250 / FUN_001BD620 (section 1).
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/car_physics.h"
#include "game/course_table.h"
#include "vfs/file_source.h"

namespace game {

// Flattened course line supporting global index lookup (rival_drive.md 2.2).
class GlobalCourseLine {
public:
    bool load(const CourseLine& line);
    bool loaded() const { return !centre_.empty(); }
    int total() const { return static_cast<int>(centre_.size()); }
    int sections() const { return static_cast<int>(sec_start_.size()); }
    int section_start(int sec) const {
        return (sec >= 0 && sec < sections()) ? sec_start_[static_cast<size_t>(sec)] : 0;
    }
    int global_index(int sec, int off) const { return section_start(sec) + off; }

    // type 0/3 = centre, 1 = edge at lateral 0, 2 = edge at lateral 1,
    // 7 = centre + 1.5 m toward edge 1, 8 = centre + 1.5 m toward edge 2.
    void line(int type, int idx, float out[3]) const;
    void lane_shift(int type, int idx, float out[3]) const;   // lanes 7 and 8: from the centre line to the lane

    // Length of the centre line from its first point to point idx (m).
    float length_to(int idx) const { return idx <= 0 || length_.empty() ? 0.0f : length_[std::min(static_cast<size_t>(idx), length_.size() - 1)]; }

    // Project (x, z) onto step idx -> returns fraction along step and nearest global idx.
    float step_fraction(int idx, float x, float z) const;
    int track(int idx, float x, float z, float& frac) const;   // step [idx, idx + 1) between the cross lines that holds the point

private:
    std::vector<std::array<float, 3>> centre_;
    std::vector<std::array<float, 3>> edge1_;
    std::vector<std::array<float, 3>> edge2_;
    std::vector<int> sec_start_;
    std::vector<float> length_;
};

// AI line file (TOC u32[0x3B22E0 + course*8 + dir_flag*4], rival_drive.md 2.1).
class AiLine {
public:
    struct Point {
        int speed_kmh = 0;      // bits 0..9
        float lat = 0.5f;       // bits 10..19 / 1000
        float grip_ref = 1.0f;  // bits 20..31 / 1000
    };
    struct Segment {
        uint8_t type = 3;       // 1, 2 = corner of either hand, 3 = straight
        int32_t start = 0;      // course index
        int32_t end = 0;        // course index
        float angle_deg = 0.0f; // signed corner angle (deg)
        int32_t apex = -1;      // course index (< 0 none)
    };

    bool load(const IFileSource& game, int course, int dir_flag, std::string& err);
    bool loaded() const { return !points_.empty() && !segments_.empty(); }
    float ref_value() const { return ref_; }  // header +0x0C (about 3.75)
    int point_count() const { return static_cast<int>(points_.size()); }
    int segment_count() const { return static_cast<int>(segments_.size()); }
    int point_index(int course_idx) const;
    const Point& point(int k) const { return points_[static_cast<size_t>(k)]; }
    const Segment& segment(int s) const { return segments_[static_cast<size_t>(s)]; }
    uint8_t effective_type(int s, bool rev) const;
    int track_segment(int last_seg, int course_idx) const;  // FUN_001C7750
    void racing_point(const GlobalCourseLine& road, int k, float out[3]) const;

private:
    float ref_ = 3.75f;
    std::vector<Point> points_;
    std::vector<Segment> segments_;
};

// Race info block passed to the AI (rival_drive.md section 6, R+0xED0).
struct AiInfo {
    uint32_t battle_kind = 0;   // info+0x00 (rival+0x30)
    int rival_id = 0;           // info+0x20
    uint32_t ability = 0;       // info+0x24 (rival+0x180)
    float speed_factor = 0.0f;  // info+0x2C (rival+0x10 or +0x14; 0 = none)
    uint32_t hard = 0;          // info+0x68 (R+0xF38)
    int course = 0;             // R+4
    int dir_flag = 0;           // R+5 (0 or 1)
    int night = 0;              // R+7
    int car_count = 2;          // R+0xD80
    bool rev = false;           // course 7: R+5 == 0; else start > goal (FUN_0013F360)
    float race_length = 0.0f;   // m
};

// Car fields read by the AI (rival_drive.md section 2.3).
struct AiCarView {
    float corners[4][3] = {};           // +0x17B0..+0x17E0 (0, 1 = front pair)
    float pos[3] = {};                  // +0x1810 (x, y, z)
    float body_pos[3] = {};             // rb+0xD0
    float com[3] = {};                  // rb+0x10: centre of mass
    float front[3] = {};                // +0x17F0: middle of the front side of the box
    float travel_dir[3] = {0, 0, -1};   // +0x1830: (cos, sin) of +0x1878
    float heading_dir[3] = {0, 0, -1};  // +0x1840 (unit heading direction)
    float road_dir[3] = {0, 0, -1};     // +0x1860 (road direction vector)
    float max_steer_deg = 30.0f;        // +0x1870
    float travel_deg = 0.0f;            // +0x1878
    float yaw_rate_deg = 0.0f;          // +0x1880 (-omega_y * 3 / pi)
    float yaw_rate_prev_deg = 0.0f;     // +0x1884
    float road_width = 10.0f;           // +0x1890
    float lateral = 0.5f;               // +0x1894 (0 = edge 1, 1 = edge 2)
    float dist = 0.0f;                  // +0x18A8 (race distance, m)
    float speed_kmh = 0.0f;             // +0x18B0
    float prev_speed_kmh = 0.0f;        // +0x18B4
    int course_idx = 0;                 // +0x18C0
    float course_frac = 0.0f;           // +0x18C8, place between course_idx and the next point
    uint32_t light_flags = 0;           // +0x18F0 (1/2/4 = passing light)
    uint8_t contact_bits = 0;           // +0x18F1 (1 = car, 2 = wall, 4 = other)

    float brake_filtered = 0.0f;        // +0x134
    float slip_rad = 0.0f;              // +0x6C (minus the slip estimate of CarPhysicsState)
    float rpm = 0.0f;                   // +0x8C0
    float redline_rpm = 8000.0f;        // +0x11B0
    float engine_brake_scale = 1.0f;    // +0x12C4 (spec+0x614)
    float total_mass = 1200.0f;         // +0x44
    uint32_t layout = 1;                // DB+0x76 (0 FWD .. 4 4WD)
    float wheel_slip_y[4] = {};         // +0x2B4, +0x424, +0x594, +0x704: sideways slip
    float wheel_load[4] = {};           // +0x2C4 + 0x170 * i
    bool wheel_grounded[4] = {true, true, true, true};
    float wheel_contact_pos[4][3] = {}; // wheel+0x250
    float wheel_grip_ratio[4] = {1, 1, 1, 1}; // car+0x264 + 0x170*i (OPEN, default 1)
    float tyre_grip[2] = {1, 1};        // T+0x60
    float tyre_front_64 = 0.5f;         // tyre_front(+0x64) for handbrake_help
    float yaw_inertia = 1.0f;           // rb+0x164
    float susp_preload_f = 0.0f;        // spec+0x1D0
    float susp_preload_r = 0.0f;        // spec+0x2E0
    float brake_str_f = 2.52f;          // GUESS for spec+0x108 (OPEN)
    float brake_str_r = 2.52f;          // GUESS for spec+0x10C (OPEN)
    float grip_mult = 1.0f;             // car+0x970
    float torque_mult = 1.0f;           // car+0x974
};

// AI output including buttons and updated physics multipliers.
struct AiOutput {
    CarInput input;
    uint16_t buttons = 0;               // 0x200 reverse, 0x100 passing light, 0x4000 light toggle
    bool set_multipliers = false;       // true when tactics (3.9) ran (line mode == 2)
    float grip_mult = 1.0f;             // car+0x970
    float torque_mult = 1.0f;           // car+0x974
};

// Driver AI memory block A (drv+0x10, rival_drive.md 3.10).
struct RivalAiState {
    int32_t car_contacts = 0;           // +0x00
    int32_t seg = 0;                    // +0x04 own segment
    int32_t oseg = 0;                   // +0x08 opponent segment
    int32_t car_index = 1;              // +0x0C
    uint32_t flags = 0;                 // +0x10
    float throttle = 0.0f;              // +0x20
    float brake = 0.0f;                 // +0x24
    float steer = 0.0f;                 // +0x28
    float aux = 0.0f;                   // +0x2C
    uint16_t buttons = 0;               // +0x30
    float target[3] = {};               // +0x40
    float target_valid = 0.0f;          // +0x4C
    float last_lat = 0.0f;              // +0x50
    int32_t stuck_score = 0;            // +0x60
    int32_t stuck_timer = 0;            // +0x64
    int32_t timer_68 = 0;               // +0x68
    int32_t pass_hold = 0;              // +0x6C
    int32_t pass_70 = 0;                // +0x70
    int32_t pass_74 = 0;                // +0x74
    int32_t pass_78 = 0;                // +0x78
    uint32_t ability = 0;               // +0x7C
    int32_t rival_id = 0;               // +0x80
    int32_t flashed_timer = 0;          // +0x84
    int32_t flash_count = 0;            // +0x88
    int32_t flash_cooldown = 0;         // +0x8C
    float edge_bias = 0.0f;             // +0x90
    float steer_gain = 1.0f;            // +0x94
    float gain_98 = 0.2f;               // +0x98
    int32_t countdown_timer = 0;        // +0xA4
    int32_t line_mode = 0;              // +0xA8 (0 start, 1 moving over, 2 racing line)
    int32_t pass_ac = 0;                // +0xAC
    int32_t pass_side = 0;              // +0xB0
    uint8_t drift_enable = 0;           // +0xB1 (always 0)
};

class RivalAi {
public:
    void init(int car_index, const AiInfo& info);
    const RivalAiState& state() const { return a_; }

    // driver_state: 5 = countdown (FUN_001C4300), 6 = racing (FUN_001C3700),
    // 8 = stopping (FUN_001C30F0); other values output zero input.
    AiOutput update(int driver_state, const AiCarView& self, const AiCarView& opp,
                    const GlobalCourseLine& road, const AiLine& ai_line, const AiInfo& info);

private:
    struct OppRelation {
        int state = 4;                  // 0 closing behind, 1 opp closing, 2 just behind, 3 opp just behind, 4 other
        float gap = 0.0f;               // self.dist - opp.dist
        bool flashed = false;
        bool behind_opp = false;
    };
    struct Prep {
        bool rev = false;
        int dir = -1;
        float lat = 0.0f;
        float frac = 0.0f;
        bool before_brake = false;
        uint32_t layout = 0;
        float front_slip = 0.0f;
        int drift = 0;
        float speed_factor = 1.0f;
        float boost = 1.0f;
        float line_heading = 0.0f;
        float target_speed = 0.0f;
    };

    struct Work {
        float throttle = 0.0f;
        float brake = 0.0f;
        float steer = 0.0f;
        float aux = 0.0f;
        uint16_t buttons = 0;
        uint8_t type = 0;
    };

    void update_state5(const AiCarView& self, Work& out);
    void update_state6(const AiCarView& self, const AiCarView& opp,
                       const GlobalCourseLine& road, const AiLine& ai_line, const AiInfo& info,
                       Work& out, AiOutput& full_out);
    void update_state8(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info, Work& out);

    int recovery(const AiCarView& self, const AiInfo& info, Work& out);
    void simple_follower(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info, Work& out);
    void follower(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                  const AiLine& ai_line, const AiInfo& info, Work& out, AiOutput& full_out);
    OppRelation opponent_relation(const AiCarView& self, const AiCarView& opp, const AiInfo& info) const;
    Prep prepare(const AiCarView& self, const GlobalCourseLine& road, const AiLine& ai_line,
                 const AiInfo& info, const OppRelation& g) const;
    bool drift_allowed(const AiLine& ai_line, const AiInfo& info, const OppRelation& g) const;
    int pass_step(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                  const AiLine& ai_line, const OppRelation& g, float target[3]);
    float edge_probe(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info);
    void speed_and_pedals(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                          const AiLine& ai_line, const AiInfo& info, const OppRelation& g,
                          Prep& p, float bias, Work& out, AiOutput& full_out);
    void drift_control(const AiCarView& self, const AiLine& ai_line, const AiInfo& info,
                       const Prep& p, Work& out);
    void handbrake_help(const AiCarView& self, float cruise, Work& out) const;
    void tactics(const AiCarView& self, const AiCarView& opp, const AiInfo& info,
                 const OppRelation& g, const Prep& p, bool use_steer, Work& out, AiOutput& full_out);
    void weave(float lat, float& steer);

    static float wrap180(float deg);
    static float angle_to(const AiCarView& self, const float target[3]);
    static bool hit_opp(const float point[3], const AiCarView& self, const AiCarView& opp);
    static bool cone_ahead(const AiCarView& x, const AiCarView& y);
    static void quantise(Work& w, CarInput& ci, uint16_t& buttons);

    RivalAiState a_;
};

}  // namespace game
