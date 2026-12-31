#pragma once
// Stage 2 driving physics (steering, per-wheel lateral tyre forces, TOC 14189 road surface,
// 4-corner suspension + rigid body, TOC 14227 wall collision):
// Port of FUN_0016CF00 (pre-substep, 10 substeps of 1/600 s, post-substep) from
// native/docs/scenes/race_driving_stage2.md and stage1.md.
//
// Spec is loaded from BUILD.TOC 2870 (car DB record, stride 0x1C00, spec+Y = DB+Y+0x280).
// The parts and settings of the save record are applied by car_tuning.h.
#include <array>
#include <cstdint>
#include <string>

#include "game/course_collision.h"
#include "game/ps2_ee.h"
#include "vfs/file_source.h"

namespace game {

struct CarSpec {
    uint32_t car_id = 247;
    float mass = 908.0f;           // spec+0x000 (DB+0x524)
    float total_mass = 0.0f;       // C+0x44 = mass + 2 * (front wheel + rear wheel mass) (FUN_001646D0)
    // phys+0x950 (DB+0x474): 0 = FWD, 1 = RWD, 4WD: 2 = the split moves with the wheel speeds, 3 = fixed split, 4 and 5 = centre
    // differential driven by the wheel speeds.
    uint32_t drive_layout = 4;
    float front_share = 0.5f;      // spec+0x0B4 (DB+0x47C or the setting): front torque share of a 4WD car; also in N and reverse
    float split_gain = 0.0f;       // spec+0x0BC: layout 2, share moved to the front per rad/s
    int flame_level = 5;           // phys+0x9CC: 5 for the rival cars (DB+0x2E0 = 2), otherwise the part level; exhaust flames from 3 on
    float rev_ramp = 0.0f;         // spec+0x4F0 = 1 / DB+0x53C: ramp of the reverse throttle (/s)
    uint32_t gear_count = 6;       // spec+0x4F4 (DB+0x480)
    float gear_ratios[9] = {};     // spec+0x61C.. (DB+0x490..): 0=R, 1=N(dup), 2..=1..6 (or idx=gear)
    float gear_eff[9] = {};        // spec+0x5DC.. (DB+0x1C8..): per-gear factor for automatic upshifts
    float auto_up[9] = {};         // phys+0xA38..: driven wheel speed (rad/s) for automatic upshift from gear g
    float final_drive = 4.756f;    // spec+0x640 (DB+0x484)

    float max_rpm = 12800.0f;      // spec+0x4F8 (DB+0x59C)
    float redline_rpm = 10500.0f;  // spec+0x500 (DB+0x5A4)
    float idle_rpm = 800.0f;       // DB+0x568
    float idle_frac = 0.0625f;     // spec+0x65C = idle_rpm / max_rpm
    float redline_frac = 0.8203f;  // spec+0x504 = clamp(redline_rpm / max_rpm, 0, 1)

    float torque_curve[33] = {};   // spec+0x50C..+0x58C (DB+0x5AC..; entry 32 is read when the rounded index reaches 31 -> FUN_00167B20 reads +0x58C)
    float peak_torque = 547.546f;  // spec+0x58C/+0x590 (DB+0x5A8)
    float torque_scale = 0.9f;     // spec+0x610 (DB+0x630)
    float engine_brake_scale = 1.0f; // spec+0x614 (DB+0x634)
    float engine_inertia = 0.0f;   // spec+0x60C = 2e-5 * (sum(curve) * peak_torque)
    float flywheel_inertia = 0.13968f; // spec+0x618 (DB+0x638)

    bool turbo = true;             // spec+0x644 (DB+0x63C != 0)
    bool turbo_alt = false;        // spec+0x645 (DB+0x3D0 != 0 -> DB+0x650)
    float boost_time_inv = 5.0f;   // spec+0x650 = 1.0f / DB+0x640
    float boost_max = 2.0f;        // spec+0x654 (DB+0x644)
    float boost_drop = 0.22f;      // spec+0x64C (DB+0x64C)

