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

void rot_from_quat(const float q[4], float r[9]) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    // Column 0 = F (row 0)
    r[0] = 1.0f - 2.0f * (y * y + z * z);
    r[1] = 2.0f * (x * y + z * w);
    r[2] = 2.0f * (x * z - y * w);
    // Column 1 = U (row 1)
    r[3] = 2.0f * (x * y - z * w);
    r[4] = 1.0f - 2.0f * (x * x + z * z);
    r[5] = 2.0f * (y * z + x * w);
    // Column 2 = Right (row 2)
    r[6] = 2.0f * (x * z + y * w);
    r[7] = 2.0f * (y * z - x * w);
    r[8] = 1.0f - 2.0f * (x * x + y * y);
}

void integrate_quat(float q[4], const float omega[3], float dt) {
    const float wx = omega[0], wy = omega[1], wz = omega[2];
    const float wlen = std::sqrt(wx * wx + wy * wy + wz * wz);
    if (wlen < 1e-8f) return;
    const float half = 0.5f * wlen * dt;
    const float s = std::sin(half) / wlen;
    const float dx = wx * s, dy = wy * s, dz = wz * s, dw = std::cos(half);
    // q' = dq * q (world-space angular velocity)
    const float qx = q[0], qy = q[1], qz = q[2], qw = q[3];
    float nx = dw * qx + dx * qw + dy * qz - dz * qy;
    float ny = dw * qy - dx * qz + dy * qw + dz * qx;
    float nz = dw * qz + dx * qy - dy * qx + dz * qw;
    float nw = dw * qw - dx * qx - dy * qy - dz * qz;
    const float inv_n = 1.0f / std::sqrt(nx * nx + ny * ny + nz * nz + nw * nw);
    q[0] = nx * inv_n;
    q[1] = ny * inv_n;
    q[2] = nz * inv_n;
    q[3] = nw * inv_n;
}

float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

void norm3(float v[3]) {
    const float l = std::sqrt(dot3(v, v));
    if (l > 1e-8f) {
        v[0] /= l;
        v[1] /= l;
        v[2] /= l;
    }
}

// World-space inverse inertia tensor product: out = R * diag(inv_i) * R^T * v
void mul_world_inv_inertia(const float r[9], const float inv_i[3], const float v[3], float out[3]) {
    const float* F = r + 0;
    const float* U = r + 3;
    const float* R = r + 6;
    const float lf = dot3(F, v) * inv_i[0];
    const float lu = dot3(U, v) * inv_i[1];
    const float lr = dot3(R, v) * inv_i[2];
    for (int i = 0; i < 3; ++i) out[i] = F[i] * lf + U[i] * lu + R[i] * lr;
}

// Surface table grip mu (race_driving_stage2.md section 4.3).
float surface_mu_for_kind(uint8_t kind) {
    switch (kind) {
        case 0: return 1.28f;
        case 1: return 0.972f;
        case 2: return 1.152f;
        case 4:
        case 5:
        case 6:
        case 7: return 1.216f;
        default: return 0.85f;  // GUESS: off-road (kind 8)
    }
}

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

// Pacejka magic formula used by FUN_0016B8B0 (grip) and FUN_00165650 (tyre forces).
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
    spec_.engine_inertia = 2.0e-5f * curve_sum * spec_.peak_torque;
    spec_.flywheel_inertia = lef(rec + 0x3B8);

    spec_.turbo = le32(rec + 0x3BC) != 0;
    spec_.turbo_alt = le32(rec + 0x3D0) != 0;
    const float boost_t = lef(rec + 0x3C0);
    spec_.boost_time_inv = boost_t > 0.0f ? 1.0f / boost_t : 5.0f;
    spec_.boost_max = lef(rec + 0x3C4);
    spec_.boost_drop = lef(rec + 0x3CC);

    for (int i = 0; i < 9; ++i) spec_.shift_times[i] = lef(rec + 0x1EC + i * 4);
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
        if (l > 1e-6f) {
            st_.forward[0] /= l;
            st_.forward[2] /= l;
        }
    }
    st_.start_y = start_pos[1];
    st_.start_yaw = std::atan2(st_.rot[0], -st_.rot[2]);
    st_.yaw_rad = st_.start_yaw;
    quat_from_rot(st_.rot, st_.quat);
    std::memcpy(st_.cam_q, st_.quat, sizeof st_.cam_q);
    st_.gear = 0;
    st_.old_gear = 0;
    st_.clutch = 0.0f;   // oracle: clutch 0 before GO (+0.05 per frame from the control release)
    st_.rpm = spec_.idle_rpm;
    st_.omega_e = spec_.idle_rpm * kRpmToRad;
}

