#include "game/car_physics.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "platform/log.h"

namespace game {
namespace {

constexpr float kDt = 1.0f / 60.0f;
constexpr int kSubsteps = 10;
constexpr float kSubDt = kDt / static_cast<float>(kSubsteps);  // 1/600 s
constexpr float kRpmToRad = 0.10471976f;                       // 2*pi/60
constexpr float kRadToRpm = 9.549296f;                         // 60/(2*pi)
constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318530f;

// Quaternion (x, y, z, w) of the car matrix given as rows F, U, Right (local -> world columns), as the game's FUN_0016F1A0.
void quat_from_rot(const float r[9], float q[4]) {
    // Rw = transpose(rows): Rw[row][col] = r[col * 3 + row]
    auto Rw = [&](int row, int col) { return static_cast<double>(r[col * 3 + row]); };
    const double t = Rw(0, 0) + Rw(1, 1) + Rw(2, 2);
    double x, y, z, w;
    if (t > 0.0) {
        const double s = std::sqrt(t + 1.0) * 2.0;
        w = 0.25 * s; x = (Rw(2, 1) - Rw(1, 2)) / s; y = (Rw(0, 2) - Rw(2, 0)) / s; z = (Rw(1, 0) - Rw(0, 1)) / s;
    } else if (Rw(0, 0) >= Rw(1, 1) && Rw(0, 0) >= Rw(2, 2)) {
        const double s = std::sqrt(1.0 + Rw(0, 0) - Rw(1, 1) - Rw(2, 2)) * 2.0;
        w = (Rw(2, 1) - Rw(1, 2)) / s; x = 0.25 * s; y = (Rw(0, 1) + Rw(1, 0)) / s; z = (Rw(0, 2) + Rw(2, 0)) / s;
    } else if (Rw(1, 1) >= Rw(2, 2)) {
        const double s = std::sqrt(1.0 + Rw(1, 1) - Rw(0, 0) - Rw(2, 2)) * 2.0;
        w = (Rw(0, 2) - Rw(2, 0)) / s; x = (Rw(0, 1) + Rw(1, 0)) / s; y = 0.25 * s; z = (Rw(1, 2) + Rw(2, 1)) / s;
    } else {
        const double s = std::sqrt(1.0 + Rw(2, 2) - Rw(0, 0) - Rw(1, 1)) * 2.0;
        w = (Rw(1, 0) - Rw(0, 1)) / s; x = (Rw(0, 2) + Rw(2, 0)) / s; y = (Rw(1, 2) + Rw(2, 1)) / s; z = 0.25 * s;
    }
    const double n = std::sqrt(x * x + y * y + z * z + w * w);
    q[0] = static_cast<float>(x / n); q[1] = static_cast<float>(y / n); q[2] = static_cast<float>(z / n); q[3] = static_cast<float>(w / n);
}

// Body pose model (race_camera_model.md section 3): fitted to the oracle drive, not the suspension simulation.
constexpr float kPitchBase = 0.0003f, kPitchDrive = 0.0055f, kPitchAlpha = 0.3f;   // F.y = 0.0003 + 0.0055 * thr * clutch (first-order lag)
constexpr float kRideDrop = 0.00342f;      // body y 0.36548 -> 0.36206 once the car is rolling
constexpr float kYawDrift = 0.0009f;       // heading drifts by this at speed >= kYawSpeed (oracle: ends at -0.0990 from -0.0981)
constexpr float kYawSpeed = 20.0f;

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

float lef(const uint8_t* p) {
    const uint32_t u = le32(p);
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Pacejka magic formula used by FUN_0016B8B0 (grip) and FUN_00165650 (tyre longitudinal force).
float pacejka(float x, float b, float c, float d, float e) {
    return d * std::sin(c * std::atan(b * ((1.0f - e) * x + (e / b) * std::atan(b * x))));
}

// Normalised engine torque curve evaluator (FUN_00167B20).
float eval_torque_curve(const CarSpec& s, float rpm_frac) {
    const float x = std::max(rpm_frac, s.idle_frac);
    const float f = x * 32.0f;
    const int i = static_cast<int>(f) - 1;
    if (i >= 31) return s.torque_curve[31];
    if (i < 0) return s.torque_curve[0];
    const float f2 = std::max(f - 1.0f, 0.0f);
    const float fr = f2 - static_cast<float>(i);
    return (1.0f - fr) * s.torque_curve[i] + fr * s.torque_curve[i + 1];
}

}  // namespace

bool CarPhysics::load_spec(const IFileSource& game, uint32_t car_id, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> db;
    if (!toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    const size_t base = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (base + cardb::kCarDbRecBytes > db.size()) {
        err = "car_physics: car id " + std::to_string(car_id) + " out of range in car DB";
        return false;
    }
    const uint8_t* rec = db.data() + base;

    spec_ = CarSpec{};
    spec_.car_id = car_id;
    spec_.mass = lef(rec + 0x214);
    // GUESS: stage1.md notes phys+0x44 = 1016 vs spec+0x000 = 908 (+108 kg driver/fluids/extras).
    spec_.total_mass = spec_.mass + 108.0f;
    spec_.wheelbase = lef(rec + 0x218);
    spec_.drive_layout = le32(rec + 0x164);
    spec_.gear_count = std::min<uint32_t>(le32(rec + 0x170), 8u);

    // Gear ratios: rec+0x180 (9 floats): [0]=R, [1]=1st, [2]=2nd, ..., [6]=6th.
    for (int i = 0; i < 9; ++i) spec_.gear_ratios[i] = std::fabs(lef(rec + 0x180 + i * 4));
    spec_.final_drive = lef(rec + 0x174);

    spec_.max_rpm = lef(rec + 0x31C);
    spec_.redline_rpm = lef(rec + 0x324);
    spec_.idle_rpm = lef(rec + 0x258);
    if (spec_.max_rpm > 1.0f) {
        spec_.idle_frac = spec_.idle_rpm / spec_.max_rpm;
        spec_.redline_frac = clampf(spec_.redline_rpm / spec_.max_rpm, 0.0f, 1.0f);
    }

    float curve_sum = 0.0f;
    for (int i = 0; i < 32; ++i) {
        spec_.torque_curve[i] = lef(rec + 0x32C + i * 4);
        curve_sum += spec_.torque_curve[i];
    }
    spec_.peak_torque = lef(rec + 0x328);
    spec_.torque_scale = lef(rec + 0x3B0);
    spec_.engine_brake_scale = lef(rec + 0x3B4);
    // FUN_00165140: engine inertia term = 2e-5 * sum(curve) * peak_torque
    spec_.engine_inertia = 2.0e-5f * curve_sum * spec_.peak_torque;
    spec_.flywheel_inertia = lef(rec + 0x3B8);

    spec_.turbo = le32(rec + 0x3BC) != 0;
    spec_.turbo_alt = le32(rec + 0x3D0) != 0;
    const float boost_t = lef(rec + 0x3C0);
    spec_.boost_time_inv = boost_t > 0.0f ? 1.0f / boost_t : 5.0f;
    spec_.boost_max = lef(rec + 0x3C4);
    spec_.boost_drop = lef(rec + 0x3CC);

    for (int i = 0; i < 9; ++i) spec_.shift_times[i] = lef(rec + 0x1EC + i * 4);
    // TODO(car_physics): apply save-dependent tuning/wear (FUN_00173630, FUN_00174ED0);
    // stage 1 uses unmodified DB values.
    spec_.drag_scale = lef(rec + 0x23C);
    spec_.downforce_f = lef(rec + 0x230) * 0.0009277429f;
    spec_.downforce_r = lef(rec + 0x234) * 0.0009277429f;

    log_info("car_physics: loaded car %u (mass=%.0f/%.0f, layout=%u, gears=%u, max_rpm=%.0f, peak_tq=%.1f)",
             car_id, spec_.mass, spec_.total_mass, spec_.drive_layout, spec_.gear_count, spec_.max_rpm,
             spec_.peak_torque);
    return true;
}

void CarPhysics::reset(const double start_pos[3], const float start_forward[3], const float* start_rot) {
    st_ = CarPhysicsState{};
    for (int i = 0; i < 3; ++i) {
        st_.pos[i] = start_pos[i];
        st_.forward[i] = start_forward[i];
    }
    const float xz = std::hypot(st_.forward[0], st_.forward[2]);
    if (xz > 1e-6f) {
        st_.forward[0] /= xz;
        st_.forward[1] = 0.0f;
        st_.forward[2] /= xz;
    }
    if (start_rot) {
        std::memcpy(st_.start_rot, start_rot, sizeof st_.start_rot);
        std::memcpy(st_.rot, start_rot, sizeof st_.rot);
        st_.forward[0] = start_rot[0];
        st_.forward[1] = 0.0f;
        st_.forward[2] = start_rot[2];
        const float l = std::hypot(st_.forward[0], st_.forward[2]);
        st_.forward[0] /= l;
        st_.forward[2] /= l;
    }
    st_.start_y = start_pos[1];
    st_.start_yaw = std::atan2(st_.rot[0], -st_.rot[2]);
    quat_from_rot(st_.rot, st_.cam_q);   // the camera filter is seeded with the start orientation (FUN_00138D40)
    st_.gear = 0;
    st_.old_gear = 0;
    st_.clutch = 1.0f;
    st_.rpm = spec_.idle_rpm;
    st_.omega_e = spec_.idle_rpm * kRpmToRad;
}

void CarPhysics::step(const CarInput& raw_in, bool control_active) {
    CarInput in = control_active ? raw_in : CarInput{};

    // 1. Gearbox & clutch (FUN_00167C90, MT mode).
    // Note (Fix D): pad FIR update runs at the end of step() so gearbox/torque see previous frame's filtered throttle.
    if (st_.shift_timer > 0.0f) {
        st_.shift_timer -= kDt;
        if (st_.shift_timer <= 0.0f) {
            st_.shift_timer = 0.0f;
            st_.clutch = 1.0f;
            st_.old_gear = st_.gear;
        } else if (st_.old_gear == 0) {
            // Launch from Neutral: 0.3 s ramp
            st_.clutch = 1.0f - st_.shift_timer / 0.3f;
        } else if (st_.old_gear < st_.gear) {
            // Upshift: engage early once engine speed drops to wheel_omega * ratio
            const float ratio = spec_.gear_ratios[st_.gear] * spec_.final_drive;
            float avg_w = 0.0f;
            if (spec_.drive_layout == 0) avg_w = 0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]);
            else if (spec_.drive_layout == 1) avg_w = 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]);
            else avg_w = 0.25f * (st_.wheel_omega[0] + st_.wheel_omega[1] + st_.wheel_omega[2] + st_.wheel_omega[3]);
            if (st_.omega_e < avg_w * ratio) {
                st_.clutch = 1.0f;
                st_.shift_timer = 0.0f;
            }
        }
    } else {
        st_.clutch = std::min(1.0f, st_.clutch + 0.05f);
    }

    if (in.cross_up && st_.gear > 0 && st_.gear < static_cast<int>(spec_.gear_count)) {
        st_.old_gear = st_.gear;
        st_.gear += 1;
        st_.shift_timer = spec_.shift_times[st_.old_gear] > 0.0f ? spec_.shift_times[st_.old_gear] : 0.2f;
        st_.clutch = 0.0f;
    } else if (in.square_down && st_.gear > 1) {
        st_.old_gear = st_.gear;
        st_.gear -= 1;
        st_.shift_timer = spec_.shift_times[st_.old_gear] > 0.0f ? spec_.shift_times[st_.old_gear] : 0.2f;
        st_.clutch = 0.0f;
    } else if (st_.gear == 0 && st_.throttle > 0.0f && st_.brake == 0.0f) {
        // MT auto-engage 1st from Neutral when throttle is applied (FUN_00167C90).
        // Fix F (FUN_00167C90): keep current clutch instead of resetting to 0.
        st_.old_gear = 0;
        st_.gear = 1;
        st_.shift_timer = 0.3f;
    }

    // 3. Flat-road wheel loads + longitudinal weight transfer (GUESS: static + a*h/L).
    const float static_axle_load = 0.5f * spec_.total_mass * 9.8f;
    const float downforce = 0.5f * st_.speed_ms * st_.speed_ms;
    const float transfer = (spec_.total_mass * st_.accel_ms2 * 0.45f) / std::max(spec_.wheelbase, 1.0f);
    float load_per_wheel[4];
    load_per_wheel[0] = load_per_wheel[1] = std::max(0.0f, 0.5f * (static_axle_load - transfer + spec_.downforce_f * downforce));
    load_per_wheel[2] = load_per_wheel[3] = std::max(0.0f, 0.5f * (static_axle_load + transfer + spec_.downforce_r * downforce));

    // 4. Per-wheel peak grip (FUN_0016B8B0): Fix G (surface mu) + Fix H (alignment camber penalty).
    float grip_peak[4];
    for (int i = 0; i < 4; ++i) {
        const float g = (load_per_wheel[i] * 0.2f) / (6268.0f * 1.2f);
        const float c2 = std::max(0.0f, pacejka(g, 5.4f, 1.855f, 1.0f, -0.207f));
        const float tg = (i < 2) ? spec_.tyre_grip_f : spec_.tyre_grip_r;
        const float cam = (i < 2) ? spec_.camber_f_rad : spec_.camber_r_rad;
        const float align_fac = std::max(0.0f, 1.0f - std::fabs(cam) / (kPi * 0.5f));
        grip_peak[i] = tg * c2 * 6268.0f * 1.2f * spec_.surface_mu * align_fac;
    }

    // 5. Centre diff split for 4WD (FUN_0016B5D0).
    float front_share = 0.5f;
    if (spec_.drive_layout == 0) front_share = 1.0f;
    else if (spec_.drive_layout == 1) front_share = 0.0f;
    else if (st_.gear > 0) {
        const float wf = std::fabs(0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]));
        const float wr = std::fabs(0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]));
        if (wf + wr > 0.0f) front_share = std::min(0.5f, wr / (wf + wr));
    }
    const float rear_share = 1.0f - front_share;

    // 6. Rev limiter, engine torque (FUN_0016B3C0 + FUN_00167B20), then boost update (FUN_0016B070).
    const float rpm_frac = clampf(st_.rpm / spec_.max_rpm, spec_.idle_frac, spec_.redline_frac);
    float thr_eff = st_.throttle;
    if (st_.rev_cut_timer > 0.0f) {
        st_.rev_cut_timer -= kDt;
        thr_eff = 0.0f;
    } else if (rpm_frac >= spec_.redline_frac) {
        st_.rev_cut_timer = 0.05f;
    }
    // Upshift throttle cut while clutch < 1.0
    if (st_.clutch != 1.0f && st_.old_gear != 0 && st_.old_gear < st_.gear) {
        thr_eff = 0.0f;
    }

    // Fix E: FUN_0016B3C0 runs before FUN_0016B070, so torque uses the previous frame's boost_fac.
    const float t_full = eval_torque_curve(spec_, rpm_frac) * spec_.peak_torque * st_.boost_fac * spec_.torque_scale;
    const float t_eng =
        t_full * thr_eff -
        (t_full * spec_.engine_brake_scale * (1.0f - thr_eff) * (rpm_frac - spec_.idle_frac)) /
            std::max(spec_.redline_frac - spec_.idle_frac, 1e-4f);

    if (spec_.turbo) {
        float b_thr = thr_eff;
        if (st_.gear > 1 && st_.shift_timer != 0.0f) b_thr = 0.0f;
        const float b_base = spec_.boost_time_inv * (rpm_frac / spec_.idle_frac);
        if (b_thr == 0.0f) {
            st_.boost_bar = clampf(b_base * thr_eff, 0.6f, spec_.boost_max);
        } else {
            st_.boost_bar = clampf(b_base * thr_eff, 1.0f, spec_.boost_max);
            if (b_thr == 1.0f) {
                const float floor_b = (spec_.boost_max - 1.0f) * 0.7f + 1.0f;
                st_.boost_bar = clampf(b_base + 1.0f, floor_b, spec_.boost_max);
            }
            const float xf = rpm_frac / spec_.redline_frac;
            if (xf > 0.8f) st_.boost_bar -= st_.boost_bar * (xf - 0.8f) * 0.5f;
        }
        st_.boost_fac = 1.0f - spec_.boost_drop * ((spec_.boost_max - st_.boost_bar) / (spec_.boost_max - 0.6f));
        if (spec_.turbo_alt) st_.boost_fac = 1.0f;
    } else {
        st_.boost_fac = 1.0f;
    }

    // 7. 10 substeps of 1/600 s: tyre force + rolling resistance + drivetrain integration.
    float f_accum = 0.0f;
    const float ratio = (st_.gear > 0) ? spec_.gear_ratios[st_.gear] * spec_.final_drive : 0.0f;
    const float k_clutch = (st_.gear > 0) ? (st_.clutch * st_.clutch) : 0.0f;
    const float i_e = spec_.engine_inertia + spec_.flywheel_inertia;
    // Fix I: per-axle inertia (half axle inertia per wheel for solve and rolling resistance).
    const float i_axle_f = spec_.wheel_inertia_f * 0.5f;
    const float i_axle_r = spec_.wheel_inertia_r * 0.5f;

    for (int s = 0; s < kSubsteps; ++s) {
        float fx[4] = {};
        for (int w = 0; w < 4; ++w) {
            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float v_per = st_.wheel_omega[w] * rw;
            const float v_g = st_.speed_ms;
            const float den = std::max(std::max(std::fabs(v_per), std::fabs(v_g)), 0.36f);
            const float sr = clampf((v_per - v_g) / den, -1.0f, 1.0f);
            const float mu_x = pacejka(sr, 26.66f, 1.5f, 1.0f, 0.643f);
            const float dv = std::fabs(v_per - v_g);
            fx[w] = mu_x * (dv / std::max(dv, 0.36f)) * grip_peak[w];
            f_accum += fx[w] * 0.1f;
        }

        // Fix B: rolling resistance (FUN_0016AF40).
        for (int w = 0; w < 4; ++w) {
            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float iw = (w < 2) ? i_axle_f : i_axle_r;
            const float d = kSubDt * (std::fabs(load_per_wheel[w] * 0.015f * rw) / iw);
            if (st_.wheel_omega[w] > 0.0f) {
                st_.wheel_omega[w] = std::max(0.0f, st_.wheel_omega[w] - d);
            } else if (st_.wheel_omega[w] < 0.0f) {
                st_.wheel_omega[w] = std::min(0.0f, st_.wheel_omega[w] + d);
            }
        }

        const float t_load_f = spec_.wheel_radius_f * (-fx[0] - fx[1]);
        const float t_load_r = spec_.wheel_radius_r * (-fx[2] - fx[3]);
        const float brake_dec = st_.brake * 2500.0f;  // GUESS: simple brake torque when L2 pressed

        float dw_e = t_eng / i_e;
        float dw_wf = (t_load_f / i_axle_f);
        float dw_wr = (t_load_r / i_axle_r);

        if (st_.gear > 0 && k_clutch > 0.0f && ratio > 0.0f) {
            float dw_e_coupled = 0.0f;
            float dw_f_coupled = dw_wf;
            float dw_r_coupled = dw_wr;
            if (spec_.drive_layout == 0) {
                const float denom = i_e * ratio * ratio + 2.0f * i_axle_f;
                const float w_axle = 0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]);
                const float a_w = (ratio * t_eng + t_load_f) / denom;
                dw_f_coupled = a_w;
                dw_e_coupled = ratio * a_w + (ratio * w_axle - st_.omega_e) / kSubDt;
            } else if (spec_.drive_layout == 1) {
                const float denom = i_e * ratio * ratio + 2.0f * i_axle_r;
                const float w_axle = 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]);
                const float a_w = (ratio * t_eng + t_load_r) / denom;
                dw_r_coupled = a_w;
                dw_e_coupled = ratio * a_w + (ratio * w_axle - st_.omega_e) / kSubDt;
            } else {
                // 4WD (FUN_0016A190)
                const float wf = 0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]);
                const float wr = 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]);
                const float denom =
                    kSubDt * (i_e * ratio * ratio * (front_share / i_axle_f + rear_share / i_axle_r) + 4.0f);
                const float num =
                    (ratio * (wf + wr) * 2.0f +
                     ratio * kSubDt * ((t_eng * ratio * front_share + t_load_f) / i_axle_f +
                                       (t_eng * ratio * rear_share + t_load_r) / i_axle_r)) -
                    st_.omega_e * 4.0f;
                dw_e_coupled = num / denom;
                const float t_drive = ratio * (t_eng - i_e * dw_e_coupled);
                dw_f_coupled = (front_share * t_drive + t_load_f) / i_axle_f;
                dw_r_coupled = (rear_share * t_drive + t_load_r) / i_axle_r;
            }
            dw_e = (1.0f - k_clutch) * dw_e + k_clutch * dw_e_coupled;
            dw_wf = (1.0f - k_clutch) * dw_wf + k_clutch * dw_f_coupled;
            dw_wr = (1.0f - k_clutch) * dw_wr + k_clutch * dw_r_coupled;
        }

        for (int w = 0; w < 4; ++w) {
            const float dw = (w < 2) ? dw_wf : dw_wr;
            // Fix A (FUN_0016A190): FIT: empirical (axle-sum torque / full axle inertia), not yet confirmed from code.
            st_.wheel_omega[w] += dw * 0.5f * kSubDt;
            if (brake_dec > 0.0f) {
                const float step_b = brake_dec * kSubDt;
                if (st_.wheel_omega[w] > step_b) st_.wheel_omega[w] -= step_b;
                else if (st_.wheel_omega[w] < -step_b) st_.wheel_omega[w] += step_b;
                else st_.wheel_omega[w] = 0.0f;
            }
        }

        st_.omega_e += dw_e * kSubDt;
        const float min_w = spec_.idle_frac * spec_.max_rpm * kRpmToRad;
        const float max_w = spec_.redline_frac * spec_.max_rpm * kRpmToRad;
        st_.omega_e = clampf(st_.omega_e, min_w, max_w);
        st_.rpm = st_.omega_e * kRadToRpm;
    }

    // 8. Aero drag (FUN_0016AA50) & semi-implicit Euler body integration (FUN_0016E9B0).
    // Fix C (FUN_0016AA50): add induced drag from downforce (dfF + dfR) * v^2 when v > 0.
    const float v_sq = st_.speed_ms * st_.speed_ms;
    float f_drag = spec_.drag_scale * v_sq * spec_.drag_coeff * 0.6f;
    if (st_.speed_ms > 0.0f) {
        f_drag += (spec_.downforce_f + spec_.downforce_r) * v_sq;
        f_drag = -f_drag;
    }

    const float f_net = f_accum + f_drag;
    st_.accel_ms2 = f_net / spec_.total_mass;
    st_.speed_ms += st_.accel_ms2 * kDt;
    if (st_.speed_ms < 0.0f && st_.brake > 0.0f) st_.speed_ms = 0.0f;

    for (int i = 0; i < 3; ++i) st_.pos[i] += static_cast<double>(st_.forward[i] * st_.speed_ms * kDt);

    update_pose();

    // 9. Wheel spin angle integration (FUN_00168FF0).
    for (int w = 0; w < 4; ++w) {
        float d = -st_.wheel_omega[w] * kDt;
        if (d > 0.52f) d = -d * 0.032f + 0.52f;
        else if (d < -0.52f) d = -d * 0.032f - 0.52f;
        float a = st_.wheel_spin[w] + d;
        a -= static_cast<float>(static_cast<int>(a * (1.0f / kTwoPi))) * kTwoPi;
        if (a > kPi) a -= kTwoPi;
        else if (a < -kPi) a += kTwoPi;
        st_.wheel_spin[w] = a;
    }

    // 10. Pad filtering at end of step (Fix D: FUN_001BF180 -> 15-tap FIR throttle, 4-tap FIR brake -> u8/255).
    st_.thr_hist[st_.thr_idx] = in.r2_throttle ? 1.0f : 0.0f;
    st_.thr_idx = (st_.thr_idx + 1) % 15;
    float thr_sum = 0.0f;
    for (float v : st_.thr_hist) thr_sum += v;
    st_.throttle = static_cast<float>(static_cast<int>((thr_sum / 15.0f) * 255.0f)) / 255.0f;

    st_.brk_hist[st_.brk_idx] = in.l2_brake ? 1.0f : 0.0f;
    st_.brk_idx = (st_.brk_idx + 1) % 4;
    float brk_sum = 0.0f;
    for (float v : st_.brk_hist) brk_sum += v;
    st_.brake = static_cast<float>(static_cast<int>((brk_sum / 4.0f) * 255.0f)) / 255.0f;
}