    float shift_times[9] = {};     // spec+0x660..+0x680 (DB+0x4FC..)
    float drag_coeff = 0.0f;       // spec+0x708 = spec+0x34 * spec+0x38
    float drag_lat_coeff = 0.0f;   // spec+0x70C = spec+0x30 * spec+0x34
    float drag_scale = 0.29f;      // spec+0x710 (DB+0x54C)
    float downforce_f = 0.0502f;   // spec+0x714 (DB+0x540 * 0.0009277429)
    float downforce_r = 0.1004f;   // spec+0x718 (DB+0x544 * 0.0009277429)

    float wheel_radius_f = 0.0f;   // S_f+0x34 (S_f = spec+0x150, S_r = spec+0x260)
    float wheel_radius_r = 0.0f;   // S_r+0x34
    float wheelbase = 2.4f;         // spec+0x004 (DB+0x528)
    float lsd_f[3] = {};            // S_f+0x104: limited-slip differential: locking on the throttle, off it, preload (N m)
    float lsd_r[3] = {};            // S_r+0x104
    float tyre_load[2] = {7521.6f, 7521.6f};   // T+0x90 * T+0x8C per axle: nominal load of the tyre (N)
    float tyre_grip_f = 0.0f;      // T_f+0x60
    float tyre_grip_r = 0.0f;      // T_r+0x60
    float tyre_wear_rate[2] = {};  // S+0xB4
    float tyre_wear_loss[2] = {};  // S+0xB8: part of the grip lost at full wear
    float wheel_inertia_f = 0.0f;  // S_f+0xC8 = wheel mass * radius^2 (both wheels of the axle)
    float wheel_inertia_r = 0.0f;  // S_r+0xC8
    float surface_mu[2][9] = {};   // front / rear tyres, per surface kind (C+0x160C / +0x16E4 + 0x18 * kind)
    float camber_f_rad = 0.0f;     // -(S_f+0xCC)
    float camber_r_rad = 0.0f;     // -(S_r+0xCC)
    float hub_f[3] = {};           // S_f+0x50: tyre contact point in the car frame (forward, up, side of the left wheel < 0)
    float hub_r[3] = {};           // S_r+0x50

    // Stage 2 steering, suspension, and rigid body constants (FACT from race_driving_stage2.md).
    float steer_rate_out = 0.0f;     // spec+0x13C (/s)
    float steer_rate_in = 0.0f;      // spec+0x140 (/s)
    float max_steer_rad = 0.0f;      // spec+0x144
    float steer_speed_c = 0.0f;      // spec+0x148
    float toe_f = 0.0f;              // spec+0x220 (rad)
    float toe_r = 0.0f;              // spec+0x330 (rad)

    float susp_mass_f = 0.0f;        // S_f+0x60: effective body mass at the wheel (kg)
    float susp_mass_r = 0.0f;        // S_r+0x60
    float susp_inv_mass_f = 0.0f;    // S_f+0x64
    float susp_inv_mass_r = 0.0f;    // S_r+0x64
    float susp_k_f = 0.0f;           // S_f+0x6C (N/m)
    float susp_k_r = 0.0f;           // S_r+0x6C (N/m)
    float susp_c_comp_f = 0.0f;      // S_f+0x70 (N*s/m)
    float susp_c_comp_r = 0.0f;      // S_r+0x70 (N*s/m)
    float susp_c_reb_f = 0.0f;       // S_f+0x74 (N*s/m)
    float susp_c_reb_r = 0.0f;       // S_r+0x74 (N*s/m)
    float susp_bump_f = 0.0f;        // S_f+0x78 (m)
    float susp_bump_r = 0.0f;        // S_r+0x78 (m)
    float susp_min_f = 0.0f;         // S_f+0x7C (m)
    float susp_min_r = 0.0f;         // S_r+0x7C (m)
    float susp_preload_f = 0.0f;     // S_f+0x80: static load of one wheel (N)
    float susp_preload_r = 0.0f;     // S_r+0x80
    float antiroll_f = 0.0f;         // S_f+0x84 (N/m)
    float antiroll_r = 0.0f;         // S_r+0x84 (N/m)