void CarPhysics::step(const CarInput& raw_in, bool control_active) {
    CarInput in = control_active ? raw_in : CarInput{};

    // Before GO: preserve exact settled start pose/camera so pre-GO output is identical.
    if (!control_active) {
        pre_go_engine(raw_in.r2_throttle);
        update_camera_filter();
        return;
    }

    // 1. Gearbox & clutch (FUN_00167C90, MT mode).
    if (st_.gear == 0 && st_.throttle > 0.0f && st_.brake > 0.0f) {
        // N with throttle and brake both held: clutch stays open, no gear is engaged (FUN_00167C90).
        st_.clutch = 0.0f;
    } else if (st_.shift_timer > 0.0f) {
        st_.shift_timer -= kDt;
        if (st_.shift_timer <= 0.0f) {
            st_.shift_timer = 0.0f;
            st_.clutch = 1.0f;
            st_.old_gear = st_.gear;
        } else if (st_.old_gear == 0) {
            st_.clutch = 1.0f - st_.shift_timer * st_.shift_inv;
        } else if (st_.old_gear < st_.gear) {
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
        st_.old_gear = 0;
        st_.gear = 1;
        // Launch clutch ramp: 0.3 s from low revs, spec shift time (0.2 s) when the engine is above half the redline
        // (FUN_00167C90 flags 0x8F4/0x8F5; the threshold is a GUESS, only 800 and 10500 rpm were observed).
        const bool high_rpm = (st_.rpm / spec_.max_rpm) > 0.5f * spec_.redline_frac;
        st_.shift_timer = high_rpm ? (spec_.shift_times[0] > 0.0f ? spec_.shift_times[0] : 0.2f) : 0.3f;
        st_.shift_inv = 1.0f / st_.shift_timer;
    }

    // 2. Digital steering input ramp (FUN_00166B40, spec 2.1 & 2.2) and steering geometry (FUN_0016C200, spec 3.1).
    float steer_target = 0.0f;
    if (in.steer_left && !in.steer_right) steer_target = 1.0f;
    else if (in.steer_right && !in.steer_left) steer_target = -1.0f;

    {
        const float a = spec_.steer_rate_out * kDt;
        const float b = spec_.steer_rate_in * kDt;
        const float delta = st_.steer_angle - st_.slip_est;
        const float err = steer_target - st_.steer_s;
        float step_s = 0.0f;
        if (err > 0.0f) {
            const float rate = (delta <= 0.0f) ? a : b;
            step_s = std::min(err, rate);
        } else {
            const float rate = (delta >= 0.0f) ? a : b;
            step_s = std::max(err, -rate);
        }
        st_.steer_s = clampf(st_.steer_s + step_s, -1.0f, 1.0f);
    }

    {
        const float M = spec_.max_steer_rad;
        const float c = spec_.steer_speed_c;
        const float L = clampf((c * M) / (c + std::max(0.0f, std::fabs(st_.speed_ms) - 1.3f)), 0.0f, M);
        const float ca = st_.slip_est * 0.6f - st_.yaw_rate * 0.4f;
        const float lo = std::max(-kPi * 0.5f, std::min(-L, ca));
        const float hi = std::min(+kPi * 0.5f, std::max(L, ca));
        st_.steer_angle = (st_.steer_s >= 0.0f) ? (lo * st_.steer_s) : (hi * (-st_.steer_s));
    }

    // 3. Centre diff split for 4WD (FUN_0016B5D0).
    float front_share = 0.5f;
    if (spec_.drive_layout == 0) front_share = 1.0f;
    else if (spec_.drive_layout == 1) front_share = 0.0f;
    else if (st_.gear > 0) {
        const float wf = std::fabs(0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]));
        const float wr = std::fabs(0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]));
        if (wf + wr > 0.0f) front_share = std::min(0.5f, wr / (wf + wr));
    }
    const float rear_share = 1.0f - front_share;

    // 4. Rev limiter, engine torque, boost (shared with the pre-GO neutral rev model).
    const float t_eng = engine_torque();

    // 5. 10 substeps of 1/600 s: road query + suspension + wheel frames + 2D tyre + drivetrain + 6-DOF rigid body.
    const float ratio = (st_.gear > 0) ? spec_.gear_ratios[st_.gear] * spec_.final_drive : 0.0f;
    const float k_clutch = (st_.gear > 0) ? (st_.clutch * st_.clutch) : 0.0f;
    const float i_e = spec_.engine_inertia + spec_.flywheel_inertia;
    const float i_axle_f = spec_.wheel_inertia_f * 0.5f;
    const float i_axle_r = spec_.wheel_inertia_r * 0.5f;
    const float inv_mass = 1.0f / spec_.total_mass;

    // FIT: hub anchor heights (front +0.0003, rear +0.0061 m) reproduce the oracle's static pose at the standstill hold
    // (y 0.3655, pitch 0.0024, loads 2471/2504/2507/2475 N).
    static constexpr float kHubAnchor[4][3] = {
        { 1.2f, 0.0003f, -0.735f}, // FL
        { 1.2f, 0.0003f,  0.735f}, // FR
        {-1.2f, 0.0061f, -0.755f}, // RL
        {-1.2f, 0.0061f,  0.755f}, // RR
    };

    float prev_vel_fwd = dot3(st_.vel, st_.rot + 0);
    double pos_start[3] = {st_.pos[0], st_.pos[1], st_.pos[2]};

    for (int s = 0; s < kSubsteps; ++s) {
        const float* F_body = st_.rot + 0;
        const float* U_body = st_.rot + 3;
        const float* R_body = st_.rot + 6;

        // Road-plane frame (A = road-plane forward, N = road normal, B = road-plane left)
        const float N[3] = {st_.road_normal[0], st_.road_normal[1], st_.road_normal[2]};
        float B[3];
        cross3(N, F_body, B);
        if (dot3(B, B) < 1e-8f) {
            B[0] = -R_body[0]; B[1] = -R_body[1]; B[2] = -R_body[2];
        } else {
            norm3(B);
        }
        float A[3];
        cross3(B, N, A);
        norm3(A);

        // Slip-angle estimate C+0x6C (FUN_0016C750, spec 3.2) and roll C+0x68 / yaw rate C+0xC30
        const float v_fwd = dot3(st_.vel, A);
        const float v_lat = dot3(st_.vel, B);
        const float beta = (std::fabs(v_lat) < 0.3f * std::fabs(v_fwd))
                               ? (v_lat / std::max(std::fabs(v_fwd), 1e-4f))
                               : std::atan2(v_lat, std::fabs(v_fwd));
        const float v2 = dot3(st_.vel, st_.vel);
        st_.slip_est = -(std::min(v2, 10.0f) / 10.0f) * beta;
        st_.yaw_rate = dot3(st_.omega, N);
        st_.body_roll = std::asin(clampf(dot3(U_body, B), -1.0f, 1.0f));

        // Wheel frames (FUN_0016BD20, spec 3.3)
        float toe[4];
        toe[0] = spec_.toe_f + st_.wheel_fy[0] * 3.5618966e-6f;
        toe[1] = -spec_.toe_f + st_.wheel_fy[1] * 3.5618966e-6f;
        toe[2] = spec_.toe_r - st_.wheel_fy[2] * 1.7809483e-6f;
        toe[3] = -spec_.toe_r - st_.wheel_fy[3] * 1.7809483e-6f;

        float fwd_w[4][3], lat_w[4][3];
        for (int w = 0; w < 4; ++w) {
            const float dw = ((w < 2) ? st_.steer_angle : 0.0f) + toe[w];
            const float cs = std::cos(dw), sn = std::sin(dw);
            for (int i = 0; i < 3; ++i) {
                fwd_w[w][i] = cs * A[i] - sn * B[i];
                lat_w[w][i] = sn * A[i] + cs * B[i];
            }
        }

        // Per-wheel ground query & suspension (spec 5.1, 5.4)
        float hub_pos[4][3], contact_pos[4][3];
        GroundHit ghit[4];
        float comp[4] = {};
        float f_susp[4] = {};
        bool contact[4] = {};
        float n_sum[3] = {0.0f, 0.0f, 0.0f};
        int n_hits = 0;

        for (int w = 0; w < 4; ++w) {
            for (int i = 0; i < 3; ++i) {
                hub_pos[w][i] = static_cast<float>(st_.pos[i]) +
                                F_body[i] * kHubAnchor[w][0] +
                                U_body[i] * kHubAnchor[w][1] +
                                R_body[i] * kHubAnchor[w][2];
            }
            if (col_ && col_->loaded()) {
                col_->query_ground(hub_pos[w][0], hub_pos[w][1], hub_pos[w][2], ghit[w]);
            }
            st_.wheel_kind[w] = ghit[w].kind;
            if (ghit[w].hit) {
                for (int i = 0; i < 3; ++i) n_sum[i] += ghit[w].normal[i];
                ++n_hits;
            }

            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float height = hub_pos[w][1] - ghit[w].surface_y;
            comp[w] = rw - height;
            contact_pos[w][0] = hub_pos[w][0];
            contact_pos[w][1] = ghit[w].surface_y;
            contact_pos[w][2] = hub_pos[w][2];

            const float min_tr = (w < 2) ? spec_.susp_min_f : spec_.susp_min_r;
            if (comp[w] >= min_tr - 0.05f) {
                contact[w] = true;
                const float r_hub[3] = {
                    hub_pos[w][0] - static_cast<float>(st_.pos[0]),
                    hub_pos[w][1] - static_cast<float>(st_.pos[1]),
                    hub_pos[w][2] - static_cast<float>(st_.pos[2]),
                };
                float oxr[3];
                cross3(st_.omega, r_hub, oxr);
                const float v_hub[3] = {st_.vel[0] + oxr[0], st_.vel[1] + oxr[1], st_.vel[2] + oxr[2]};
                const float v_comp = -dot3(v_hub, ghit[w].normal);

                const float k = (w < 2) ? spec_.susp_k_f : spec_.susp_k_r;
                const float c = (v_comp >= 0.0f) ? ((w < 2) ? spec_.susp_c_comp_f : spec_.susp_c_comp_r)
                                                 : ((w < 2) ? spec_.susp_c_reb_f : spec_.susp_c_reb_r);
                float fs = spec_.susp_preload + k * comp[w] + c * v_comp;
                const float bump = (w < 2) ? spec_.susp_bump_f : spec_.susp_bump_r;
                if (comp[w] > bump) fs += 5.0f * k * (comp[w] - bump); // GUESS: bump-stop stiffness
                f_susp[w] = fs;
            }
        }
        if (n_hits > 0) {
            norm3(n_sum);
            for (int i = 0; i < 3; ++i) st_.road_normal[i] = n_sum[i];
        }

        // Anti-roll bars (spec 5.4)
        if (contact[0] && contact[1]) {
            const float arb_f = spec_.antiroll_f * (comp[0] - comp[1]);
            f_susp[0] += arb_f;
            f_susp[1] -= arb_f;
        }
        if (contact[2] && contact[3]) {
            const float arb_r = spec_.antiroll_r * (comp[2] - comp[3]);
            f_susp[2] += arb_r;
            f_susp[3] -= arb_r;
        }
        for (int w = 0; w < 4; ++w) {
            f_susp[w] = contact[w] ? std::max(0.0f, f_susp[w]) : 0.0f;
            st_.wheel_load[w] = f_susp[w];
        }
        // Per-wheel peak grip (FUN_0016B8B0, spec 4.2 & 4.3) and tyre forces (FUN_00165650, spec 4.1)
        float fx[4] = {}, fy[4] = {};
        for (int w = 0; w < 4; ++w) {
            if (!contact[w] || f_susp[w] <= 0.0f) {
                st_.wheel_fy[w] = 0.0f;
                continue;
            }
            const float g = (f_susp[w] * 0.2f) / (6268.0f * 1.2f);
            const float c2 = std::max(0.0f, pacejka(g, 5.4f, 1.855f, 1.0f, -0.207f));
            const float tg = (w < 2) ? spec_.tyre_grip_f : spec_.tyre_grip_r;
            const float cam = (w < 2) ? spec_.camber_f_rad : spec_.camber_r_rad;
            const float align_fac = std::max(0.0f, 1.0f - (std::fabs(st_.body_roll) + cam) / (kPi * 0.5f));
            const float surf_mu = surface_mu_for_kind(ghit[w].kind);
            const float grip_peak = tg * c2 * 6268.0f * 1.2f * surf_mu * align_fac;

            const float r_c[3] = {
                contact_pos[w][0] - static_cast<float>(st_.pos[0]),
                contact_pos[w][1] - static_cast<float>(st_.pos[1]),
                contact_pos[w][2] - static_cast<float>(st_.pos[2]),
            };
            float oxr[3];
            cross3(st_.omega, r_c, oxr);
            // The tyre slip uses the displacement velocity of the previous frame (what the game keeps in phys+0x40), not the
            // instantaneous substep velocity (oracle drv1: speed within 0.1 m/s with this, 0.3 m/s without).
            const float v_patch[3] = {st_.vel_avg[0] + oxr[0], st_.vel_avg[1] + oxr[1], st_.vel_avg[2] + oxr[2]};
            const float vx = dot3(v_patch, fwd_w[w]);
            const float vlat = dot3(v_patch, lat_w[w]);

            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float v_per = st_.wheel_omega[w] * rw;
            const float den = std::max(0.36f, std::max(std::fabs(v_per), std::hypot(vx, vlat)));
            const float sr = clampf((v_per - vx) / den, -1.0f, 1.0f);
            const float sl = clampf(-vlat / den, -1.0f, 1.0f);

            const float mu_x = pacejka(sr, 26.66f, 1.5f, 1.0f, 0.643f);
            const float mu_y = pacejka(sl, 7.11f, 1.41f, 1.0f, 0.0815f);
            const float dvx = std::fabs(v_per - vx);
            const float dvz = std::fabs(vlat);
            const float dv_tot = std::max(0.36f, std::hypot(v_per - vx, vlat));

            float fx_n = mu_x * (dvx / dv_tot);
            float fy_n = mu_y * (dvz / dv_tot);
            const float f_hyp = std::hypot(fx_n, fy_n);
            if (f_hyp > 1.0f) {
                fx_n /= f_hyp;
                fy_n /= f_hyp;
            }
            fx[w] = fx_n * grip_peak;
            fy[w] = fy_n * grip_peak;
            st_.wheel_fy[w] = fy[w];
        }

        // Rolling resistance (FUN_0016AF40)
        for (int w = 0; w < 4; ++w) {
            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float iw = (w < 2) ? i_axle_f : i_axle_r;
            const float d = kSubDt * (std::fabs(f_susp[w] * 0.015f * rw) / iw);
            if (st_.wheel_omega[w] > 0.0f) st_.wheel_omega[w] = std::max(0.0f, st_.wheel_omega[w] - d);
            else if (st_.wheel_omega[w] < 0.0f) st_.wheel_omega[w] = std::min(0.0f, st_.wheel_omega[w] + d);
        }

        // Drivetrain & engine speed integration (FUN_0016A190)
        const float t_load_f = spec_.wheel_radius_f * (-fx[0] - fx[1]);
        const float t_load_r = spec_.wheel_radius_r * (-fx[2] - fx[3]);
        const float brake_dec = st_.brake * 2500.0f;

        float dw_e = t_eng / i_e;
        float dw_wf = t_load_f / i_axle_f;
        float dw_wr = t_load_r / i_axle_r;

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
            float dw = (w < 2) ? dw_wf : dw_wr;
            {
                // Each tyre decelerates its own wheel: the axle value above uses the sum of both tyre torques, so add the
                // difference between this wheel's torque and the axle mean (FIT, oracle wall1: front/rear pairs differ by up
                // to 18 rad/s on partly loaded frames, and the slide tracks the oracle to 3 m through V5700 with it).
                const float rw_ = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
                const float ia = (w < 2) ? i_axle_f : i_axle_r;
                const float sum_t = (w < 2) ? t_load_f : t_load_r;
                dw += (rw_ * (-fx[w]) - 0.5f * sum_t) / (0.5f * ia);
            }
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

        // Rigid body forces & torques (FUN_0016A810 + FUN_0016AA50 + FUN_0016E9B0, spec 4.4, 5.5)
        float F_tot[3] = {0.0f, -spec_.total_mass * 9.8f, 0.0f};
        float T_tot[3] = {0.0f, 0.0f, 0.0f};

        const float v_mag = std::sqrt(dot3(st_.vel, st_.vel));
        if (v_mag > 0.01f) {
            const float v_sq = v_mag * v_mag;
            const float f_drag = spec_.drag_scale * v_sq * spec_.drag_coeff * 0.6f +
                                 (spec_.downforce_f + spec_.downforce_r) * v_sq;
            const float df_down = (spec_.downforce_f + spec_.downforce_r) * 0.5f * v_sq;
            for (int i = 0; i < 3; ++i) {
                F_tot[i] -= (st_.vel[i] / v_mag) * f_drag;
                F_tot[i] -= U_body[i] * df_down;
            }
        }

        for (int w = 0; w < 4; ++w) {
            if (!contact[w]) continue;
            float F_w[3], t_w[3];
            for (int i = 0; i < 3; ++i) {
                F_w[i] = f_susp[w] * ghit[w].normal[i] + fx[w] * fwd_w[w][i] + fy[w] * lat_w[w][i];
                F_tot[i] += F_w[i];
            }
            const float r_c[3] = {
                contact_pos[w][0] - static_cast<float>(st_.pos[0]),
                contact_pos[w][1] - static_cast<float>(st_.pos[1]),
                contact_pos[w][2] - static_cast<float>(st_.pos[2]),
            };
            cross3(r_c, F_w, t_w);
            for (int i = 0; i < 3; ++i) T_tot[i] += t_w[i];
        }

        // Linear & angular integration (FUN_0016E9B0)
        for (int i = 0; i < 3; ++i) {
            st_.vel[i] += F_tot[i] * inv_mass * kSubDt;
        }
        const float v_new = std::sqrt(dot3(st_.vel, st_.vel));
        if (v_new > 103.0f) {
            const float sc = 103.0f / v_new;
            for (int i = 0; i < 3; ++i) st_.vel[i] *= sc;
        }
        for (int i = 0; i < 3; ++i) st_.pos[i] += static_cast<double>(st_.vel[i] * kSubDt);

        float d_omega[3];
        mul_world_inv_inertia(st_.rot, spec_.body_inv_inertia, T_tot, d_omega);
        for (int i = 0; i < 3; ++i) st_.omega[i] += d_omega[i] * kSubDt;
        const float w_new = std::sqrt(dot3(st_.omega, st_.omega));
        if (w_new > 10.0f) {
            const float sc = 10.0f / w_new;
            for (int i = 0; i < 3; ++i) st_.omega[i] *= sc;
        }
        integrate_quat(st_.quat, st_.omega, kSubDt);
        rot_from_quat(st_.quat, st_.rot);
    }

    for (int i = 0; i < 3; ++i) st_.vel_avg[i] = static_cast<float>((st_.pos[i] - pos_start[i]) * 60.0);
    // 6. Wall collision world step (FUN_00158960: shape update, FUN_00157340 sweep query, FUN_001574B0 response).
    if (col_ && col_->loaded()) wall_step(inv_mass);

    // 7. Derived scalars & camera orientation filter
    const float l = std::hypot(st_.rot[0], st_.rot[2]);
    if (l > 1e-6f) {
        st_.forward[0] = st_.rot[0] / l;
        st_.forward[1] = 0.0f;
        st_.forward[2] = st_.rot[2] / l;
    }
    st_.yaw_rad = std::atan2(st_.rot[0], -st_.rot[2]);
    const float vel_fwd = dot3(st_.vel, st_.rot + 0);
    st_.speed_ms = std::sqrt(dot3(st_.vel, st_.vel));
    st_.accel_ms2 = (vel_fwd - prev_vel_fwd) / kDt;

    update_camera_filter();

    // 8. Wheel spin angle integration (FUN_00168FF0).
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

    // 9. Pad filtering + auto-brake hold at the end of the step.
    pad_filter(in.r2_throttle, in.l2_brake, false);
}

