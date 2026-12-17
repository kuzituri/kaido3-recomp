#pragma once
// Stage 1 driving physics (straight-line acceleration, MT, flat road):
// Port of FUN_0016CF00 (pre-substep, 10 substeps of 1/600 s, post-substep) from
// C:\Users\kuzit\AppData\Local\Temp\claude\s\277779142609\scratchpad\sonnet_drv\stage1.md
// and p1.c..p11.c.
//
// Spec is loaded from BUILD.TOC 2870 (car DB record, stride 0x1C00, spec+Y = DB+Y+0x280).
// TODO(car_physics): apply save-dependent tuning/wear (FUN_00173630, FUN_00174ED0).
#include <cstdint>
#include <string>

#include "vfs/file_source.h"

namespace game {

struct CarSpec {
    uint32_t car_id = 247;
    float mass = 908.0f;           // spec+0x000 (DB+0x524)
    float total_mass = 1016.0f;    // GUESS: phys+0x44 = mass + 108 kg (driver/fluids/extras)
    uint32_t drive_layout = 4;     // phys+0x950 (DB+0x474): 0=FWD, 1=RWD, else 4WD
    uint32_t gear_count = 6;       // spec+0x4F4 (DB+0x480)
    float gear_ratios[9] = {};     // spec+0x61C.. (DB+0x490..): 0=R, 1=N(dup), 2..=1..6 (or idx=gear)
    float final_drive = 4.756f;    // spec+0x640 (DB+0x484)

    float max_rpm = 12800.0f;      // spec+0x4F8 (DB+0x59C)
    float redline_rpm = 10500.0f;  // spec+0x500 (DB+0x5A4)
    float idle_rpm = 800.0f;       // DB+0x568
    float idle_frac = 0.0625f;     // spec+0x65C = idle_rpm / max_rpm
    float redline_frac = 0.8203f;  // spec+0x504 = clamp(redline_rpm / max_rpm, 0, 1)

    float torque_curve[32] = {};   // spec+0x50C..+0x588 (DB+0x5AC..)
    float peak_torque = 547.546f;  // spec+0x58C/+0x590 (DB+0x5A8)
    float torque_scale = 0.9f;     // spec+0x610 (DB+0x630)
    float engine_brake_scale = 1.0f; // spec+0x614 (DB+0x634)
    float engine_inertia = 0.25077f; // spec+0x60C = 2e-5 * sum(curve) * peak_torque
    float flywheel_inertia = 0.13968f; // spec+0x618 (DB+0x638)

    bool turbo = true;             // spec+0x644 (DB+0x63C != 0)
    bool turbo_alt = false;        // spec+0x645 (DB+0x3D0 != 0 -> DB+0x650)
    float boost_time_inv = 5.0f;   // spec+0x650 = 1.0f / DB+0x640
    float boost_max = 2.0f;        // spec+0x654 (DB+0x644)
    float boost_drop = 0.22f;      // spec+0x64C (DB+0x64C)

    float shift_times[9] = {};     // spec+0x660..+0x680 (DB+0x4FC..)
    float drag_coeff = 2.24875f;   // spec+0x708
    float drag_scale = 0.29f;      // spec+0x710 (DB+0x54C)
    float downforce_f = 0.0502f;   // spec+0x714 (DB+0x540 * 0.0009277429)
    float downforce_r = 0.1004f;   // spec+0x718 (DB+0x544 * 0.0009277429)

    float wheel_radius_f = 0.3179f; // S_f+0x34
    float wheel_radius_r = 0.3179f; // S_r+0x34
    float wheelbase = 2.4f;         // spec+0x004 (DB+0x528)
    float tyre_grip_f = 1.071f;     // T_f+0x60
    float tyre_grip_r = 1.071f;     // T_r+0x60
    // Fix I: per-axle wheel inertia (T_f+0x6C / T_r+0x6C, FUN_0016A190 / FUN_0016AF40).
    float wheel_inertia_f = 2.82969f;
    float wheel_inertia_r = 2.62757f;
    // Fix G: surface mu (asphalt surface table +0xC, FUN_0016B8B0).
    float surface_mu = 1.28f;
    // Fix H: alignment camber angle in rad (spec+0x21C / +0x32C, FUN_0016B8B0).
    float camber_f_rad = 0.0349066f;
    float camber_r_rad = 0.0596321f;
};

struct CarInput {
    bool r2_throttle = false;  // R2 digital press (0xFF -> 1.0)
    bool l2_brake = false;     // L2 digital press (0xFF -> 1.0)
    bool cross_up = false;     // CROSS edge-triggered (shift up)
    bool square_down = false;  // SQUARE edge-triggered (shift down)
};

struct CarPhysicsState {
    // World pose (stage 1: straight along initial heading)
    double pos[3] = {0.0, 0.0, 0.0};
    float forward[3] = {0.0f, 0.0f, -1.0f};
    float speed_ms = 0.0f;      // phys+0x40 (m/s)
    float accel_ms2 = 0.0f;     // longitudinal acceleration (m/s^2)

    // Drivetrain & engine
    int gear = 0;               // phys+0x8DC: -1=R, 0=N, 1..6
    int old_gear = 0;           // phys+0x8E0
    float clutch = 1.0f;        // phys+0x8E8 (0..1)
    float shift_timer = 0.0f;   // phys+0x8EC (s)
    float rpm = 800.0f;         // phys+0x8BC
    float omega_e = 0.0f;       // phys+0x8B4 (rad/s)
    float wheel_omega[4] = {};  // phys+0x2A4 (FL, FR, RL, RR) (rad/s)
    float wheel_spin[4] = {};   // phys+0x1CC (rad, wrapped [-pi, pi])
    float boost_bar = 1.0f;     // phys+0xB90
    float boost_fac = 1.0f;     // phys+0xB98
    float rev_cut_timer = 0.0f; // phys+0x8D4 (s)

    // Body pose (rows F, U, Right of the car matrix, phys+0x10..) and the chase-camera filter state (race_camera_model.md).
    float rot[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    float cam_q[4] = {0, 0, 0, 1};  // filtered camera quaternion (x, y, z, w): q = norm(0.07 * q_car + 0.93 * q_prev)
    float start_rot[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    double start_y = 0.0;
    float start_yaw = 0.0f;
    float pitch_off = 0.0f;     // body pitch above the start pitch (rad, nose up)
    float y_off = 0.0f;         // body height above the start height (m)
    bool launched = false;
    // Filtered inputs
    float thr_hist[15] = {};
    int thr_idx = 0;
    float throttle = 0.0f;      // phys+0x12C (quantised u8/255)
    float brk_hist[4] = {};
    int brk_idx = 0;
    float brake = 0.0f;         // phys+0x134 (quantised u8/255)
};

class CarPhysics {
public:
    bool load_spec(const IFileSource& game, uint32_t car_id, std::string& err);
    // start_rot: optional rows F, U, Right (9 floats) of the settled start car matrix.
    void reset(const double start_pos[3], const float start_forward[3], const float* start_rot = nullptr);

    // Advances physics by one 1/60 s frame (10 substeps of 1/600 s).
    // Before GO (control_active == false), input is zeroed so the car stays at idle/N.
    void step(const CarInput& in, bool control_active);

    const CarSpec& spec() const { return spec_; }
    const CarPhysicsState& state() const { return st_; }

private:
    CarSpec spec_;
    CarPhysicsState st_;
    void update_pose();
};

}  // namespace game