    // Brake and ABS parameters (BUILD.TOC 2870 -> spec+0x84/88/8C/90/138 -> FUN_001646D0 / FUN_00165C90 / FUN_00165DA0).
    float brake_str_f = 2.52f;       // spec+0x84 (DB+0x10C)
    float brake_str_r = 2.52f;       // spec+0x88 (DB+0x11C)
    float abs_f = 0.7f;              // spec+0x8C (DB+0x110); slip threshold = 1 - abs_f
    float abs_r = 0.7f;              // spec+0x90 (DB+0x120); slip threshold = 1 - abs_r
    int drive_icon = 0;              // car_tuning.h
    int speed_dial = 1;              // DB+0x3D8: dial of the speedometer (race_hud.h)
    int tach_type = 15;              // DB+0x3D9: dial of the rev counter (race_hud.h)
    float disc_max = 800.0f;         // spec+0xA4 (DB+0x128): highest brake disc temperature, C
    float disc_fade = 650.0f;        // spec+0xA8 (DB+0x12C): the BRAKE bar fills above it
    float handbrake_str = 0.0f;      // spec+0x94 (DB+0x138); rear wheels, 0 = no handbrake
    float brake_bias = 0.5f;         // spec+0x138 (DB+0x140); front share (0..1)
    bool abs_enabled = true;         // phys+0x95A (ABS assist flag, record+0x57)
    bool tcs_enabled = false;        // phys+0x959 (record+0x56, the setting 0..10)
    float tcs_slip = 1.0f;           // phys+0x964: slip ratio of the driven wheels above which the traction control works