namespace {
constexpr float kBoxHalf[3] = {2.08942f, 0.5825f, 0.914511f};   // box half extents (F, U, R) from the car shape object
constexpr float kBoxLift = 0.3945f;                              // box centre above the rigid-body position along U
}  // namespace

void CarPhysics::box_pose(Obb& b) const {
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) b.ax[k][i] = st_.rot[k * 3 + i];
    for (int i = 0; i < 3; ++i) {
        b.c[i] = static_cast<float>(st_.pos[i]) + kBoxLift * st_.rot[3 + i];
        b.h[i] = kBoxHalf[i];
    }
}

void CarPhysics::wall_step(float inv_mass) {
    Obb cur;
    box_pose(cur);
    if (!st_.box_valid) {
        st_.box_prev = cur;
        st_.box_valid = true;
    }
    // Mean displacement of the shape since the previous world step: 0.5 * (centre delta + corner-0 delta).
    float disp[3];
    for (int i = 0; i < 3; ++i) {
        const float c0 = cur.c[i] + cur.h[0] * cur.ax[0][i] + cur.h[1] * cur.ax[1][i] + cur.h[2] * cur.ax[2][i];
        const float p0 = st_.box_prev.c[i] + st_.box_prev.h[0] * st_.box_prev.ax[0][i] + st_.box_prev.h[1] * st_.box_prev.ax[1][i] +
                         st_.box_prev.h[2] * st_.box_prev.ax[2][i];
        disp[i] = 0.5f * ((cur.c[i] - st_.box_prev.c[i]) + (c0 - p0));
    }
    std::vector<WallContact> cts;
    col_->query_walls(cur, disp, cts);
    st_.wall_contacts = static_cast<int>(cts.size());
    st_.wall_j = 0.0f;
    if (cts.empty()) {
        st_.box_prev = cur;
        return;
    }

    // Position correction along the deepest contact normal by its depth (FUN_001574B0 start, FUN_0016F390).
    const WallContact* deepest = nullptr;
    float dmax = 0.01f;
    for (const auto& c : cts)
        if (c.depth > dmax) { dmax = c.depth; deepest = &c; }
    if (deepest) {
        for (int i = 0; i < 3; ++i) st_.pos[i] += static_cast<double>(deepest->normal[i] * dmax);
    }

    // The game keeps vectors as 4-lane SIMD values and its dot product (FUN_00142C60) sums all four lanes. The contact
    // normal carries w = 1, so the rigid-body velocity w lane (rb+0x2C) enters every v.n: each impulse adds J(1+e)/m to it
    // and nothing removes it, so repeated wall hits find an ever smaller approach speed (oracle wall2: w = 3.57, 5.31,
    // 6.28 ... 26 after 40 contacts; contacts at a standstill-like slide stop producing impulses).
    const float speed_rb = std::sqrt(dot3(st_.vel, st_.vel) + st_.vel_w * st_.vel_w);   // rb+0xA0 (4-lane length)
    const float mu_total = 0.75f + 0.5f;                 // material friction +0x10 (0.75) + flag 0x1000000 term (0.5)
    const float pow_c = std::pow(0.85f, speed_rb);       // FUN_00122E68(0.85, rigid body +0xA0)
    const float dtw = 1.0f / 60.0f;
    for (const auto& c : cts) {
        const float* n = c.normal;
        const float P[3] = {c.point[0], static_cast<float>(st_.pos[1]), c.point[2]};   // oracle: contact point height == rigid-body y
        float r[3] = {P[0] - static_cast<float>(st_.pos[0]), P[1] - static_cast<float>(st_.pos[1]), P[2] - static_cast<float>(st_.pos[2])};
        auto rel_vel = [&](float out[3]) {
            float wxr[3];
            cross3(st_.omega, r, wxr);
            for (int i = 0; i < 3; ++i) out[i] = st_.vel[i] + wxr[i];
        };
        auto eff_mass = [&](const float dir[3]) {
            float rxn[3], irxn[3], t[3];
            cross3(r, dir, rxn);
            mul_world_inv_inertia(st_.rot, spec_.body_inv_inertia, rxn, irxn);
            cross3(irxn, r, t);
            return 1.0f / (inv_mass + dot3(t, dir));
        };
        float vrel[3];
        rel_vel(vrel);
        const float vn3 = dot3(vrel, n);
        const float vn = vn3 + st_.vel_w;                    // 4-lane dot, n.w = 1
        if (!(0.0f <= -vn)) continue;
        float k = eff_mass(n);
        const float j = -vn * k;
        if (!(j > 0.0f)) continue;
        const float e = 0.05f;   // clamp((table 0 + 0.1) * 0.5, 0, 1)
        const float Jn = j * (1.0f + e);
        float F[3] = {n[0] * Jn, n[1] * Jn, n[2] * Jn};            // linear impulse
        float Tv[3] = {pow_c * F[0], pow_c * F[1], pow_c * F[2]};   // vector whose moment about the point is the angular impulse
        // Coulomb friction (FUN_0016E0F0): tangent opposes the tangential relative velocity (3-lane cross products, w = 0).
        {
            float vt[3] = {vrel[0] - vn3 * n[0], vrel[1] - vn3 * n[1], vrel[2] - vn3 * n[2]};
            const float vt2 = dot3(vt, vt);
            if (vt2 > 0.01f) {
                const float vtl = std::sqrt(vt2);
                const float tdir[3] = {-vt[0] / vtl, -vt[1] / vtl, -vt[2] / vtl};
                const float kt = eff_mass(tdir);
                k = kt;                                          // body +0x200 is overwritten
                const float jt = std::min(Jn * mu_total, vtl * kt);
                for (int i = 0; i < 3; ++i) F[i] += jt * tdir[i];
                // table FUN_0015D170 is 0: no angular part from the friction impulse
            }
        }
        auto apply = [&](const float lin[3], float lin_w, const float ang[3]) {
            for (int i = 0; i < 3; ++i) st_.vel[i] += lin[i] * inv_mass;
            st_.vel_w += lin_w * inv_mass;
            float mom[3], d_om[3];
            cross3(r, ang, mom);
            mul_world_inv_inertia(st_.rot, spec_.body_inv_inertia, mom, d_om);
            for (int i = 0; i < 3; ++i) st_.omega[i] += d_om[i];
        };
        apply(F, Jn, Tv);
        st_.wall_j += Jn;
        // Separation boost (FUN_0016E000): 4-lane vn after the impulse within [0, vlim] gets k * vlim more, applied with
        // its full lever arm (FUN_0016E900). vlim = sqrt(2) * |a.n| * dt with a = -9.8 * (n, w = 1) -> a.n = -19.6.
        if (deepest) {
            float v2[3];
            rel_vel(v2);
            const float vn2 = dot3(v2, n) + st_.vel_w;
            const float vlim = std::sqrt(2.0f * (19.6f * dtw) * (19.6f * dtw));
            if (!(vn2 < 0.0f || vlim < vn2)) {
                const float jx = vlim * k;
                const float ex[3] = {n[0] * jx, n[1] * jx, n[2] * jx};
                apply(ex, jx, ex);
            }
        }
    }
    box_pose(cur);   // the shape follows the corrected position
    st_.box_prev = cur;
}

