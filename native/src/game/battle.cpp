#include "game/battle.h"

#include "game/box_contact.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "formats/toc.h"
#include "game/ps2_ee.h"
#include "platform/log.h"

namespace game {
namespace {

using ee::F;
using ee::M3;
using ee::V3;

constexpr float kRadToDeg = 57.29578f;  // 180 / pi
constexpr float kPi = 3.14159265f;
constexpr int32_t kStartSp = 12000;     // go_pass.md 5 (FUN_001B16F0)

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

float wrap180(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

float hypot_xz(float dx, float dz) {
    return ee::vu_sqrt(F(dx) * F(dx) + F(dz) * F(dz)).v;
}

void norm_xz(float& x, float& z) {
    const float l = hypot_xz(x, z);
    if (l > 1e-6f) {
        x = (F(x) / F(l)).v;
        z = (F(z) / F(l)).v;
    }
}

}  // namespace

// GUESS: power proxy for SP gap-drain multiplier (go_pass.md 5 uses float car+0x123c, OPEN).
// Converts peak_torque * redline_rpm to approximate PS.
float Battle::car_power_proxy(const CarSpec& spec) {
    return spec.peak_torque * spec.redline_rpm / 7023.0f;
}

bool Battle::init(const IFileSource& game, const BattleSetup& setup, const CourseInfo& ci,
                  const CourseCollision* col, std::string& err) {
    ready_ = false;
    solo_ = setup.solo;
    versus_ = setup.versus;
    versus_goal_both_ = setup.versus_goal_both;
    versus_sp_ = setup.versus_sp;
    no_contact_ = setup.no_contact;
    for (int i = 0; i < 2; ++i) at_goal_[i] = false, goal_frames_[i] = 0;
    solo_damage_ = setup.solo && setup.solo_damage;
    loss_time_ = setup.solo && setup.loss_time;
    loss_wait_ = 0;
    loss_speed_ = 0.0f;
    gymkhana_ = setup.solo && setup.gymkhana;
    gymkhana_ca_ = gymkhana_ && setup.gymkhana_ca;
    gym_points_ = 0;
    gym_.clear();
    limit_ticks_ = setup.limit_ticks;
    target_points_ = setup.target_points;
    cap_marks_ = setup.cap_marks;
    caps_left_ = 0;
    ghost_ = GhostRun{};
    ghost_in_ = CarInput{};
    ghost_frame_ = 0;
    ghost_steps_.clear();
    ghost_step_ = 0;
    if (solo_ && setup.ghost_record.size() >= kSaveCarBytes) ghost_steps_ = setup.ghost_steps;
    if (solo_ && setup.ghost) {
        std::string ge;
        if (!ghost_.load(game, setup.rival_id, setup.easier, ge) && !ge.empty()) log_info("battle: %s", ge.c_str());
    }
    BuildToc toc;
    std::vector<uint8_t> line_raw;
    if (!toc.load(game, err) || !toc.read_entry(game, ci.line, line_raw, err)) return false;
    const CourseLine cl(line_raw);
    if (!road_.load(cl)) {
        err = "battle: failed to flatten course line";
        return false;
    }

    // Direction: course 7 uses R+5 == 0; else dir_flag == 0 drives against point order (-1).
    const bool rev = (setup.sel.course == 7) ? (setup.sel.dir == 0) : (setup.sel.dir == 0);
    const int dir = rev ? -1 : 1;

    info_ = AiInfo{};
    info_.battle_kind = setup.battle_kind;
    info_.rival_id = setup.rival_id;
    info_.ability = setup.ability;
    info_.speed_factor = setup.speed_factor;
    info_.hard = setup.hard;
    info_.course = setup.sel.course;
    info_.dir_flag = setup.sel.dir;
    info_.night = setup.sel.night;
    info_.car_count = solo_ ? 1 : 2;
    info_.rev = rev;

    if (!solo_ && !ai_line_.load(game, info_.course, info_.dir_flag, err)) {
        log_info("battle: AI line not loaded (%s), using simple follower", err.c_str());
        err.clear();
    }

    // Player car (0).
    if (!cars_[0].load_spec(game, setup.player_car_id, setup.player_tune, setup.sel.course, setup.sel.weather, err)) {
        return false;
    }
    cars_[0].set_collision(col);

    // Rival car (1): built from RivalTable::record via the same car_tuning path, record+0xC4 = 3.
    std::array<uint8_t, kSaveCarBytes> rival_rec = setup.rival_record;
    rival_rec[0xC4] = 3;   // its own part levels: 1.04 road grip for rival 1 in PCSX2
    const auto s8 = [&](size_t o) { return static_cast<int8_t>(rival_rec[o]); };
    const CarTune rival_tune{s8(0x58), s8(0x59), s8(0x5A), s8(0x5B), s8(0x68), s8(0x69), s8(0x1B), rival_rec.data(), true};
    if (versus_) {
        const uint8_t* g = setup.rival_record.data();
        const auto own = [&](size_t o) { return static_cast<int8_t>(g[o]); };
        const CarTune tune{own(0x58), own(0x59), own(0x5A), own(0x5B), own(0x68), own(0x69), own(0x1B), g};
        if (!cars_[1].load_spec(game, setup.rival_car_id, tune, setup.sel.course, setup.sel.weather, err)) return false;
    } else if (!ghost_steps_.empty()) {
        const uint8_t* g = setup.ghost_record.data();
        const auto own = [&](size_t o) { return static_cast<int8_t>(g[o]); };
        const CarTune tune{own(0x58), own(0x59), own(0x5A), own(0x5B), own(0x68), own(0x69), own(0x1B), g};
        if (!cars_[1].load_spec(game, setup.ghost_car_id, tune, setup.sel.course, setup.sel.weather, err)) return false;
    } else if ((!solo_ || ghost_.loaded()) && !cars_[1].load_spec(game, setup.rival_car_id, rival_tune, setup.sel.course, setup.sel.weather, err)) {
        return false;
    }
    cars_[1].set_collision(col);

    // Start grid (rival_drive.md section 8):
    // CourseInfo::start_point is already E - 3*dir.
    // Car i sits at E - 3*dir - 2*dir*(1 - i): rival (1) is 2 indices (5 m) ahead of player (0).
    // Lanes: forward course car 0 = type 8, car 1 = type 7; reversed 7 / 8.
    start_idx_ = road_.global_index(ci.start_section, ci.start_point);
    line_idx_ = start_idx_ + 3 * dir;
    goal_idx_ = road_.global_index(ci.goal_section, ci.goal_point);
    solo_idx_ = start_idx_;
    solo_frac_ = 0.0f;
    race_length_ = std::fabs(road_.length_to(goal_idx_) - road_.length_to(line_idx_));
    info_.race_length = race_length_;
    // The game compares the number of the road piece under the car (FUN_001B8350): against the point order that is
    // the piece before the goal point, so the goal counts one point early there.
    goal_dist_ = rev ? std::fabs(road_.length_to(std::min(goal_idx_ + 1, road_.total() - 1)) - road_.length_to(line_idx_)) : race_length_;

    splits_.clear();
    for (const auto& s : ci.splits) {
        const int idx = road_.global_index(s[0], s[1]);
        splits_.push_back({idx, std::fabs(road_.length_to(rev ? std::min(idx + 1, road_.total() - 1) : idx) - road_.length_to(line_idx_))});
    }

    // Gap battles stand on the centre line, 4 indices (10 m) apart: FL (3) has the player in front, LF (4) the rival.
    const bool gap_start = !solo_ && (setup.battle_kind == 3 || setup.battle_kind == 4);
    const auto slots_back = [&](int i) { return setup.versus ? 0 : setup.battle_kind == 3 ? 4 * i : setup.battle_kind == 4 ? 4 * (1 - i) : 2 * (1 - i); };
    for (int i = 0; i < (solo_ && !has_ghost() ? 1 : 2); ++i) {
        const int slot_idx = std::clamp(solo_ ? start_idx_ : start_idx_ - dir * slots_back(i), 1, std::max(1, road_.total() - 2));
        const int lane = gap_start || solo_ ? 0 : rev ? (i == 0 ? 8 : 7) : (i == 0 ? 7 : 8);
        float slot[3], ahead[3], behind[3], right[3], left[3];
        road_.line(lane, slot_idx, slot);
        // The car points along the centre line, also in the lanes beside it (FUN_0016FE30).
        road_.line(0, slot_idx + dir, ahead);
        road_.line(0, slot_idx - dir, behind);
        road_.line(setup.sel.dir ? 2 : 1, slot_idx, right);
        road_.line(setup.sel.dir ? 1 : 2, slot_idx, left);
        // Each reset() performs 60 settle steps without input (car 0 first, then car 1).
        if (solo_ && setup.solo_grid[0] != nullptr) cars_[i].reset(setup.solo_grid[0], setup.solo_grid[1], setup.solo_grid[2], setup.solo_grid[3], setup.solo_grid[4]);
        else {
            float centre[3], shift[3];
            road_.line(0, slot_idx, centre);
            road_.lane_shift(lane, slot_idx, shift);
            cars_[i].reset(centre, ahead, behind, right, left, shift);
            cars_[i].set_rival(i == 1 && !solo_ && !versus_);
        }

        views_[i] = AiCarView{};
        views_[i].course_idx = slot_idx;
        const CarPhysicsState& st = cars_[i].state();
        const V3 org = cars_[i].body_origin();
        views_[i].yaw_inertia = cars_[i].spec().body_inertia[1];
        last_pos_[i][0] = org.x.v;
        last_pos_[i][1] = org.y.v;
        last_pos_[i][2] = org.z.v;
        has_last_pos_[i] = true;
        if (i == 1 && ghost_.loaded()) ghost_.place(0, cars_[1]);
        update_car_view(i);
    }

    last_ai_ = AiOutput{};
    sp_ = BattleSpState{};
    end_frames_ = 0;
    caps_ = setup.caps;
    if (caps_) {
        std::vector<std::pair<int, int>> caps;
        for (const auto& c : ci.caps) caps.emplace_back(road_.global_index(c[0], c[1]), road_.global_index(c[2], c[3]));
        ca_.init(caps, line_idx_, goal_idx_);
        ca2_.init(caps, line_idx_, goal_idx_);
        log_info("practice: %d caps of %d", ca_.rest(), static_cast<int>(caps.size()));
    }
    if (gymkhana_) {
        const auto org = cars_[0].body_origin();
        gym_.reset(setup.gymkhana_gates, setup.gymkhana_grid, org.x.v, org.z.v);
        ready_ = true;
        log_info("gymkhana: ready (ca=%d gates=%d limit=%lld ticks)",
                 gymkhana_ca_ ? 1 : 0, gym_.count(), static_cast<long long>(limit_ticks_));
        return true;
    }
    if (solo_) {
        sp_.best_cap = setup.best_cap;
        ready_ = true;
        log_info("solo race: ready (course=%d dir=%d len=%.1fm, limit %lld ticks, %d points)", setup.sel.course, setup.sel.dir, race_length_, static_cast<long long>(limit_ticks_), target_points_);
        return true;
    }
    ai_.init(1, info_);

    // SP rules (go_pass.md section 5).
    sp_ = BattleSpState{};
    end_frames_ = 0;
    sp_.sp[0] = kStartSp;
    sp_.sp[1] = kStartSp;
    const float p0 = car_power_proxy(cars_[0].spec());
    const float p1 = car_power_proxy(cars_[1].spec());
    const float diff = std::fabs(p0 - p1);
    float hi = 1.5f, lo = 1.5f;
    if (diff > 30.0f) { hi = 2.0f; lo = 1.0f; }
    else if (diff > 20.0f) { hi = 1.8f; lo = 1.2f; }
    else if (diff > 10.0f) { hi = 1.7f; lo = 1.3f; }
    else if (diff > 5.0f) { hi = 1.6f; lo = 1.4f; }
    sp_.power_diff = p0 - p1;
    sp_.mult[0] = (p0 >= p1) ? hi : lo;
    sp_.mult[1] = (p0 >= p1) ? lo : hi;

    ready_ = true;
    log_info("battle: rival %d ready (course=%d dir=%d len=%.1fm power=%.1f/%.1f mult=%.1f/%.1f ai_pts=%d)",
             setup.rival_id, setup.sel.course, setup.sel.dir, race_length_, p0, p1,
             sp_.mult[0], sp_.mult[1], ai_line_.point_count());
    return true;
}

// World step of two cars (FUN_00158960, rival_drive.md 7.2): up to two rounds of the pair, the walls of both, then the impulse of the pair.
void Battle::world_step(bool pair) {
    pair_impulse_ = 0.0f;

    // FUN_0015C830 and FUN_0015C500: the rival is the first body of the pair.
    CarPhysics* const car[2] = {&cars_[1], &cars_[0]};
    V3 impulse[2] = {}, spin[2] = {};
    M3 inertia[2];
    F mass[2], inv_mass[2];
    int contacts = 0;
    for (int i = 0; i < 2; ++i) {
        car[i]->world_begin();
        const CarPhysicsState& s = car[i]->state();
        inertia[i] = ee::world_inv_inertia(ee::load9(s.rot), ee::load3(car[i]->spec().body_inv_inertia));
        mass[i] = F(car[i]->spec().total_mass);
        inv_mass[i] = F(1.0f) / mass[i];
    }
    const F per_mass = F(1.0f) / (mass[0] + mass[1]);
    const auto now = [&](int i) -> const Obb& { return car[i]->state().box_now; };
    const auto before = [&](int i) -> const Obb& { return car[i]->state().box_prev; };
    const auto respond = [&](const BoxContact& c) {
        const V3 push = ee::scale(c.push, F(c.depth) + F(0.01f));
        V3 r[2], v[2], turn[2];
        for (int i = 0; i < 2; ++i) {
            const F share = per_mass * mass[i ^ 1];
            car[i]->push_box(ee::scale(push, i == 0 ? share : -share));
        }
        for (int i = 0; i < 2; ++i) {
            const CarPhysicsState& s = car[i]->state();
            r[i] = ee::sub(c.point, ee::load3f(s.pos));
            v[i] = ee::add(ee::load3(s.vel), ee::cross(ee::load3(s.omega), r[i]));
            turn[i] = ee::cross(ee::mul(inertia[i], ee::cross(r[i], c.normal)), r[i]);
        }
        const F closing = -ee::dot(ee::sub(v[0], v[1]), c.normal);   // FUN_0016E310
        F j = 0.0f;
        if (closing > F(0.0f)) j = closing * (F(1.0f) / (inv_mass[0] + ee::dot(ee::add(turn[0], turn[1]), c.normal) + inv_mass[1]));
        pair_impulse_ = j.v;
        for (int i = 0; i < 2; ++i) {
            V3 J = ee::scale(c.normal, j * F(1.1f));   // restitution 0.1, no friction
            if (i == 1) J = ee::scale(J, F(-1.0f));
            spin[i] = ee::add(spin[i], ee::cross(r[i], J));
            // Of several contacts the largest impulse counts, axis by axis; their turning moments are averaged.
            if (std::fabs(J.x.v) > std::fabs(impulse[i].x.v)) impulse[i].x = J.x;
            if (std::fabs(J.y.v) > std::fabs(impulse[i].y.v)) impulse[i].y = J.y;
            if (std::fabs(J.z.v) > std::fabs(impulse[i].z.v)) impulse[i].z = J.z;
        }
        ++contacts;
    };
    const auto test_pair = [&] {   // FUN_0015C830
        BoxPair boxes;
        if (!boxes.start(before(0), now(0), before(1), now(1))) return false;
        BoxContact c;
        const int had = contacts;
        for (int n = 0; n < 10 && boxes.swept(now(0), now(1), c); ++n) {
            respond(c);
            if (!boxes.moved(now(0), now(1))) return true;
        }
        V3 dir = ee::sub(before(0).c, before(1).c);
        dir.y = dir.y * F(0.0625f);
        const F len2 = ee::dot(dir, dir);
        dir = len2 < F(0.01f) ? V3{1.0f, 0.0f, 0.0f} : ee::normalize(dir);
        for (int n = 0; n < 3 && boxes.deep(now(0), now(1), dir, c); ++n) {
            respond(c);
            if (!boxes.moved(now(0), now(1))) return true;
        }
        return contacts != had;
    };

    // FUN_001586A0: a round with a contact also takes the walls; the cars go back and are moved by the weighted sum of the pushes,
    // their boxes stay where the pushes left them.
    for (int round = 0; pair && round < 2; ++round) {
        const V3 start[2] = {ee::load3f(car[0]->state().pos), ee::load3f(car[1]->state().pos)};
        for (CarPhysics* c : car) c->state_mut().world_push = {};
        if (!test_pair()) break;
        for (CarPhysics* c : car) c->world_walls();
        for (int i = 0; i < 2; ++i) {
            V3 d = car[i]->state().world_push;
            d.y = d.y * F(0.25f);   // body +0xC0: weights of the push
            car[i]->set_centre(ee::add(start[i], d));
        }
    }
    for (CarPhysics* c : car) c->world_walls();
    for (int i = 0; i < 2; ++i) {
        CarPhysicsState& s = car[i]->state_mut();
        s.contact_bits = static_cast<uint8_t>((contacts > 0 ? 1u : 0u) | (s.wall_hit_count > 0 ? 2u : 0u));
        if (contacts > 0) car[i]->apply_contact_impulse(impulse[i], ee::scale(ee::scale(spin[i], F(1.0f) / F(static_cast<float>(contacts))), F(0.2f)));   // body +0xD0
        car[i]->world_end();
    }
}

// Section 7.3: slipstream (FUN_0013E090, before physics of the frame).
void Battle::update_slipstream() {
    for (int s = 0; s < 2; ++s) {
        const int o = (s + 1) & 1;
        const CarPhysicsState& cs = cars_[s].state();
        const CarPhysicsState& co = cars_[o].state();
        const V3 vs = ee::load3(cs.vel);
        const V3 vo = ee::load3(co.vel);
        const F ls = ee::length(vs);
        const F lo = ee::length(vo);
        float mult = 1.0f;
        if (ls.v != 0.0f && lo.v != 0.0f) {
            const V3 D = ee::sub(ee::load3f(co.pos), ee::load3f(cs.pos));
            const F d = ee::length(D);
            const F a = ee::dot(D, vo);
            if (a.v > 0.0f && d.v > 1e-4f) {
                const F num = ee::dot(vs, vo) * (F(0.2f) * a * a);   // the order of the factors decides the last bit
                const F den = (d * (d * d) * lo) * (ls * lo);
                if (den.v > 1e-6f) mult = clampf((F(1.0f) - num / den).v, 0.0f, 1.0f);
            }
        }
        cars_[s].state_mut().drag_mult = mult;
    }
}

// Section 2.3: derived car fields read by the AI.
void Battle::update_car_view(int i) {
    const CarPhysics& car = cars_[i];
    const CarPhysicsState& st = car.state();
    const CarSpec& sp = car.spec();
    AiCarView& v = views_[i];

    v.prev_speed_kmh = v.speed_kmh;
    v.yaw_rate_prev_deg = v.yaw_rate_deg;

    const V3 org = car.body_origin();   // +0x1810 is the origin, not the centre of mass
    v.pos[0] = org.x.v;
    v.pos[1] = org.y.v;
    v.pos[2] = org.z.v;
    v.body_pos[0] = org.x.v;
    v.body_pos[1] = org.y.v;
    v.body_pos[2] = org.z.v;
    for (int k = 0; k < 3; ++k) v.com[k] = static_cast<float>(st.pos[k]);

    // Corners of the collision box at the height of the origin (0, 1 = front pair; FUN_00171430).
    const auto in_car = [&](float fwd, float side, float out[3]) {
        for (int k = 0; k < 3; ++k) out[k] = (F(v.pos[k]) + F(st.rot[k]) * F(fwd) + F(st.rot[6 + k]) * F(side)).v;
    };
    for (int c = 0; c < 4; ++c) in_car(c < 2 ? sp.box_max[0] : sp.box_min[0], (c & 1) == 0 ? sp.box_max[2] : sp.box_min[2], v.corners[c]);
    in_car(sp.box_max[0], 0.0f, v.front);

    const float heading_rad = std::atan2(st.rot[2], st.rot[0]);
    {   // slip +0x6C with the velocity and the pose after the step (FUN_0016C750; slip_est is from the start of the step)
        const V3 n = ee::load3(st.road_normal), vel = ee::load3(st.vel);
        const V3 along = ee::normalize(ee::cross(n, ee::load3(st.rot + 6))), side = ee::normalize(ee::cross(along, n));
        const F va = ee::fabs(ee::dot(vel, along)), vb = ee::dot(vel, side);
        const F beta = (ee::fabs(vb) < F(0.3f) * va) ? vb / va : ee::atan2(vb, va);
        v.slip_rad = ((-ee::fmin(ee::dot(vel, vel), 10.0f) / F(10.0f)) * beta).v;
        if (!std::isfinite(v.slip_rad)) v.slip_rad = 0.0f;
    }
    const float travel_rad = heading_rad + v.slip_rad;
    v.heading_dir[0] = std::cos(heading_rad);
    v.heading_dir[1] = 0.0f;
    v.heading_dir[2] = std::sin(heading_rad);
    v.travel_dir[0] = std::cos(travel_rad);
    v.travel_dir[1] = 0.0f;
    v.travel_dir[2] = std::sin(travel_rad);
    v.travel_deg = wrap180(travel_rad * kRadToDeg);
    v.yaw_rate_deg = -st.omega[1] * (3.0f / kPi);

    float frac = 0.0f;
    v.course_idx = road_.track(v.course_idx, v.pos[0], v.pos[2], frac);
    v.course_frac = frac;
    const int dir = info_.rev ? -1 : 1;
    float c0[3], c1[3], e1[3], e2[3];
    road_.line(3, v.course_idx, c0);
    road_.line(3, v.course_idx + dir, c1);
    float rx = c1[0] - c0[0], rz = c1[2] - c0[2];
    norm_xz(rx, rz);
    v.road_dir[0] = rx;
    v.road_dir[1] = 0.0f;
    v.road_dir[2] = rz;

    road_.line(1, v.course_idx, e1);
    road_.line(2, v.course_idx, e2);
    const float ex = e2[0] - e1[0], ez = e2[2] - e1[2];
    const float w2 = ex * ex + ez * ez;
    v.road_width = std::sqrt(std::max(w2, 0.0f));
    v.lateral = (w2 > 1e-6f) ? std::fabs((v.pos[0] - e1[0]) * ex + (v.pos[2] - e1[2]) * ez) / w2 : 0.5f;

    // Progress along the centre line (m) from the start line.
    const float along = (road_.length_to(v.course_idx) - road_.length_to(line_idx_)) + (road_.length_to(v.course_idx + 1) - road_.length_to(v.course_idx)) * frac;
    v.dist = std::max(0.0f, along * static_cast<float>(dir));

    v.max_steer_deg = sp.max_steer_rad * kRadToDeg;
    v.speed_kmh = st.speed_ms * 3.6f;
    v.contact_bits = st.contact_bits;

    v.brake_filtered = st.brake;
    v.rpm = st.rpm;
    v.redline_rpm = sp.redline_rpm;
    v.engine_brake_scale = sp.engine_brake_scale;
    v.total_mass = sp.total_mass;
    v.layout = sp.drive_layout;
    for (int w = 0; w < 4; ++w) {
        v.wheel_slip_y[w] = -st.wheel_slip_y[w];
        v.wheel_load[w] = st.wheel_load[w];
        v.wheel_grip_ratio[w] = sp.surface_mu[w / 2][st.wheel_kind[w] < 9 ? st.wheel_kind[w] : 1];
        v.wheel_grounded[w] = (st.wheel_load[w] > 0.0f);
        v.wheel_contact_pos[w][0] = st.wheel_contact_pos[w][0] + (has_last_pos_[i] ? v.pos[0] - last_pos_[i][0] : 0.0f);   // moved with the body
        v.wheel_contact_pos[w][1] = st.wheel_contact_pos[w][1] + (has_last_pos_[i] ? v.pos[1] - last_pos_[i][1] : 0.0f);
        v.wheel_contact_pos[w][2] = st.wheel_contact_pos[w][2] + (has_last_pos_[i] ? v.pos[2] - last_pos_[i][2] : 0.0f);
    }
    v.tyre_grip[0] = st.tyre_grip[0];
    v.tyre_grip[1] = st.tyre_grip[1];
    v.tyre_front_64 = sp.tyre_grip_f;
    v.susp_preload_f = sp.susp_preload_f;
    v.susp_preload_r = sp.susp_preload_r;
    v.brake_str_f = sp.brake_str_f;
    v.brake_str_r = sp.brake_str_r;
    v.grip_mult = st.grip_mult;
    v.torque_mult = st.torque_mult;

    last_pos_[i][0] = v.pos[0];
    last_pos_[i][1] = v.pos[1];
    last_pos_[i][2] = v.pos[2];
    has_last_pos_[i] = true;
}

// go_pass.md section 5: SP rules for battle kind 0, the gap for kinds 3 and 4.
// FUN_001B1900: the touches of one second make one hit. Of the touches of one tick the first one counts (SEEN: trace of a stage of RECORD TOUR).
void Battle::tick_loss() {
    const CarPhysicsState& cs = cars_[0].state();
    if (cs.wall_hit_count > 0) {
        loss_speed_ += cs.wall_hits[0].impulse / cars_[0].spec().mass;
        if (loss_wait_ == 0) loss_wait_ = 60;
    }
    if (loss_wait_ > 0 && --loss_wait_ == 0) take_loss();
}

// Counted in road points and always with the fraction as it is, also against the point order.
int64_t Battle::line_ms(int idx) const {
    const float steps = std::fabs(static_cast<float>(views_[0].course_idx - solo_idx_)), to_line = std::fabs(static_cast<float>(idx - solo_idx_));
    const float whole = views_[0].course_frac + steps - solo_frac_;
    const float part = whole != 0.0f ? (to_line - solo_frac_) / whole : 1.0f;
    return static_cast<int64_t>(static_cast<float>(sp_.clock_ticks * 1000 / 60) - (1.0f - part) * 0.016666668f * 1000.0f);
}

// FUN_001B6EB0: half a second for each step of the lost speed.
void Battle::take_loss() {
    static constexpr float kSteps[7] = {1.0f, 5.0f, 10.0f, 15.0f, 20.0f, 30.0f, 40.0f};
    if (sp_.hits < 999) {
        int steps = 1;
        for (float s : kSteps) steps += loss_speed_ >= s ? 1 : 0;
        sp_.loss_ms += steps * 500;
        ++sp_.hits;
    }
    loss_wait_ = 0;
    loss_speed_ = 0.0f;
}

void Battle::update_sp_rules(bool go) {
    sp_.contact_dmg[0] = false;
    sp_.contact_dmg[1] = false;
    if (!go || sp_.ended) return;
    sp_.clock_ticks += 1;
    sp_.distance_km += std::fabs(cars_[0].state().speed_ms) / 60.0f / 1000.0f;
    if (solo_) {
        if (gymkhana_) {
            // FUN_001B65F0: CA points every tick while not in reverse, no caps or combo.
            if (gymkhana_ca_ && cars_[0].state().gear != -1) {
                gym_points_ += CaPoints::drift_points(cars_[0], views_[0].slip_rad);
            }
            if (limit_ticks_ >= 0 && sp_.clock_ticks > limit_ticks_) {
                sp_.clock_ticks = limit_ticks_;
                sp_.ended = true;
                sp_.rival_won = true;
                return;
            }
            if (gym_.tick(views_[0].pos[0], views_[0].pos[2])) {
                sp_.goal_ms = sp_.clock_ticks * 1000 / 60;
                sp_.ended = true;
                sp_.player_won = true;
            }
            return;
        }
        const int rest_before = caps_ ? ca_.rest() : 0;
        if (caps_) {
            const int rest = ca_.rest(), had = ca_.section();
            ca_.tick(cars_[0], views_[0].course_idx, views_[0].slip_rad, cars_[0].state().wall_hit_count > 0);
            if (ca_.rest() != rest) log_info("practice: cap %s at %lld, %d points, total %d, %d in a row", ca_.lost() ? "lost" : "done", static_cast<long long>(sp_.clock_ticks), ca_.lost() ? had : ca_.section(), ca_.total(), ca_.combo());
        }
        if (caps_ && ca_.rest() != rest_before && !ca_.lost() && ca_.section() > sp_.best_cap) {   // FUN_001B7250
            sp_.best_cap = ca_.section();
            ++sp_.cap_records;
        }
        if (caps_ && !cap_marks_.empty() && ca_.rest() != rest_before) {   // FUN_001B1900, flag 0x200
            if (ca_.section() < next_cap_mark()) {
                sp_.ended = true;
                sp_.rival_won = true;
                return;
            }
            ++caps_left_;
            ca_.end_combo();
        }
        if (loss_time_) tick_loss();
        if (solo_damage_) {
            const CarPhysicsState& cs = cars_[0].state();
            if (cs.wall_hit_count > 0) {
                int32_t dmg = 40;
                const float impulse = cs.wall_hits[0].impulse;
                if (impulse > 1000.0f) dmg = static_cast<int32_t>(static_cast<float>(dmg) * impulse / 1000.0f);
                dmg = static_cast<int32_t>(static_cast<float>(dmg) * 1.5f);
                sp_.sp[0] = std::max<int32_t>(0, sp_.sp[0] - dmg);
                sp_.contact_dmg[0] = true;
                if (sp_.sp[0] == 0) {
                    sp_.ended = true;
                    sp_.rival_won = true;
                    return;
                }
            }
        }
        if (limit_ticks_ >= 0 && sp_.clock_ticks > limit_ticks_) {   // FUN_001B1900, flag 2: time up, before the goal is looked at
            sp_.clock_ticks = limit_ticks_;
            sp_.ended = true;
            sp_.rival_won = true;
            return;
        }
        const float d = views_[0].dist;
        const auto section = [&](int64_t ms) {
            for (int64_t s : sp_.sections) ms -= s;
            sp_.sections.push_back(ms);
            int64_t points = caps_ ? ca_.total() : 0;
            for (int64_t s : sp_.cap_sections) points -= s;
            sp_.cap_sections.push_back(points);
        };
        if (sp_.sections.size() < splits_.size() && d >= splits_[sp_.sections.size()].dist) section(line_ms(splits_[sp_.sections.size()].idx));
        if (d >= goal_dist_) {
            sp_.goal_ms = line_ms(goal_idx_);
            section(sp_.goal_ms);
            if (loss_wait_ > 0) take_loss();
            sp_.ended = true;
            (target_points_ < 0 || ca_.total() >= target_points_ ? sp_.player_won : sp_.rival_won) = true;   // FUN_001B8350
        }
        solo_idx_ = views_[0].course_idx;
        solo_frac_ = views_[0].course_frac;
        return;
    }

    // Kinds 3 and 4: the first to be far enough ahead wins (200 m to 100 m, 100 m to 150 m), otherwise the first at the goal.
    const bool gap_battle = info_.battle_kind == 3 || info_.battle_kind == 4;
    if (gap_battle) {
        const float gap = views_[0].dist - views_[1].dist;
        const float win_at = info_.battle_kind == 4 ? 100.0f : 200.0f, lose_at = info_.battle_kind == 4 ? -150.0f : -100.0f;
        if (gap >= win_at || gap <= lose_at) {
            sp_.ended = true;
            (gap > 0.0f ? sp_.player_won : sp_.rival_won) = true;
            return;
        }
    }

    // Gap drain (FUN_001B63F0): mult is read from car0 for both cars (as decompiled in go_pass.md 5).
    for (int i = 0; i < 2 && !gap_battle; ++i) {
        const int o = (i + 1) & 1;
        const float behind = views_[o].dist - views_[i].dist;
        if (behind > 50.0f) {
            const float f = clampf((behind - 50.0f) / 150.0f, 0.0f, 1.0f);
            const int32_t drain = static_cast<int32_t>(sp_.mult[0] * f * 14.0f + 2.0f);
            sp_.sp[i] = std::max<int32_t>(0, sp_.sp[i] - drain);
        }
    }
    if (sp_.sp[0] == 0) {
        sp_.ended = true;
        sp_.rival_won = true;
        return;
    }
    if (sp_.sp[1] == 0) {
        sp_.ended = true;
        sp_.player_won = true;
        return;
    }

    // Goal check.
    if (views_[0].dist >= goal_dist_) {
        sp_.ended = true;
        sp_.player_won = true;
        return;
    }
    if (views_[1].dist >= goal_dist_) {
        sp_.ended = true;
        sp_.rival_won = true;
        return;
    }

    // Contact damage (go_pass.md 5): only one contact of the frame counts (the first of the walls), and the walls come after the other car.
    for (int i = 0; i < 2 && !gap_battle; ++i) {
        const CarPhysicsState& cs = cars_[i].state();
        const bool wall = cs.wall_hit_count > 0;
        if (!wall && !(cs.contact_bits & 1u)) continue;
        int32_t dmg = wall ? 40 : sp_.sp[i] > 3000 ? 10 : 0;
        const float impulse = wall ? cs.wall_hits[0].impulse : pair_impulse_;
        if (impulse > 1000.0f) dmg = static_cast<int32_t>(static_cast<float>(dmg) * impulse / 1000.0f);
        sp_.sp[i] = std::max<int32_t>(0, sp_.sp[i] - dmg);
        sp_.contact_dmg[i] = wall;   // only a wall leaves the trail on the bar (battle_hud.md 1.1)
    }
    if (sp_.sp[0] == 0) {
        sp_.ended = true;
        sp_.rival_won = true;
    } else if (sp_.sp[1] == 0) {
        sp_.ended = true;
        sp_.player_won = true;
    }
}

// Frame order (rival_drive.md section 1), kept in one place so it can be reordered if needed.
void Battle::step(const CarInput& player_in, bool go, const CarInput* second) {
    if (!ready_) return;

    // 1. World step on last frame's poses.
    if (!solo_) world_step(!no_contact_);

    // 2. Slipstream multipliers (car+0x96C).
    if (!solo_ && !no_contact_) update_slipstream();

    // 3. Physics car 0 (player). After end, car brakes itself (go_pass.md 5.2).
    CarInput p0 = player_in;
    if (sp_.ended && end_frames_++ > 0) {   // the change of the driver is an event of the next frame (SEEN pr8: goal 6693, brakes 6695)
        p0 = stop_ai_.update(8, views_[0], views_[1], road_, ai_line_, info_).input;   // both brakes, steers along the road (FUN_001C30F0)
        p0.automatic = player_in.automatic;   // the gears go down as the wheels stop (SEEN pr5)
        p0.no_ramp = true;
    }
    if (versus_) {
        CarInput in[2] = {player_in, second ? *second : CarInput{}};
        if (sp_.ended) ++end_frames_;
        for (int i = 0; i < 2; ++i) {   // a car at its goal brakes by itself, as in the other battles
            if (at_goal_[i]) ++goal_frames_[i];
            if (end_frames_ <= 1 && goal_frames_[i] <= 1) continue;
            const bool automatic = in[i].automatic;
            in[i] = (i == 0 ? stop_ai_ : stop_ai2_).update(8, views_[i], views_[1 - i], road_, ai_line_, info_).input;
            in[i].automatic = automatic;
            in[i].no_ramp = true;
        }
        cars_[0].step(in[0], go, true);
        cars_[1].step(in[1], go, true);
        update_car_view(0);
        update_car_view(1);
        if (go && !sp_.ended && !versus_sp_) update_versus_rules();
        else update_sp_rules(go);
        return;
    }
    cars_[0].step(p0, go, !solo_);

    if (solo_) {
        if (ghost_.loaded()) {
            // The recorded controls drive the engine, the gears and the wheels; the place comes from the recording as well.
            ghost_frame_ = go ? std::max(ghost_frame_ + 1, GhostRun::kGoFrame) : std::min(ghost_frame_ + 1, GhostRun::kGoFrame - 1);
            ghost_in_ = ghost_.input(ghost_frame_);
            cars_[1].step(ghost_in_, go);
            ghost_.place(ghost_frame_, cars_[1]);
            update_car_view(1);
        } else if (!ghost_steps_.empty()) {
            CarInput stop;   // after its goal
            stop.brake = stop.handbrake = 1.0f;
            stop.automatic = true;
            ghost_in_ = ghost_step_ < ghost_steps_.size() ? ghost_steps_[ghost_step_++] : stop;
            cars_[1].step(ghost_in_, go);
            update_car_view(1);
        }
        update_car_view(0);
        update_sp_rules(go);
        return;
    }

    // 4. Physics car 1 (rival, using last AI output; AT gearbox, analog steering type 2).
    cars_[1].step(last_ai_.input, go, true);

    // 5. Update derived AI car views (section 2.3).
    update_car_view(0);
    update_car_view(1);

    // 6. Rival AI for the next frame's input (state 5 = countdown, 6 = racing, 8 = post-end stop).
    const int driver_state = !go ? 5 : (sp_.ended ? 8 : 6);
    last_ai_ = ai_.update(driver_state, views_[1], views_[0], road_, ai_line_, info_);
    if (last_ai_.set_multipliers) {
        cars_[1].state_mut().grip_mult = last_ai_.grip_mult;
        cars_[1].state_mut().torque_mult = last_ai_.torque_mult;
    }

    // 7. SP rules (freezes clock and SP once ended).
    update_sp_rules(go);
}

// SPEED KING and CA KING (vs_battle.md 6.3).
void Battle::update_versus_rules() {
    sp_.contact_dmg[0] = sp_.contact_dmg[1] = false;
    sp_.clock_ticks += 1;
    for (int i = 0; i < 2; ++i) {
        if (caps_ && !at_goal_[i]) (i == 0 ? ca_ : ca2_).tick(cars_[i], views_[i].course_idx, views_[i].slip_rad, cars_[i].state().wall_hit_count > 0);
        if (views_[i].dist >= goal_dist_) at_goal_[i] = true;
    }
    if (versus_goal_both_ ? !(at_goal_[0] && at_goal_[1]) : !(at_goal_[0] || at_goal_[1])) return;
    sp_.ended = true;
    if (versus_goal_both_) {   // the same points: nobody has won
        sp_.player_won = ca_.total() > ca2_.total();
        sp_.rival_won = ca_.total() < ca2_.total();
    } else {
        sp_.player_won = at_goal_[0];
        sp_.rival_won = !at_goal_[0];
    }
}

}  // namespace game