    float body_inertia[3] = {};      // spec+0x40..0x48: roll, yaw, pitch
    float body_inv_inertia[3] = {};  // 1 / body_inertia
    float box_min[3] = {};           // spec+0x6E0: collision box in the car frame (forward, up, side)
    float box_max[3] = {};           // spec+0x6F0
    double hub_drop() const { return -0.5 * (static_cast<double>(hub_f[1]) + hub_r[1]); }   // body origin above the mean wheel hub
    float com_x = 0.0f;              // spec+0x60: centre of mass before the body origin (the middle of the wheelbase)
    float com_y = 0.0f;              // spec+0x64 = rb+0xC4: the same, above it
    // The body origin of a state: pos = centre of mass, rot = forward, up, side (FUN_0016DF60).
    std::array<double, 3> body_position(const double pos[3], const float rot[9]) const {
        std::array<double, 3> p{};
        for (int i = 0; i < 3; ++i) p[i] = pos[i] - static_cast<double>(com_x) * rot[i] - static_cast<double>(com_y) * rot[3 + i];
        return p;
    }
};

// Alignment settings of the save car record (record+0x58..0x5B, 0x68, 0x69), used by FUN_00174ED0.
struct CarTune {
    int8_t toe_f = 0, toe_r = 0;        // 0.5 mm steps at the tyre edge
    int8_t camber_f = 0, camber_r = 0;  // 0.25 deg steps
    int8_t split_set = 0, split_rear = 0;  // record+0x68 / 0x69: torque split setting of a 4WD car, rear share in 1/20
    int flame_part = 0;                    // record+0x1B: level of the part behind the exhaust flames
    const uint8_t* record = nullptr;       // the whole record (car_tuning.h): parts and the other settings; null = a stock car
    bool rival = false;                    // race entry +0x6A0 bit 2, the car of a rival: lower centre of mass, the same grip on every road
    bool keep_tyres = false;               // RECORD TOUR: its own tyres are on the car, FUN_002C3A50 is not called
};

struct CarInput {
    float throttle = 0.0f;     // 0..1 after the response curve (drive_input.h)
    float brake = 0.0f;        // 0..1
    float handbrake = 0.0f;    // 0..1 (phys+0x138: rear brakes, opens the clutch)
    float steer = 0.0f;        // in[2], +1 = left, -1 = right
    bool reverse = false;      // L1 held (button word 0x200)
    bool cross_up = false;     // CROSS edge-triggered (shift up)
    bool square_down = false;  // SQUARE edge-triggered (shift down)
    bool automatic = false;    // AT gearbox (shift assist)
    bool shift_hold = false;   // shift up/down held (locks AT gear and opens low-rev braking clutch)
    bool no_ramp = false;      // D/A SET UP OFF: skip throttle/brake FIR filters
    bool from_driver = false;  // written by a computer driver: takes effect in this step, not in the next one
    uint8_t steer_type = 0;    // 0 = digital ramp (FUN_00166B40), 2 = analog sine map (FUN_00166840)
};

// One wall contact that pushed the car (contact node of FUN_001574B0).
struct WallHit {
    float impulse = 0.0f;   // along the normal, without the restitution
    ee::V3 normal, point;
};

struct CarPhysicsState {
    // World pose and rigid-body state
    double pos[3] = {0.0, 0.0, 0.0};
    float origin[3] = {};       // origin of the body frame when placed is set, otherwise it follows from pos
    bool placed = false;        // no step since reset()
    float vel[3] = {0.0f, 0.0f, 0.0f};
    float vel_avg[3] = {0.0f, 0.0f, 0.0f};      // displacement velocity of the last frame (phys+0x40 source, tyre slip input)
    float quat[4] = {0.0f, 0.0f, 0.0f, 1.0f}; // body quaternion (x, y, z, w)
    float lin_mom[3] = {0.0f, 0.0f, 0.0f};    // body+0xB0: linear momentum, vel = lin_mom / mass
    float omega[3] = {0.0f, 0.0f, 0.0f};      // world angular velocity (rad/s)
    float ang_mom[3] = {0.0f, 0.0f, 0.0f};    // body+0x190: world angular momentum L (the primary rotational state); omega = IinvWorld * L (FUN_0016E9B0 / FUN_0016EC70)
    float forward[3] = {0.0f, 0.0f, -1.0f};
    float speed_ms = 0.0f;      // phys+0x40 (m/s)
    float accel_ms2 = 0.0f;     // longitudinal acceleration (m/s^2)
    float yaw_rad = 0.0f;       // heading atan2(F.x, -F.z) (rad, increases turning right)
    float yaw_rate = 0.0f;      // phys+0xC30 (rad/s about road normal)

    // Steering & slip
    float steer_s = 0.0f;       // phys+0x128 (-1..1)
    float steer_pad = 0.0f;     // steering input of the last frame, used by the next step
    float steer_angle = 0.0f;   // phys+0x140 (rad, positive = right turn)
    float steer_vis = 0.0f;     // phys+0x14C (rad, smoothed visual front-wheel steer angle, FUN_0016C200)
    float slip_est = 0.0f;      // phys+0x6C
    float slip_end = 0.0f;      // the same value at the end of the last step, read by the steering ramp
    float body_roll = 0.0f;     // phys+0x68 (rad)