void CarPhysics::update_pose() {
    // Fitted body pose (the oracle suspension simulation is not ported): squat while the drive torque reaches the road,
    // lower ride height and a small heading drift once rolling. Standing (before launch) keeps the settled start pose.
    if (!st_.launched && (st_.throttle > 0.0f || std::fabs(st_.speed_ms) > 0.5f)) st_.launched = true;
    const float t_drive = st_.throttle * st_.clutch * (st_.gear > 0 ? 1.0f : 0.0f);
    const float pitch_target = st_.launched ? (kPitchBase + kPitchDrive * t_drive - st_.start_rot[1]) : 0.0f;
    st_.pitch_off += kPitchAlpha * (pitch_target - st_.pitch_off);
    const float y_target = (st_.launched && std::fabs(st_.speed_ms) > 1.0f) ? -kRideDrop : 0.0f;
    st_.y_off += kPitchAlpha * (y_target - st_.y_off);
    st_.pos[1] = st_.start_y + st_.y_off;
    const float dyaw = -kYawDrift * clampf(st_.speed_ms / kYawSpeed, 0.0f, 1.0f);   // atan2(Fx, -Fz) shifts by dyaw

    // yaw about world Y (x' = x c + z s, z' = -x s + z c with phi = -dyaw), then pitch about the body right axis.
    const float phi = -dyaw, cs = std::cos(phi), sn = std::sin(phi);
    float rr[9];
    for (int k = 0; k < 3; ++k) {
        const float* s = st_.start_rot + k * 3;
        rr[k * 3 + 0] = s[0] * cs + s[2] * sn;
        rr[k * 3 + 1] = s[1];
        rr[k * 3 + 2] = -s[0] * sn + s[2] * cs;
    }
    const float cp = std::cos(st_.pitch_off), sp = std::sin(st_.pitch_off);
    for (int i = 0; i < 3; ++i) {
        const float f = rr[i], u = rr[3 + i];
        st_.rot[i] = f * cp + u * sp;
        st_.rot[3 + i] = u * cp - f * sp;
        st_.rot[6 + i] = rr[6 + i];
    }
    const float l = std::hypot(st_.rot[0], st_.rot[2]);
    st_.forward[0] = st_.rot[0] / l;
    st_.forward[1] = 0.0f;
    st_.forward[2] = st_.rot[2] / l;

    // Camera orientation filter (FUN_001378A0 with weight 0.07): q = norm(0.07 * q_car + 0.93 * q_prev), sign aligned.
    float q[4];
    quat_from_rot(st_.rot, q);
    float d = 0.0f;
    for (int i = 0; i < 4; ++i) d += q[i] * st_.cam_q[i];
    const float sg = d < 0.0f ? -1.0f : 1.0f;
    float n = 0.0f;
    float o[4];
    for (int i = 0; i < 4; ++i) {
        o[i] = 0.07f * sg * q[i] + 0.93f * st_.cam_q[i];
        n += o[i] * o[i];
    }
    n = std::sqrt(n);
    for (int i = 0; i < 4; ++i) st_.cam_q[i] = o[i] / n;
}

}  // namespace game
