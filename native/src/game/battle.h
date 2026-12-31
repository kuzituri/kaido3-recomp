#pragma once
// Two-car battle core (native/docs/scenes/rival_drive.md and go_pass.md section 5).
// Owns both CarPhysics instances, the AI line and RivalAi controller, car-to-car contact
// (SAT narrow phase GUESS + section 7.2 response), slipstream (7.3), derived AI views (2.3),
// and SP battle state / win-lose rules.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "game/ca_points.h"
#include "game/car_physics.h"
#include "game/car_tuning.h"
#include "game/course_collision.h"
#include "game/course_table.h"
#include "game/ghost_run.h"
#include "game/gymkhana.h"
#include "game/rival_ai.h"
#include "vfs/file_source.h"

namespace game {

struct BattleSetup {
    int rival_id = 0;
    uint32_t player_car_id = 247;
    CarTune player_tune;
    uint32_t rival_car_id = 0;
    std::array<uint8_t, kSaveCarBytes> rival_record{};  // +0xC4 forced to 2
    uint32_t battle_kind = 0;                           // rival+0x30
    uint32_t ability = 0;                               // rival+0x180
    float speed_factor = 0.0f;                          // rival+0x10 (dry) or +0x14 (wet)
    uint32_t hard = 0;                                  // R+0xF38
    CourseSelect sel;
    bool caps = false;           // CA ATTACK: points for sliding
    bool solo = false;           // our car alone, against the clock: PRACTICE and the battles of kinds 1 and 2
    bool solo_damage = false;    // TAC (category kind 5): SP 12000, wall damage x1.5, 0 = lost
    int best_cap = 0;            // CA ATTACK of RECORD CHALLENGE: the best cap so far
    bool loss_time = false;      // TA of RECORD CHALLENGE: the walls cost time
    bool gymkhana = false;       // GYMKHANA (category kinds 7/8): gate crossing, no goal gate
    bool gymkhana_ca = false;    // GYMKHANA CA (kind 8): drift points every tick while not in reverse
    std::vector<GymkhanaGate> gymkhana_gates;
    std::vector<std::array<float, 3>> gymkhana_grid;
    std::array<const float*, 5> solo_grid{};   // PRACTICE: slot, ahead, behind, right, left (CarPhysics::reset); empty = the start of a battle, centre line
    int64_t limit_ticks = -1;    // kinds 1 and 2: the race is lost when the clock passes it (rival+0x18, easier +0x1C)
    int target_points = -1;      // kind 1: points needed at the goal (rival+0x20, easier +0x24)
    std::vector<int> cap_marks;  // kind 6: points asked for in each cap; a cap left with less is the end
    bool easier = false;         // a rival who won before
    // VS BATTLE: car 1 is that of player 2 (rival_record, rival_car_id), without a driver of its own.
    bool versus = false;
    bool versus_goal_both = false;   // CA KING: the end comes when both are at the goal, the points count
    bool versus_sp = false;          // SP KING: the rules of an SP battle
    bool no_contact = false;         // the cars go through each other
    bool ghost = false;          // kinds 1 and 2: show the recorded run of the rival
    // RECORD CHALLENGE: a run of our own as ghost, a second car on our start place driven by the controls of its replay.
    std::vector<uint8_t> ghost_record;
    uint32_t ghost_car_id = 0;
    std::vector<CarInput> ghost_steps;   // one per frame from the line-up on
};

struct BattleSpState {
    int32_t sp[2] = {12000, 12000};
    float mult[2] = {1.5f, 1.5f};   // go_pass.md 5: start power-diff multiplier
    float power_diff = 0.0f;        // power of the own car less that of the rival (desc+0xECC)
    float distance_km = 0.0f;       // of the own car (desc+0xE1C)
    int64_t clock_ticks = 0;        // freezes on end
    int64_t goal_ms = -1;           // solo: the time of the goal line, between two ticks (FUN_001B6B30)
    int64_t loss_ms = 0;            // RECORD CHALLENGE: LOSS TIME and HIT
    int hits = 0;
    std::vector<int64_t> sections;  // solo: the time of every section so far, without LOSS TIME
    std::vector<int64_t> cap_sections;   // CA ATTACK of RECORD CHALLENGE: the points of every section
    int best_cap = 0, cap_records = 0;   // the same: the most points of one cap, how often that was beaten
    bool contact_dmg[2] = {false, false};   // true if contact damage reduced SP this frame (battle_hud.md 1.1)
    bool ended = false;
    bool player_won = false;
    bool rival_won = false;
};

class Battle {
public:
    bool init(const IFileSource& game, const BattleSetup& setup, const CourseInfo& ci,
              const CourseCollision* col, std::string& err);
    bool ready() const { return ready_; }