    // Drivetrain & engine
    int gear = 0;               // phys+0x8DC: -1=R, 0=N, 1..6
    int old_gear = 0;           // phys+0x8E0
    float cvt_ratio = 0.0f;     // phys+0x900: present ratio of a car with one gear (CVT), without the final drive
    float clutch = 0.0f;        // phys+0x8E8 (0..1)
    float shift_timer = 0.0f;   // phys+0x8EC (s)
    float shift_inv = 3.3333333f; // 1 / launch clutch time (spec+0x684)
    float rpm = 0.0f;         // phys+0x8BC
    float rpm_frac = 0.0f;   // phys+0x8C4 = rpm / max_rpm
    float omega_e = 0.0f;       // phys+0x8B4 (rad/s)
    float wheel_omega[4] = {};  // phys+0x2A4 (FL, FR, RL, RR) (rad/s)
    float wheel_spin[4] = {};   // phys+0x1CC (rad, wrapped [-pi, pi])
    float wheel_fy[4] = {};     // phys+0x2CC (N, lateral force for toe compliance)
    float wheel_load[4] = {};
    float wheel_slip_speed[4] = {};  // wheel+0x314 (m/s): |hub velocity - rolling velocity| of the last substep (tyre wear input, FUN_00169110)
    float wheel_slip_x[4] = {};      // wheel+0x108: signed longitudinal slip ratio (negated when vx < 0; < 0 = braking slip)
    int tcs_count = 0;               // phys+0x960: frames of wheel spin (0..29), traction control
    float wheel_slip_y[4] = {};      // wheel+0x104: lateral slip ratio (-vlat / den)
    bool abs_active[4] = {};         // per-wheel ABS release active on last substep (FUN_00165DA0)
    float ground_point[4][3] = {};   // road under each wheel (C+0x1460 + 0x60 * w)
    float wheel_contact_pos[4][3] = {}; // wheel+0x250: contact point used by AI speed scale (3.6)
    float ground_shade[3] = {1.0f, 1.0f, 1.0f};   // mean road colour under the wheels
    uint8_t wheel_kind[4] = {};
    int32_t wheel_strip[4] = {-1, -1, -1, -1};   // road strip under each wheel at the end of the last step
    float boost_bar = 0.0f;     // phys+0xB90
    float boost_fac = 1.0f;     // phys+0xB98
    bool started = false;       // first controlled (post-GO) frame has run
    float w_mean_prev = 0.0f;   // phys+0x8A0: mean of the axle mean wheel speeds after the previous substep
    float susp_z[4] = {};       // wheel+0x1B0: wheel travel state of the unsprung masses (m)
    float tyre_wear = 0.0f;     // wheel+0x120 (0..1, the same on all four wheels)
    float tyre_grip[2] = {};    // T+0x60: front / rear grip with the wear
    float brake_x[4] = {};      // wheel+0x280: force the brake disc applied in the last substep (N)
    float disc_temp[4] = {20.0f, 20.0f, 20.0f, 20.0f};   // wheel+0x288 (C)
    float brake_heat = 0.0f;    // phys+0xCA0 (0..100): the BRAKE bar; hot brakes are weaker
    bool held = false;          // phys+0xB80: frozen at a standstill
    bool airborne = false;      // C+0xC44: no wheel had contact in the last step
    float rev_cut_timer = 0.0f; // phys+0x8D4 (s)
    bool rev_cut = false;       // phys+0x8D8
    float thr_eng = 0.0f, thr_eng_prev = 0.0f;   // phys+0x9C4 / 0x9C8: throttle at the engine (rev limiter and shifts included)
    bool shifted = false;       // phys+0x8F9: a gear change by button started in this frame
    float flame_charge = 0.0f;  // phys+0x9B4
    float flame_scale = 0.0f;   // phys+0x9BC, 0 = no exhaust flame in this frame (phys+0x9B8)