// Rev limiter, engine torque (FUN_0016B3C0 + FUN_00167B20) and boost update (FUN_0016B070).
float CarPhysics::engine_torque() {
    const float rpm_frac = clampf(st_.rpm / spec_.max_rpm, spec_.idle_frac, spec_.redline_frac);
    float thr_eff = st_.throttle;
    if (st_.rev_cut_timer > 0.0f) {
        st_.rev_cut_timer -= kDt;
        thr_eff = 0.0f;
    } else if (rpm_frac >= spec_.redline_frac) {
        st_.rev_cut_timer = 0.05f;
    }
    if (st_.clutch != 1.0f && st_.old_gear != 0 && st_.old_gear < st_.gear) {
        thr_eff = 0.0f;
    }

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
    return t_eng;
}

// Pad filtering at the end of a frame (FUN_001BF180 -> 15-tap FIR throttle, 4-tap FIR brake, u8/255) and the auto-brake
// hold of FUN_001BDCF0: the brake byte is forced to 1.0 before GO, and while the filtered throttle is 0 and the car
// is slower than 3 km/h (oracle: brake 1.0 at standstill, 0 on the frame the throttle byte becomes non-zero).
void CarPhysics::pad_filter(bool r2, bool l2, bool force_brake) {
    st_.thr_hist[st_.thr_idx] = r2 ? 1.0f : 0.0f;
    st_.thr_idx = (st_.thr_idx + 1) % 15;
    float thr_sum = 0.0f;
    for (float v : st_.thr_hist) thr_sum += v;
    st_.throttle = static_cast<float>(static_cast<int>((thr_sum / 15.0f) * 255.0f)) / 255.0f;

    st_.brk_hist[st_.brk_idx] = l2 ? 1.0f : 0.0f;
    st_.brk_idx = (st_.brk_idx + 1) % 4;
    float brk_sum = 0.0f;
    for (float v : st_.brk_hist) brk_sum += v;
    st_.brake = static_cast<float>(static_cast<int>((brk_sum / 4.0f) * 255.0f)) / 255.0f;
    if (force_brake || (st_.throttle <= 0.0f && st_.speed_ms * 3.6f < 3.0f)) st_.brake = 1.0f;
}

// Engine only, gear N, before the control release: the throttle revs the engine against the rev limiter while the
// brake byte is held (oracle wall1 trace V4320..4487).
void CarPhysics::pre_go_engine(bool r2) {
    const float t_eng = engine_torque();
    const float i_e = spec_.engine_inertia + spec_.flywheel_inertia;
    const float min_w = spec_.idle_frac * spec_.max_rpm * kRpmToRad;
    const float max_w = spec_.redline_frac * spec_.max_rpm * kRpmToRad;
    for (int sub = 0; sub < 10; ++sub) {
        st_.omega_e += (t_eng / i_e) * kSubDt;
        st_.omega_e = clampf(st_.omega_e, min_w, max_w);
    }
    st_.rpm = st_.omega_e * kRadToRpm;
    pad_filter(r2, false, true);
}

void CarPhysics::update_camera_filter() {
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