    // Advances one 1/60 s frame. Order of steps is kept together here (rival_drive.md section 1).
    void step(const CarInput& player_in, bool go, const CarInput* second = nullptr);   // second: VS BATTLE, player 2

    const CarPhysics& car(int i) const { return cars_[i]; }
    CarPhysics& car_mut(int i) { return cars_[i]; }
    const GlobalCourseLine& road() const { return road_; }
    const AiCarView& view(int i) const { return views_[i]; }
    const RivalAi& ai() const { return ai_; }
    const AiOutput& last_ai_output() const { return last_ai_; }
    const BattleSpState& sp() const { return sp_; }
    const AiInfo& info() const { return info_; }
    bool solo() const { return solo_; }
    int next_cap_mark() const { return caps_left_ < cap_marks_.size() ? cap_marks_[caps_left_] : 0; }
    bool has_ghost() const { return ghost_.loaded() || !ghost_steps_.empty(); }   // the rival is a recorded run: nothing touches it
    bool rival_brakes() const { return solo_ ? ghost_in_.brake > 0.0f || ghost_in_.handbrake > 0.0f : last_ai_.input.brake > 0.0f; }
    const CaPoints& ca() const { return ca_; }
    const CaPoints& ca2() const { return ca2_; }   // VS BATTLE: of player 2
    bool gymkhana() const { return gymkhana_; }
    const GymkhanaRun& gym() const { return gym_; }
    int32_t gym_points() const { return gym_points_; }
    float race_length() const { return race_length_; }
    bool sp_contact_hit(int i) const { return (i >= 0 && i < 2) ? sp_.contact_dmg[i] : false; }
    bool active() const { return ready_ && !sp_.ended; }

private:
    void world_step(bool pair);
    float pair_impulse_ = 0.0f;   // of the contact between the cars in this frame, without the restitution
    void update_slipstream();
    void update_car_view(int i);
    void update_sp_rules(bool go);
    void update_versus_rules();
    static float car_power_proxy(const CarSpec& spec);

    bool ready_ = false;
    bool solo_ = false;
    bool solo_damage_ = false;
    void tick_loss();
    void take_loss();
    bool loss_time_ = false;
    int loss_wait_ = 0;          // ticks until the hit counts
    float loss_speed_ = 0.0f;    // m/s given to the walls since the first touch
    bool gymkhana_ = false;
    bool gymkhana_ca_ = false;
    GymkhanaRun gym_;
    int32_t gym_points_ = 0;
    int64_t limit_ticks_ = -1;
    int target_points_ = -1;
    std::vector<int> cap_marks_;
    size_t caps_left_ = 0;   // caps left behind
    bool caps_ = false;
    CaPoints ca_, ca2_;
    bool versus_ = false, versus_goal_both_ = false, versus_sp_ = false, no_contact_ = false;
    bool at_goal_[2] = {};       // CA KING
    int goal_frames_[2] = {};
    RivalAi stop_ai2_;
    GhostRun ghost_;
    CarInput ghost_in_;
    int ghost_frame_ = 0;
    std::vector<CarInput> ghost_steps_;
    size_t ghost_step_ = 0;
    CarPhysics cars_[2];
    AiCarView views_[2];
    GlobalCourseLine road_;
    AiLine ai_line_;
    AiInfo info_;
    RivalAi ai_;
    int end_frames_ = 0;
    RivalAi stop_ai_;   // drives our car after the end
    AiOutput last_ai_;
    BattleSpState sp_;
    int start_idx_ = 0;
    int goal_idx_ = 0;
    int line_idx_ = 0;   // the start line: entry race+8
    float race_length_ = 0.0f;
    float goal_dist_ = 0.0f;   // where the goal counts (see init)
    struct Split {
        int idx = 0;
        float dist = 0.0f;
    };
    std::vector<Split> splits_;
    int64_t line_ms(int idx) const;   // the time at which the car passed a road point in this tick (FUN_001B6B30)
    int solo_idx_ = 0;           // road point and fraction in the tick before (+0x18C4, +0x18CC)
    float solo_frac_ = 0.0f;
    float last_pos_[2][3] = {};
    bool has_last_pos_[2] = {};
};

}  // namespace game