    // Body pose (rows F, U, Right of the car matrix, phys+0x10..) and the chase-camera filter state (race_camera_model.md).
    float rot[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    float cam_q[4] = {0, 0, 0, 1};  // filtered camera quaternion (x, y, z, w): q = norm(0.07 * q_car + 0.93 * q_prev)
    float road_normal[3] = {0.0f, 1.0f, 0.0f};

    // Wall collision state (shape of the previous world step, contacts of the last step)
    Obb box_prev, box_now;
    ee::V3 world_push;      // body+0x120: sum of the pushes of this round
    bool box_valid = false;
    float box_b80 = 0.0f;   // collision-body +0x80 = -min over the wheels of wheel+0x1B0 at the start of the step (FUN_0016CF00); sets the box bottom
    WallHit wall_hits[4];
    int wall_hit_count = 0;
    uint8_t contact_bits = 0;   // car+0x18F1: 1 = car, 2 = wall, 4 = other

    // Multipliers (rival_drive.md section 5); defaults keep single-car physics bit-identical.
    float drag_mult = 1.0f;     // car+0x96C (slipstream, aero drag)
    float grip_mult = 1.0f;     // car+0x970 (AI tyre grip)
    float torque_mult = 1.0f;   // car+0x974 (AI on-throttle engine torque)

    // Filtered inputs
    float thr_hist[15] = {};
    int thr_idx = 0;
    float throttle = 0.0f;      // phys+0x12C (quantised u8/255)
    float rev_throttle = 0.0f;  // phys+0x130
    int idle_frames = 0;        // frames below 3 km/h without a throttle (60 = brake hold)
    float brk_hist[4] = {};
    int brk_idx = 0;
    float brake = 0.0f;         // phys+0x134 (quantised u8/255)
    float handbrake = 0.0f;     // phys+0x138 (quantised u8/255)
};

// Quaternion (x, y, z, w) of a car matrix given as rows forward, up, right.
void quat_from_rot(const float r[9], float q[4]);

// Torque lost by a worn engine in whole percent, 0..30 (FUN_0032C7B0), from the wear (record+0xC8, 0..100) and the distance (record+0xCC).
int engine_wear_percent(const uint8_t* record);

class CarPhysics {
public:
    // course: race+4, weather: race+6 (tyres and grip of the road).
    bool load_spec(const IFileSource& game, uint32_t car_id, const CarTune& tune, int course, int weather, std::string& err);
    void set_collision(const CourseCollision* col) { col_ = col; }

    // slot: start point of the course line; ahead, behind: its neighbours in the driving direction; right, left:
    // the course edges there. shift: from the slot on the centre line to the lane of the car.
    void reset(const float slot[3], const float ahead[3], const float behind[3], const float right[3], const float left[3], const float* shift = nullptr);

    // Advances physics by one 1/60 s frame (10 substeps of 1/600 s).
    // Before GO (control_active == false) the car stands in N with the brake held; the throttle and the steering work.
    // world_done: the caller has run the world step of this frame (a race of two cars), otherwise it is part of the step.
    void step(const CarInput& in, bool control_active, bool world_done = false);

    // The car of a rival rubs less along the walls (body+0x10C, set from bit 1 of the car record +0x6A0).
    void set_rival(bool on) { rival_ = on; }

    // World step (FUN_00158960) in parts: the collision box of the frame, the walls, the end.
    void world_begin();
    void world_walls();
    void world_end();

    const CarSpec& spec() const { return spec_; }
    float front_share_now() const { return front_share_now_; }   // phys+0x7D4: torque share of the front axle in the last step
    const CarPhysicsState& state() const { return st_; }
    CarPhysicsState& state_mut() { return st_; }
    ee::V3 body_origin() const;
    Obb box_pose() const;
    void push_box(const ee::V3& dp);                // moves the car and its box, the push is added to world_push (FUN_00157DD0)
    void set_centre(const ee::V3& pos);             // moves the car without its box (FUN_0016F390)
    void apply_contact_impulse(const ee::V3& dP, const ee::V3& dL);
    void reset_camera_filter();   // the camera behind the car starts anew from the pose of the car

private:
    CarSpec spec_;
    CarPhysicsState st_;
    bool rival_ = false;
    const CourseCollision* col_ = nullptr;
    float front_share_now_ = 0.0f;
    void update_camera_filter();
    ee::F engine_torque();
    void turn_engine(ee::F dw);
    void exhaust_flame();
    void brake_discs();
    void gearbox(const CarInput& in, ee::F v_fwd);
    void steer_ramp(float target);
    static ee::F slip_angle(const ee::V3& vel, const ee::V3& A, const ee::V3& Bg);
    void end_slip();
    void steer_analog(float target);
    void steer_geometry(bool lock_max);
    static void clamp_spin(ee::V3& L, ee::V3& om);
    void pad_filter(const CarInput& in, bool force_brake);
};

}  // namespace game
