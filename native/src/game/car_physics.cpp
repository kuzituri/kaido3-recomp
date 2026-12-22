#include "game/car_physics.h"
#include "game/ps2_fpu.h"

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

// World-space inertia product: out = R * diag(1 / inv_i) * R^T * v (FUN_0016EE40 builds L = R I R^T omega with the body inertia at +0x160..0x168).
void mul_world_inertia(const float r[9], const float inv_i[3], const float v[3], float out[3]) {
    const float* F = r + 0;
    const float* U = r + 3;
    const float* R = r + 6;
    const float lf = dot3(F, v) / inv_i[0];
    const float lu = dot3(U, v) / inv_i[1];
    const float lr = dot3(R, v) / inv_i[2];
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
        case 3: return 1.28f;   // game mu^2 table {1.6384, 0.9448, 1.3271, 1.6384, 1.4787 x4, 0.6561}: kind 3 = 1.28^2
        case 8: return 0.81f;   // kind 8 = 0.81^2
        default: return 0.85f;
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
    // FUN_00167B20 converts f with cvt.w.s: truncated on the PS2, rounded in the oracle (then the fraction runs -0.5..0.5;
    // measured on 637 oracle frames). See ps2_fpu.h.
    const int i = cvt_w(f) - 1;
    if (i >= 32) return s.torque_curve[32];
    if (i < 0) return s.torque_curve[0];
    const float f2 = std::max(f - 1.0f, 0.0f);
    const float fr = f2 - static_cast<float>(i);
    return (1.0f - fr) * s.torque_curve[i] + fr * s.torque_curve[i + 1];
}

// Chassis values the game derives from the car DB record when it builds the spec: FUN_00172D40 (copy), FUN_00174ED0 (alignment
// settings), FUN_00165140 (units), FUN_001645E0 (wheels) and FUN_001646D0 (masses, springs, dampers, inertia), in the order of
// operations of the game. The last bits matter: the differentials decide on rounding residues (see step()).
// Stock parts only: the part upgrades of FUN_00173630 and the spring / damper / brake settings of FUN_00174ED0 are not ported.
void derive_chassis(const uint8_t* rec, const CarTune& tune, CarSpec& s) {
    constexpr float kDeg = 0.017453292f;   // 0x3C8EFA35
    constexpr float kG = 9.8f;
    const auto db = [rec](size_t off) { return lef(rec + off); };

    s.steer_rate_out = 1.0f / (ee_mul(0.75f, db(0x268)) / 6.0f);
    s.steer_rate_in = 1.0f / (ee_mul(0.75f, db(0x26C)) / 6.0f);
    s.steer_speed_c = db(0x270);
    s.max_steer_rad = ee_mul(db(0x274), kDeg);
    s.drag_coeff = ee_mul(db(0x24), db(0x28));
    s.drag_lat_coeff = ee_mul(db(0x20), db(0x24));

    // Per axle: alignment, wheel and contact point. Tyre records of 0x5C bytes at 0xBD4 (front) / 0x1360 (rear), the first is stock.
    struct Axle {
        float x, z, radius, wheel_mass, mass, inv_mass, k, c_comp, c_reb, min_z, antiroll;
    } ax[2];
    const float half_wb = ee_mul(0.5f, s.wheelbase);
    for (int a = 0; a < 2; ++a) {
        const size_t tyre = a ? 0x1360 : 0xBD4;
        ax[a].radius = db(tyre + 0x2C);
        ax[a].wheel_mass = db(tyre + 0x34);
        ax[a].x = a ? -half_wb : half_wb;
        ax[a].z = -ee_mul(0.5f, db(a ? 0x220 : 0x21C));
        const float width = db(tyre + 0x30);
        const int toe_set = a ? tune.toe_r : tune.toe_f, camber_set = a ? tune.camber_r : tune.camber_f;
        const float toe_deg = db(a ? 0xA4 : 0x64) + std::atan((toe_set / 2.0f) / (1000.0f * (2.0f * ax[a].radius))) * 180.0f / kPi;
        const float toe = ee_mul(toe_deg, kDeg);
        const float camber = ee_mul(ee_add(db(a ? 0xA0 : 0x60), ee_mul(0.25f, static_cast<float>(camber_set))), kDeg);
        const float inertia = ee_mul(2.0f, ee_mul(0.5f, ee_mul(ax[a].radius, ee_mul(ax[a].wheel_mass, ax[a].radius))));
        const float sn = std::sin(camber);
        float* hub = a ? s.hub_r : s.hub_f;
        hub[0] = ax[a].x;
        hub[1] = ee_sub(0.0f, ee_add(ax[a].radius, ee_mul(ee_mul(0.5f, width), sn)));
        hub[2] = ee_sub(ax[a].z, ee_mul(ax[a].radius, sn));
        (a ? s.wheel_radius_r : s.wheel_radius_f) = ax[a].radius;
        (a ? s.wheel_inertia_r : s.wheel_inertia_f) = inertia;
        (a ? s.tyre_grip_r : s.tyre_grip_f) = db(tyre + 0x40);
        (a ? s.toe_r : s.toe_f) = toe;
        (a ? s.camber_r_rad : s.camber_f_rad) = -camber;
    }

    s.total_mass = ee_add(s.mass, ee_mul(2.0f, ee_add(ax[0].wheel_mass, ax[1].wheel_mass)));
    float inertia[3];
    for (int i = 0; i < 3; ++i) {
        inertia[i] = ee_mul(0.8f, ee_mul(db(0x10 + 4 * i), s.total_mass));
        s.body_inv_inertia[i] = 1.0f / inertia[i];
    }
    // The wheelbase is symmetric around the origin, so each axle carries half of the weight.
    s.susp_preload = ee_mul(0.5f, ee_mul(kG, ee_mul(0.5f, s.total_mass)));

    for (int a = 0; a < 2; ++a) {
        Axle& x = ax[a];
        const size_t sp = a ? 0xF4 : 0xE0;
        // FUN_0016E650: 1 / (1/m + ((I^-1 (r x up)) x r) . up), with the mass without the wheels.
        const float rot = ee_add(ee_mul(ee_mul(x.x, s.body_inv_inertia[2]), x.x), ee_mul(ee_mul(x.z, s.body_inv_inertia[0]), x.z));
        x.mass = 1.0f / ee_add(1.0f / s.mass, rot);
        x.inv_mass = 1.0f / x.mass;
        x.k = ee_mul(kG, ee_mul(1000.0f, db(sp)));
        const float crit = chop(std::sqrt(static_cast<double>(ee_mul(ee_mul(4.0f, x.mass), x.k))));   // critical damping
        x.c_comp = ee_mul(db(sp + 4), crit);
        x.c_reb = ee_mul(db(sp + 8), crit);
        x.antiroll = ee_mul(kG, ee_mul(1000.0f, db(sp + 0x10)));
        x.min_z = std::min(0.0f, std::max(-s.susp_preload / x.k, db(a ? 0xDC : 0x9C)));
    }
    s.susp_mass_f = ax[0].mass;          s.susp_mass_r = ax[1].mass;
    s.susp_inv_mass_f = ax[0].inv_mass;  s.susp_inv_mass_r = ax[1].inv_mass;
    s.susp_k_f = ax[0].k;                s.susp_k_r = ax[1].k;
    s.susp_c_comp_f = ax[0].c_comp;      s.susp_c_comp_r = ax[1].c_comp;
    s.susp_c_reb_f = ax[0].c_reb;        s.susp_c_reb_r = ax[1].c_reb;
    s.susp_bump_f = db(0x98);            s.susp_bump_r = db(0xD8);
    s.susp_min_f = ax[0].min_z;          s.susp_min_r = ax[1].min_z;
    s.antiroll_f = ax[0].antiroll;       s.antiroll_r = ax[1].antiroll;
}

}  // namespace

bool CarPhysics::load_spec(const IFileSource& game, uint32_t car_id, const CarTune& tune, std::string& err) {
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
        curve_sum = ee_add(curve_sum, spec_.torque_curve[i]);
    }
    spec_.torque_curve[32] = lef(rec + 0x32C + 32 * 4);
    spec_.peak_torque = lef(rec + 0x328);
    spec_.torque_scale = lef(rec + 0x3B0);
    spec_.engine_brake_scale = lef(rec + 0x3B4);
    spec_.engine_inertia = ee_mul(ee_mul(curve_sum, spec_.peak_torque), 2.0e-5f);   // FUN_00165140
    spec_.flywheel_inertia = lef(rec + 0x3B8);

    spec_.turbo = le32(rec + 0x3BC) != 0;
    spec_.turbo_alt = le32(rec + 0x3D0) != 0;
    const float boost_t = lef(rec + 0x3C0);
    spec_.boost_time_inv = boost_t > 0.0f ? 1.0f / boost_t : 5.0f;
    spec_.boost_max = lef(rec + 0x3C4);
    spec_.boost_drop = lef(rec + 0x3CC);

    for (int i = 0; i < 9; ++i) spec_.shift_times[i] = lef(rec + 0x1EC + i * 4);
    spec_.drag_scale = lef(rec + 0x23C);
    spec_.downforce_f = ee_mul(lef(rec + 0x230), 0.00092774292f);
    spec_.downforce_r = ee_mul(lef(rec + 0x234), 0.00092774292f);
    const float bf = lef(rec + 0x10C);
    const float br = lef(rec + 0x11C);
    const float af = lef(rec + 0x110);
    const float ar = lef(rec + 0x120);
    const float bb = lef(rec + 0x140);
    spec_.handbrake_str = std::max(0.0f, lef(rec + 0x138));
    if (bf > 0.0f) spec_.brake_str_f = bf;
    if (br > 0.0f) spec_.brake_str_r = br;
    if (af > 0.0f && af < 1.0f) spec_.abs_f = af;
    if (ar > 0.0f && ar < 1.0f) spec_.abs_r = ar;
    if (bb > 0.0f && bb < 1.0f) spec_.brake_bias = bb;

    derive_chassis(rec, tune, spec_);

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
    // The oracle engine enters the race scene slightly above idle (84.2069 rad/s = 804.12 rpm at the first frame, V4277) and
    // relaxes to idle under engine braking; the revving of the countdown amplifies this offset.
    st_.omega_e = 84.20692f;
    st_.rpm = st_.omega_e * kRadToRpm;
}

void CarPhysics::step(const CarInput& raw_in, bool control_active) {
    CarInput in = control_active ? raw_in : CarInput{};

    // Before GO: preserve exact settled start pose/camera, while still running pre-GO engine revving and
    // steering input ramp (FUN_00166B40 / FUN_0016C200 run during countdown; when no steer is held, steer_s/angle stay 0).
    if (!control_active) {
        pre_go_engine(raw_in);
        const float steer_target = raw_in.steer;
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
            st_.steer_angle = (st_.steer_s >= 0.0f) ? (-L * st_.steer_s) : (L * (-st_.steer_s));
            // FUN_0016C200 C+0x14C: smoothed visual front-wheel steering angle.
            st_.steer_vis = 0.5f * (st_.steer_vis + clampf(st_.steer_angle, -M, M));
        }
        update_camera_filter();
        return;
    }

    // First controlled frame: the pre-GO pose is pinned at the display height (0.365); the oracle's rigid body rests at the
    // static suspension equilibrium 0.361144 (body origin offset by rb+0xC0 and the sag), so settle there once.
    if (!st_.started) {
        st_.started = true;
        st_.pos[1] = st_.start_y - 0.003856;
    }

    // 1. Frame start (FUN_0016CF00): hub points (FUN_0016CB70) and ground query / road frame (FUN_0016C750)
    // BEFORE suspension, gearbox, and steering so A, B, N, slip_est, yaw_rate, and body_roll are current.
    const float inv_mass = 1.0f / spec_.total_mass;
    float prev_vel_fwd = dot3(st_.vel, st_.rot + 0);
    double pos_start[3] = {st_.pos[0], st_.pos[1], st_.pos[2]};

    const float* F_body = st_.rot + 0;
    const float* U_body = st_.rot + 3;
    const float* R_body = st_.rot + 6;
    const float posf[3] = {static_cast<float>(st_.pos[0]), static_cast<float>(st_.pos[1]), static_cast<float>(st_.pos[2])};
    // Body frame origin = rigid-body position - R * (rb+0xC0), rb+0xC0 = (0, -0.00434, 0) (FUN_0016DF60).
    float org[3];
    for (int i = 0; i < 3; ++i) org[i] = posf[i] + 0.00434f * U_body[i];

    // Hub points (FUN_0016CB70): +0x1F0 (anchor) and +0x200 (anchor shifted along body-local U by wheel+0x1B0),
    // ground query at +0x200 (FUN_0016C750).
    const float kHubLocal[4][3] = {   // spec+0x380+0x60*w (x fwd, y up, z right); wheel 0 is on the right
        {spec_.hub_f[0], spec_.hub_f[1], -spec_.hub_f[2]},
        {spec_.hub_f[0], spec_.hub_f[1], spec_.hub_f[2]},
        {spec_.hub_r[0], spec_.hub_r[1], -spec_.hub_r[2]},
        {spec_.hub_r[0], spec_.hub_r[1], spec_.hub_r[2]},
    };
    float hub1f[4][3], hub200[4][3], contact_pos[4][3];
    GroundHit ghit[4];
    float h210[4];
    float n_sum[3] = {0.0f, 0.0f, 0.0f};
    int n_hits = 0;
    for (int w = 0; w < 4; ++w) {
        const float ly_disp = kHubLocal[w][1] + st_.susp_z[w];
        for (int i = 0; i < 3; ++i) {
            hub1f[w][i] = org[i] + F_body[i] * kHubLocal[w][0] + U_body[i] * kHubLocal[w][1] + R_body[i] * kHubLocal[w][2];
            hub200[w][i] = org[i] + F_body[i] * kHubLocal[w][0] + U_body[i] * ly_disp + R_body[i] * kHubLocal[w][2];
        }
        if (col_ && col_->loaded()) col_->query_ground(hub200[w][0], hub200[w][1], hub200[w][2], ghit[w]);
        st_.wheel_kind[w] = ghit[w].kind;
        if (ghit[w].hit) {
            for (int i = 0; i < 3; ++i) n_sum[i] += ghit[w].normal[i];
            ++n_hits;
        }
        const uint8_t kind = ghit[w].kind;
        const float surf0 = (kind == 4) ? -0.005f : (kind == 8 ? 0.05f : 0.0f);   // surface table +0x00
        h210[w] = hub200[w][1] - ghit[w].surface_y + surf0;                       // wheel+0x210
        contact_pos[w][0] = hub1f[w][0];
        contact_pos[w][1] = hub1f[w][1] - h210[w];                                 // wheel+0x254
        contact_pos[w][2] = hub1f[w][2];
    }
    if (n_hits > 0) {
        norm3(n_sum);
        for (int i = 0; i < 3; ++i) st_.road_normal[i] = n_sum[i];
    }
    float N[3] = {st_.road_normal[0], st_.road_normal[1], st_.road_normal[2]};

    // Road-plane frame from current N (FUN_0016C750): A = norm(N x R_body), B_native = -B_game = norm(N x A).
    float A[3];
    cross3(N, R_body, A);
    if (dot3(A, A) < 1e-8f) {
        A[0] = F_body[0]; A[1] = F_body[1]; A[2] = F_body[2];
    } else {
        norm3(A);
    }
    float B[3];
    cross3(N, A, B);
    norm3(B);

    // Slip-angle estimate C+0x6C, yaw rate dot(omega, U_body), and roll C+0x68 (FUN_0016C750).
    {
        const float v_fwd = dot3(st_.vel, A);
        const float v_lat = dot3(st_.vel, B);
        const float beta = (std::fabs(v_lat) < 0.3f * std::fabs(v_fwd))
                               ? (v_lat / std::max(std::fabs(v_fwd), 1e-4f))
                               : std::atan2(v_lat, std::fabs(v_fwd));
        const float v2 = dot3(st_.vel, st_.vel);
        st_.slip_est = -(std::min(v2, 10.0f) / 10.0f) * beta;
        // FUN_0016C200: counter-steer term uses dot(omega, U_body).
        st_.yaw_rate = dot3(st_.omega, U_body);
        st_.body_roll = dot3(U_body, B);
    }

    // 2. Suspension (FUN_0016C5D0 / FUN_00167710 / FUN_00167880).
    float f_susp[4] = {};
    bool contact[4] = {};
    {
        const float z_old[4] = {st_.susp_z[0], st_.susp_z[1], st_.susp_z[2], st_.susp_z[3]};
        for (int w = 0; w < 4; ++w) {
            const bool fr = (w < 2);
            const float m = fr ? spec_.susp_mass_f : spec_.susp_mass_r;
            const float im = fr ? spec_.susp_inv_mass_f : spec_.susp_inv_mass_r;
            const float k = fr ? spec_.susp_k_f : spec_.susp_k_r;
            const float c70 = fr ? spec_.susp_c_comp_f : spec_.susp_c_comp_r;
            const float c74 = fr ? spec_.susp_c_reb_f : spec_.susp_c_reb_r;
            const float bump_travel = fr ? spec_.susp_bump_f : spec_.susp_bump_r;
            const float min_tr = fr ? spec_.susp_min_f : spec_.susp_min_r;
            const float arb = fr ? spec_.antiroll_f : spec_.antiroll_r;
            const uint8_t kind = ghit[w].kind;
            // Road texture (FUN_00166570): sinusoid of the hub x/z with the surface amplitude (table +0x08).
            const float amp = (kind == 7) ? 0.01f : (kind == 8 ? 0.02f : 0.005f);
            const float u = hub1f[w][0] / 0.3412969f, vv = hub1f[w][2] / 0.5847953f;
            const float tex = -((std::sin(((u - std::floor(u)) + (vv - std::floor(vv))) * 6.2831855f) + 1.0f) / 2.0f) * amp;
            const float x = -h210[w] - tex;
            // Hub velocity along the road normal (rigid body point velocity, w lane excluded).
            const float rr[3] = {hub1f[w][0] - posf[0], hub1f[w][1] - posf[1], hub1f[w][2] - posf[2]};
            float oxr[3];
            cross3(st_.omega, rr, oxr);
            const float v0 = -((st_.vel[0] + oxr[0]) * N[0] + (st_.vel[1] + oxr[1]) * N[1] + (st_.vel[2] + oxr[2]) * N[2]);

            float z = st_.susp_z[w];
            float pos_s = z + x;
            float load = spec_.susp_preload;
            const float A_ = (((m * 9.8f) / k + z) * k - arb * (z_old[w ^ 1] - z_old[w]) * 0.5f) * kDt / c74;
            float c = c74;
            bool air = false;
            if (x > 0.0f) c = c70;
            else if (A_ > 0.0f && x < -A_) { z -= A_; load = 0.0f; air = true; }
            if (!air) {
                float v = v0;
                float P = v0 * m - c * x;
                for (int i = 0; i < kSubsteps; ++i) {
                    const float bs = bump_travel * 0.8f;
                    float F = (bs <= pos_s) ? ((0.0f - k * pos_s) - k * (pos_s - bs) * 20.0f) : (0.0f - k * pos_s);
                    F = (v > 0.0f) ? (F - c70 * v) : (F - c74 * v);
                    P = F * kSubDt + P;
                    v = P * im;
                    pos_s = v * kSubDt + pos_s;
                }
                z = pos_s;
                load = spec_.susp_preload + (m * (-(v - v0))) / kDt;
            }
            if (z < min_tr) { z = min_tr; load = 0.0f; }
            if (load <= 0.0f) load = 0.0f;
            st_.susp_z[w] = z;
            f_susp[w] = load;
            contact[w] = load > 0.0f;
            st_.wheel_load[w] = load;
        }
    }

    // FUN_0016CF00 (0x0016CF50..0x0016CF90): collision body +0x80 = -min(wheel+0x1B0) after FUN_0016C5D0 suspension.
    st_.box_b80 = -std::min(std::min(st_.susp_z[0], st_.susp_z[1]), std::min(st_.susp_z[2], st_.susp_z[3]));

    // 3. Gearbox & clutch (FUN_00167C90, MT mode).
    if (st_.gear == 0 && st_.throttle > 0.0f && st_.brake > 0.0f) {
        // N with throttle and brake both held: clutch stays open, no gear is engaged (FUN_00167C90).
        st_.clutch = 0.0f;
    } else if (st_.shift_timer > 0.0f) {
        st_.shift_timer -= kDt;
        if (st_.rpm < 2000.0f && st_.throttle == 0.0f && st_.old_gear == 0) {
            // FUN_00167C90 (0x00168354..0x001683BC): throttle released during low-RPM launch aborts back to N.
            st_.shift_timer = 0.0f;
            st_.clutch = 1.0f;
            st_.gear = 0;
        } else if (st_.shift_timer <= 0.0f) {
            st_.shift_timer = 0.0f;
            st_.clutch = 1.0f;
            st_.old_gear = st_.gear;
        } else if (st_.old_gear == 0) {
            st_.clutch = 1.0f - st_.shift_timer * st_.shift_inv;
        } else if (st_.old_gear < st_.gear) {
            const float ratio_up = spec_.gear_ratios[st_.gear] * spec_.final_drive;
            float avg_w = 0.0f;
            if (spec_.drive_layout == 0) avg_w = 0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]);
            else if (spec_.drive_layout == 1) avg_w = 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]);
            else avg_w = 0.25f * (st_.wheel_omega[0] + st_.wheel_omega[1] + st_.wheel_omega[2] + st_.wheel_omega[3]);
            if (st_.omega_e < avg_w * ratio_up) {
                st_.clutch = 1.0f;
                st_.shift_timer = 0.0f;
            }
        }
    } else if (st_.gear > 0 && st_.handbrake > 0.0f) {
        st_.clutch = 0.0f;   // FUN_00167C90 (0x001686A0): the handbrake keeps the clutch open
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
    } else if (st_.gear != 0 && st_.clutch == 1.0f &&
               (st_.rpm / spec_.max_rpm) < 1.5f * spec_.idle_frac && st_.throttle == 0.0f) {
        // FUN_00167C90 (0x001688CC..0x00168938): auto-shift to N at idle/stop when throttle is released.
        st_.old_gear = st_.gear;
        st_.gear = 0;
        st_.clutch = 0.0f;
        st_.shift_timer = 0.0f;
    } else if (st_.gear == 1 && dot3(st_.vel, A) < -1.0f) {
        // FUN_00167C90 (0x00168874..0x0016889C): rolling backwards faster than 1 m/s in 1st pops to N.
        st_.old_gear = st_.gear;
        st_.gear = 0;
        st_.clutch = 0.0f;
        st_.shift_timer = 0.0f;
    }

    // 4. Steering input ramp (FUN_00166B40, used for the d-pad and the stick alike: the stick only sets a partial target) and steering geometry (FUN_0016C200), using current slip_est & yaw_rate.
    const float steer_target = in.steer;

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
        // FUN_0016C200: counter-steer term extends the opposite-lock bound.
        const float ca = st_.slip_est * 0.6f + st_.yaw_rate * 0.4f;
        const float lo = std::max(-kPi * 0.5f, std::min(-L, ca));
        const float hi = std::min(+kPi * 0.5f, std::max(L, ca));
        st_.steer_angle = (st_.steer_s >= 0.0f) ? (lo * st_.steer_s) : (hi * (-st_.steer_s));
        // FUN_0016C200 C+0x14C: smoothed visual front-wheel steering angle.
        st_.steer_vis = 0.5f * (st_.steer_vis + clampf(st_.steer_angle, -M, M));
    }

    // 5. Wheel frames (FUN_0016BD20, after the suspension update): toe = static + lateral-force compliance + 0.1 * roll steer
    // from the wheel travel z (atan2(z, hub lateral offset)); camber (wheel+0x1D0) is the static value, sign by side.
    float toe[4], camber[4];
    {
        const float ly_f = -spec_.hub_f[2], ly_r = -spec_.hub_r[2];
        // The game's wheel axes use B = A x N, the native B is the opposite vector (B = N x A): every angle and lateral force
        // of the game formula changes sign here (toe_native = -toe_game, Fy_game = -Fy_native).
        const float o0 = spec_.toe_f - st_.wheel_fy[0] * 3.5618966e-6f - 0.1f * std::atan2(st_.susp_z[0], ly_f);
        const float o1 = -spec_.toe_f - st_.wheel_fy[1] * 3.5618966e-6f + 0.1f * std::atan2(st_.susp_z[1], ly_f);
        const float o2 = spec_.toe_r + st_.wheel_fy[2] * 1.7809483e-6f + 0.1f * std::atan2(st_.susp_z[2], ly_r);
        const float o3 = -spec_.toe_r + st_.wheel_fy[3] * 1.7809483e-6f - 0.1f * std::atan2(st_.susp_z[3], ly_r);
        toe[0] = -o0; toe[1] = -o1; toe[2] = -o2; toe[3] = -o3;
        camber[0] = -spec_.camber_f_rad; camber[1] = spec_.camber_f_rad;
        camber[2] = -spec_.camber_r_rad; camber[3] = spec_.camber_r_rad;
    }
    float fwd_w[4][3], lat_w[4][3];
    for (int w = 0; w < 4; ++w) {
        const float dw = ((w < 2) ? st_.steer_angle : 0.0f) + toe[w];
        const float cs = std::cos(dw), sn = std::sin(dw);
        for (int i = 0; i < 3; ++i) {
            fwd_w[w][i] = cs * A[i] - sn * B[i];
            lat_w[w][i] = sn * A[i] + cs * B[i];
        }
    }

    // 6. Per-wheel peak grip (FUN_0016B8B0, spec 4.2 & 4.3)
    float grip_peak[4] = {};
    for (int w = 0; w < 4; ++w) {
        if (!contact[w]) continue;
        const float g = (f_susp[w] * 0.2f) / (6268.0f * 1.2f);
        const float c2 = std::max(0.0f, pacejka(g, 5.4f, 1.855f, 1.0f, -0.207f));
        const float tg = (w < 2) ? spec_.tyre_grip_f : spec_.tyre_grip_r;
        const float align_fac = std::max(0.0f, 1.0f - std::fabs(st_.body_roll - camber[w]) / (kPi * 0.5f));
        grip_peak[w] = tg * c2 * 6268.0f * 1.2f * surface_mu_for_kind(ghit[w].kind) * align_fac;
    }

    // 7. Centre diff split for 4WD (FUN_0016B5D0) and engine torque/boost (FUN_0016B3C0 / FUN_0016B070).
    float front_share = 0.5f;
    if (spec_.drive_layout == 0) front_share = 1.0f;
    else if (spec_.drive_layout == 1) front_share = 0.0f;
    else if (st_.gear > 0) {
        const float wf = std::fabs(0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]));
        const float wr = std::fabs(0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]));
        if (wf + wr > 0.0f) front_share = std::min(0.5f, wr / (wf + wr));
    }
    const float rear_share = 1.0f - front_share;
    const float t_eng = engine_torque();

    const float ratio = (st_.gear > 0) ? spec_.gear_ratios[st_.gear] * spec_.final_drive : 0.0f;
    const float k_clutch = (st_.gear > 0) ? (st_.clutch * st_.clutch) : 0.0f;
    const float i_e = spec_.engine_inertia + spec_.flywheel_inertia;
    const float i_axle_f = spec_.wheel_inertia_f * 0.5f;
    const float i_axle_r = spec_.wheel_inertia_r * 0.5f;

    float fx_acc[4] = {}, fy_acc[4] = {};
    float v_frozen[3] = {st_.vel[0], st_.vel[1], st_.vel[2]};
    for (int s = 0; s < kSubsteps; ++s) {
        // ABS modulation (FUN_00165DA0): active at >= 10 km/h while braking; releases per-wheel brake
        // whenever braking slip magnitude sqrt(sx^2 + sy^2) exceeds (1 - abs_factor) on a grounded wheel.
        float wheel_brake_eff[4] = {st_.brake, st_.brake, st_.brake, st_.brake};
        for (int w = 0; w < 4; ++w) st_.abs_active[w] = false;
        if (spec_.abs_enabled && st_.speed_ms * 3.6f >= 10.0f && st_.brake > 0.0f) {
            for (int w = 0; w < 4; ++w) {
                if (!contact[w]) continue;
                const float thresh = 1.0f - ((w < 2) ? spec_.abs_f : spec_.abs_r);
                const float sx = st_.wheel_slip_x[w];
                const float sy = st_.wheel_slip_y[w];
                if (sx < 0.0f) {
                    const float slip_mag = std::sqrt(sy * sy + sx * sx);
                    if (slip_mag > thresh) {
                        wheel_brake_eff[w] = 0.0f;
                        st_.abs_active[w] = true;
                    }
                }
            }
        }

        // Per-wheel brake force (FUN_00165C90): static_load * (brake_str * 2 * bias) * wheel_brake_eff.
        float brake_force[4] = {};
        if (st_.brake > 0.0f) {
            const float bf_f = spec_.susp_preload * (spec_.brake_str_f * 2.0f * spec_.brake_bias);
            const float bf_r = spec_.susp_preload * (spec_.brake_str_r * 2.0f * (1.0f - spec_.brake_bias));
            brake_force[0] = wheel_brake_eff[0] * bf_f;
            brake_force[1] = wheel_brake_eff[1] * bf_f;
            brake_force[2] = wheel_brake_eff[2] * bf_r;
            brake_force[3] = wheel_brake_eff[3] * bf_r;
        }
        // The handbrake is added on the rear wheels, outside the ABS factor.
        const float hand = st_.handbrake * (spec_.susp_preload * spec_.handbrake_str);
        brake_force[2] += hand;
        brake_force[3] += hand;

        // Tyre forces (FUN_00165650, spec 4.1): slip from the frozen rigid-body velocity at the hub point +0x200.
        float fx[4] = {}, fy[4] = {};
        for (int w = 0; w < 4; ++w) {
            if (!contact[w]) {
                st_.wheel_slip_x[w] = 0.0f;
                st_.wheel_slip_y[w] = 0.0f;
                continue;
            }
            const float r_h[3] = {hub200[w][0] - posf[0], hub200[w][1] - posf[1], hub200[w][2] - posf[2]};
            float oxr[3];
            cross3(st_.omega, r_h, oxr);
            const float v_patch[3] = {v_frozen[0] + oxr[0], v_frozen[1] + oxr[1], v_frozen[2] + oxr[2]};
            const float vx = dot3(v_patch, fwd_w[w]);
            const float vlat = dot3(v_patch, lat_w[w]);

            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float v_per = st_.wheel_omega[w] * rw;
            const float den = std::max(0.36f, std::max(std::fabs(v_per), std::hypot(vx, vlat)));
            const float sr = clampf((v_per - vx) / den, -1.0f, 1.0f);
            const float sl = clampf(-vlat / den, -1.0f, 1.0f);
            // FUN_00165650 (0x00165960..0x0016597C, 0x00165C10): wheel+0x108 negated when vx < 0 so < 0 is always braking.
            st_.wheel_slip_x[w] = (vx < 0.0f) ? -sr : sr;
            st_.wheel_slip_y[w] = sl;

            const float mu_x = pacejka(sr, 26.66f, 1.5f, 1.0f, 0.643f);
            const float mu_y = pacejka(sl, 7.11f, 1.41f, 1.0f, 0.0815f);
            const float dvx = std::fabs(v_per - vx);
            const float dvz = std::fabs(vlat);
            const float dv_tot = std::max(0.36f, std::hypot(v_per - vx, vlat));
            st_.wheel_slip_speed[w] = std::hypot(v_per - vx, vlat);   // wheel+0x314 (the last substep's value is what the wear reads)

            float fx_n = mu_x * (dvx / dv_tot);
            float fy_n = mu_y * (dvz / dv_tot);
            const float f_hyp = std::hypot(fx_n, fy_n);
            if (f_hyp > 1.0f) {
                fx_n /= f_hyp;
                fy_n /= f_hyp;
            }
            fx[w] = fx_n * grip_peak[w];
            fy[w] = fy_n * grip_peak[w];
            // Surface quadratic drag (FUN_00165650, table 0x00396EF0: 0.0002 on kind 8 grass/dirt).
            const float surf_drag = (ghit[w].kind == 8) ? 0.0002f : 0.0f;
            if (surf_drag > 0.0f) {
                fx[w] -= surf_drag * grip_peak[w] * vx * std::fabs(vx);
                fy[w] -= surf_drag * grip_peak[w] * vlat * std::fabs(vlat);
            }
            fx_acc[w] += fx[w] * (1.0f / kSubsteps);
            fy_acc[w] += fy[w] * (1.0f / kSubsteps);
        }

        // Rolling resistance (FUN_0016AF40)
        for (int w = 0; w < 4; ++w) {
            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float iw = (w < 2) ? i_axle_f : i_axle_r;
            const float d = kSubDt * (std::fabs(f_susp[w] * 0.015f * rw) / iw);
            if (st_.wheel_omega[w] > 0.0f) st_.wheel_omega[w] = std::max(0.0f, st_.wheel_omega[w] - d);
            else if (st_.wheel_omega[w] < 0.0f) st_.wheel_omega[w] = std::min(0.0f, st_.wheel_omega[w] + d);
        }

        // Drivetrain & engine speed integration (FUN_0016A190): per-wheel load torque includes brake force opposing omega.
        float t_wheel[4] = {};
        for (int w = 0; w < 4; ++w) {
            const float rw = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float wo = st_.wheel_omega[w];
            const float sgn = (wo == 0.0f) ? 0.0f : ((wo > 0.0f) ? -1.0f : 1.0f);
            const float fb = std::fabs(brake_force[w]) * sgn;
            t_wheel[w] = rw * (fb - fx[w]);
        }
        const float t_load_f = t_wheel[0] + t_wheel[1];
        const float t_load_r = t_wheel[2] + t_wheel[3];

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
                // C+0x8A0 (FUN_0016A190): mean of the two axle means left by the previous substep (before this
                // substep's rolling resistance); 0 at the start -> current wheels.
                const float wf = 0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]);
                const float wr = 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]);
                const float a8 = (st_.w_mean_prev != 0.0f) ? st_.w_mean_prev : 0.5f * (wf + wr);
                const float denom =
                    kSubDt * (i_e * ratio * ratio * (front_share / i_axle_f + rear_share / i_axle_r) + 4.0f);
                const float num =
                    (ratio * a8 * 4.0f +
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

        if (spec_.drive_layout >= 2) {
            // FUN_001698D0 limited-slip differential on each axle (decoded; matches the oracle substep trace to 1e-3
            // rad/s). a = axle acceleration sum, I = per-wheel inertia, t_w = r * (fb_signed - FX_w).
            auto lsd = [&](int w0, float a, float I, float r, float kthr, float kcoast, float pre) {
                const int w1 = w0 + 1;
                if (std::fabs(a) <= 0.01f) {
                    for (int q = 0; q < 2; ++q) {
                        if (brake_force[w0 + q] != 0.0f) st_.wheel_omega[w0 + q] = 0.0f;
                    }
                    return;
                }
                const float t0 = t_wheel[w0], t1 = t_wheel[w1];
                const float f0 = std::fabs(fx[w0]), f1 = std::fabs(fx[w1]);
                const float lim = ((st_.throttle > 0.0f) ? kthr : kcoast) * std::fabs(a * I) + pre;
                float x0, x1;
                if (f0 == 0.0f && f1 == 0.0f) { x0 = x1 = 0.5f * a; }
                else {
                    // 0x00169A94..0x00169ABC, with the EE rounding: when one wheel is off the ground (fx = 0) its d is zero up to
                    // the rounding error, and the sign test below decides which wheel gets the locking torque. Chopping
                    // makes d0 > 0 under drive, so the left and the right wheel behave the same; rounding to nearest does not.
                    const float acc = ee_add(ee_mul(t0, f0), ee_mul(f1, ee_mul(a, I)));
                    x0 = (ee_sub(acc, ee_mul(t1, f1)) / I) / ee_add(f0, f1);
                    x1 = ee_sub(a, x0);
                }
                float d0 = ee_sub(ee_mul(x0, I), t0), d1 = ee_sub(ee_mul(x1, I), t1);
                const float ad0 = std::fabs(d0), ad1 = std::fabs(d1);
                const bool b1 = ad1 < ad0;
                if (lim <= std::max(ad0, ad1) - std::min(ad0, ad1)) {
                    if ((b1 && d0 > 0.0f) || (!b1 && d0 <= 0.0f)) { d0 -= lim * 0.5f; d1 += lim * 0.5f; }
                    else { d0 += lim * 0.5f; d1 -= lim * 0.5f; }
                    x0 = (d0 + t0) / I; x1 = (d1 + t1) / I;
                } else {
                    x1 = ee_sub(ee_add(st_.wheel_omega[w0], ee_mul(a, kSubDt)), st_.wheel_omega[w1]) / ee_mul(2.0f, kSubDt);
                    x0 = ee_sub(a, x1);
                }
                // 0x00169BB8..0x00169D24: a wheel that would cross zero (or that the brake holds) stops, and the part of its
                // acceleration it did not use is taken from the other wheel (never past zero). Two passes, because the
                // second wheel can stop after the first one was checked. With the EE rounding a wheel stopped this way through its
                // partner keeps a tiny positive speed, which the centre differential split (ratio of the axle speeds) reads.
                float xs[2] = {x0, x1};
                bool stopped[2] = {false, false};
                for (int pass = 0; pass < 2; ++pass) {
                    for (int q = 0; q < 2; ++q) {
                        if (stopped[q]) continue;
                        const float wo = st_.wheel_omega[w0 + q];
                        const float wn = ee_add(wo, ee_mul(kSubDt, xs[q]));
                        if (wo * wn < 0.0f) stopped[q] = true;
                        else if (wo == 0.0f && std::fabs(xs[q]) < ee_mul(r, std::fabs(brake_force[w0 + q])) / I) stopped[q] = true;
                        if (!stopped[q]) continue;
                        const float excess = ee_sub(xs[q], ee_sub(0.0f, wo) / kSubDt);
                        const float xp = xs[1 - q];
                        const float xn = (xp * excess <= 0.0f) ? ee_add(xp, excess) : ee_sub(xp, excess);
                        xs[1 - q] = (xn * xp <= 0.0f) ? 0.0f : xn;
                    }
                }
                for (int q = 0; q < 2; ++q) {
                    float& wo = st_.wheel_omega[w0 + q];
                    wo = stopped[q] ? 0.0f : ee_add(wo, ee_mul(kSubDt, xs[q]));
                }
            };
            lsd(0, dw_wf, i_axle_f, spec_.wheel_radius_f, 0.6f, 0.0f, 32.0f);
            lsd(2, dw_wr, i_axle_r, spec_.wheel_radius_r, 1.5f, 1.0f, 65.0f);
            st_.w_mean_prev = 0.5f * (0.5f * (st_.wheel_omega[0] + st_.wheel_omega[1]) + 0.5f * (st_.wheel_omega[2] + st_.wheel_omega[3]));
        }
        for (int w = 0; w < 4; ++w) {
            if (spec_.drive_layout < 2) {
                // FWD/RWD (FUN_00169FB0 not ported): each tyre decelerates its own wheel (FIT).
                float dw = (w < 2) ? dw_wf : dw_wr;
                const float rw_ = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
                const float ia = (w < 2) ? i_axle_f : i_axle_r;
                const float sum_t = (w < 2) ? t_load_f : t_load_r;
                dw += (t_wheel[w] - 0.5f * sum_t) / (0.5f * ia);
                const float wo = st_.wheel_omega[w];
                float wn = wo + dw * 0.5f * kSubDt;
                if (wo * wn < 0.0f) {
                    wn = 0.0f;
                } else if (wo == 0.0f && std::fabs(dw * 0.5f) <= (rw_ * std::fabs(brake_force[w])) / (0.5f * ia)) {
                    wn = 0.0f;
                }
                st_.wheel_omega[w] = wn;
            }
        }

        st_.omega_e += dw_e * kSubDt;
        const float min_w = spec_.idle_frac * spec_.max_rpm * kRpmToRad;
        const float max_w = spec_.redline_frac * spec_.max_rpm * kRpmToRad;
        st_.omega_e = clampf(st_.omega_e, min_w, max_w);
        st_.rpm = st_.omega_e * kRadToRpm;
    }
    for (int w = 0; w < 4; ++w) st_.wheel_fy[w] = fy_acc[w];   // wheel+0x2CC (mean over the substeps)

    // Rigid body forces & torques (FUN_0016A810 + FUN_0016AA50 + FUN_0016E9B0, spec 4.4, 5.5), once per frame.
    {
        float F_tot[3] = {0.0f, -spec_.total_mass * 9.8f, 0.0f};
        float T_tot[3] = {0.0f, 0.0f, 0.0f};

        // FUN_0016AA50: aero drag along the road-plane axes from the frame-start velocity components (C+0x190 = v.A,
        // C+0x198 = v.B_game; the native B is the opposite vector, the force opposes the velocity either way), and the
        // downforce (spec+0x714 front / 0x718 rear) * vA^2/2 along -N added to each wheel's vector (always, contact or not),
        // plus the induced drag -v_hat * vA^2 * (0x714 + 0x718), only when vA > 0.
        const float vA = dot3(v_frozen, A), vB = dot3(v_frozen, B);
        {
            const float k = spec_.drag_scale;   // spec+0x710 * C+0x96c (1.0)
            const float fl = k * vA * vA * spec_.drag_coeff * 0.6f;
            const float ft = k * vB * vB * spec_.drag_lat_coeff * 0.6f;
            const float sl = (vA > 0.0f) ? -fl : fl;
            const float st = (vB > 0.0f) ? -ft : ft;
            for (int i = 0; i < 3; ++i) F_tot[i] += sl * A[i] + st * B[i];
            if (vA > 0.0f) {
                const float v_mag = std::sqrt(dot3(v_frozen, v_frozen));
                if (v_mag > 0.0f) {
                    const float ind = vA * vA * (spec_.downforce_f + spec_.downforce_r);
                    for (int i = 0; i < 3; ++i) F_tot[i] -= (v_frozen[i] / v_mag) * ind;
                }
            }
        }
        const float q_dyn = (vA > 0.0f) ? vA * vA * 0.5f : 0.0f;
        for (int w = 0; w < 4; ++w) {
            float F_w[3] = {0.0f, 0.0f, 0.0f}, t_w[3];
            const float dfk = ((w < 2) ? spec_.downforce_f : spec_.downforce_r) * q_dyn;
            for (int i = 0; i < 3; ++i) F_w[i] = -N[i] * dfk;
            if (contact[w])
                for (int i = 0; i < 3; ++i)
                    F_w[i] += f_susp[w] * N[i] + fx_acc[w] * fwd_w[w][i] + fy_acc[w] * lat_w[w][i];
            for (int i = 0; i < 3; ++i) F_tot[i] += F_w[i];
            const float r_c[3] = {contact_pos[w][0] - posf[0], contact_pos[w][1] - posf[1], contact_pos[w][2] - posf[2]};
            cross3(r_c, F_w, t_w);
            if (contact[w]) {
                // FUN_0016AA50 wheel loop: FUN_0016E8A0(body, V, wheel+0x250) adds only the torque r x V (no force), with
                // V = load * (up - n_w * (n_w . up)): the world-up weight component tangential to the wheel's ground normal (wheel+0x220).
                const float* nw = ghit[w].normal;
                const float dn = nw[1];
                const float tv[3] = {-nw[0] * dn * f_susp[w], (1.0f - nw[1] * dn) * f_susp[w], -nw[2] * dn * f_susp[w]};
                float t_tan[3];
                cross3(r_c, tv, t_tan);
                for (int i = 0; i < 3; ++i) t_w[i] += t_tan[i];
            }
            for (int i = 0; i < 3; ++i) T_tot[i] += t_w[i];
        }

        for (int i = 0; i < 3; ++i) st_.vel[i] += F_tot[i] * inv_mass * kDt;
        const float v_new = std::sqrt(dot3(st_.vel, st_.vel));
        if (v_new > 103.0f) {
            const float sc = 103.0f / v_new;
            for (int i = 0; i < 3; ++i) st_.vel[i] *= sc;
        }
        for (int i = 0; i < 3; ++i) st_.pos[i] += static_cast<double>(st_.vel[i] * kDt);

        // Tumble protection (FUN_0016A810 wheel loop, decoded from the oracle write trace): while the car's up vector has U.y < 0.9
        // the body angular velocity is REPLACED by U x N (N = C+0x70, the ground normal): FUN_0016EE40 rebuilds L = R I R^T (U x N) and
        // omega = Iinv L (the matrix round trip returns U x N), then the frame's accumulated torque is added on top. This is what wipes
        // the spin in the oracle (|L| 2700 -> 33) and aligns the car with the road.
        if (st_.rot[4] < 0.9f) {
            float wset[3];
            cross3(st_.rot + 3, N, wset);
            for (int i = 0; i < 3; ++i) st_.omega[i] = wset[i];
            mul_world_inertia(st_.rot, spec_.body_inv_inertia, st_.omega, st_.ang_mom);   // FUN_0016EE40: L = R I R^T omega
        }
        // FUN_0016E9B0: L += T * dt (no angular damping: body+0x180 = 0 in every dump), omega = IinvWorld * L with the matrix of the
        // previous refresh (the current rotation here: the quaternion is advanced AFTER omega), |omega| clamp (body+0x70 = 4) scales L too.
        for (int i = 0; i < 3; ++i) st_.ang_mom[i] += T_tot[i] * kDt;
        mul_world_inv_inertia(st_.rot, spec_.body_inv_inertia, st_.ang_mom, st_.omega);
        const float w_new = std::sqrt(dot3(st_.omega, st_.omega));
        if (w_new > 4.0f) {
            const float sc = 4.0f / w_new;
            for (int i = 0; i < 3; ++i) { st_.omega[i] *= sc; st_.ang_mom[i] *= sc; }
        }
        integrate_quat(st_.quat, st_.omega, kDt);
        rot_from_quat(st_.quat, st_.rot);
    }

    for (int i = 0; i < 3; ++i) st_.vel_avg[i] = static_cast<float>((st_.pos[i] - pos_start[i]) * 60.0);
    // 6. Wall collision world step (FUN_00158960: shape update, FUN_00157340 sweep query, FUN_001574B0 response).
    if (col_ && col_->loaded()) wall_step(inv_mass);
    limit_attitude();

    // 7. Derived scalars & camera orientation filter
    const float l = std::hypot(st_.rot[0], st_.rot[2]);
    if (l > 1e-6f) {
        st_.forward[0] = st_.rot[0] / l;
        st_.forward[1] = 0.0f;
        st_.forward[2] = st_.rot[2] / l;
    }
    st_.yaw_rad = std::atan2(st_.rot[0], -st_.rot[2]);
    const float vel_fwd = dot3(st_.vel, st_.rot + 0);
    // phys+0x40 = rb+0xA0 = FUN_00143140(vel) = sqrt(FUN_00142C60(vel, vel)).
    // SLPM_660.22 FUN_00142C60 uses vmul.xyz + vaddy.x + vaddz.x (strictly 3-lane dot, no w lane).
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
    pad_filter(in, false);
}

namespace {
constexpr float kBoxHalf[3] = {2.08942f, 0.58187f, 0.914511f};  // box half extents (F, U, R) from the car shape object; U at body +0x80 = 0 (FUN_00159720: bottom lowered by +0x80)
constexpr float kBoxTop = 0.97663f;                              // top face above the rigid-body position along U (fixed)
// Oracle shape objects 0xB80F90 / 0xB811A0 (children of the collision body C+0x15C = 0xB723B0): the box centre sits 0.03988 behind the
// rigid-body origin along F (constant to 1e-5 over the whole run) and 0.0 along R; its top face is fixed at +0.97663 along U, the bottom
// face follows the lowest wheel (half U = 0.58187 + 0.5 * body+0x80, exact to 1e-6 on the oracle shapes; it sets the clipped contact polygon).
constexpr float kBoxFwd = -0.03988f;
}  // namespace

void CarPhysics::box_pose(Obb& b) const {
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) b.ax[k][i] = st_.rot[k * 3 + i];
    for (int i = 0; i < 3; ++i) {
        b.h[i] = kBoxHalf[i];
    }
    // The box bottom follows the lowest wheel: half height = base + 0.5 * body+0x80 (the swept shape of FUN_00159720/FUN_0015B4E0 keeps the top).
    b.h[1] = kBoxHalf[1] + 0.5f * st_.box_b80;
    const float lift = kBoxTop - b.h[1];
    for (int i = 0; i < 3; ++i)
        b.c[i] = static_cast<float>(st_.pos[i]) + lift * st_.rot[3 + i] + kBoxFwd * st_.rot[i];
}

// Attitude guard (not in the game, never active in the oracle runs: its roll/pitch stay below 0.47 rad): the chaotic divergence
// of the wall/landing impulses can otherwise tumble the native car (oracle wall4 recovers from the same kicks). Roll and pitch
// (world-up based: asin(R.y), asin(F.y)) are held at kAttitudeLimit by rotating the body about its F / R axis and cancelling
// the angular velocity component that drives it further out.
void CarPhysics::limit_attitude() {
    // DISABLED: the tumble protection rule (U.y < 0.9 -> omega = U x N) replaces it; this guard is kept as a safety net (roll/pitch 0.55) and
    // see fix13.md. guard_hits() counts the corrections when it is enabled.
    constexpr bool kAttitudeGuard = false;   // off: the game rule above (tumble protection) replaces it; set true to re-enable
    if (!kAttitudeGuard) return;
    constexpr float kAttitudeLimit = 0.55f;
    const float s_lim = std::sin(kAttitudeLimit);
    for (int pass = 0; pass < 2; ++pass) {
        const float* F = st_.rot + 0;
        const float* U = st_.rot + 3;
        const float* R = st_.rot + 6;
        // pass 0: roll about F (the quantity is R.y); pass 1: pitch about R (the quantity is F.y).
        const float* ax = (pass == 0) ? F : R;
        const float* tv = (pass == 0) ? R : F;   // vector whose y component is limited
        const float a = tv[1];
        if (std::fabs(a) <= s_lim) continue;
        ++guard_hits_;
        float c[3];
        cross3(ax, tv, c);                        // ax x tv: tv' = tv cos(d) + c sin(d)
        const float t = (a > 0.0f) ? s_lim : -s_lim;
        const float amp = std::sqrt(a * a + c[1] * c[1]);
        if (amp < std::fabs(t) || amp < 1e-6f) continue;
        const float phi = std::atan2(c[1], a);
        const float acs = std::acos(clampf(t / amp, -1.0f, 1.0f));
        float d1 = phi + acs, d2 = phi - acs;
        auto wrap = [](float x) { while (x > kPi) x -= kTwoPi; while (x < -kPi) x += kTwoPi; return x; };
        d1 = wrap(d1);
        d2 = wrap(d2);
        const float delta = (std::fabs(d1) < std::fabs(d2)) ? d1 : d2;
        const float axis[3] = {ax[0], ax[1], ax[2]};
        const float rotv[3] = {axis[0] * delta, axis[1] * delta, axis[2] * delta};
        integrate_quat(st_.quat, rotv, 1.0f);
        rot_from_quat(st_.quat, st_.rot);
        // remove the angular velocity along the axis when it still drives the angle outward (the correction opposes it)
        const float wa = dot3(st_.omega, axis);
        if (wa * delta < 0.0f)
            for (int i = 0; i < 3; ++i) st_.omega[i] -= wa * axis[i];
        (void)U;
    }
}

void CarPhysics::wall_step(float inv_mass) {
    Obb cur;
    box_pose(cur);
    if (!st_.box_valid) {
        st_.box_prev = cur;
        st_.box_valid = true;
    }
    // FUN_00157340: post-decrement loops with initial count 1 (while (n--) for s6, s3, s0), so the static
    // wall query + FUN_001574B0 impulse/push-out executes at most once per frame.
    std::vector<WallContact> raw;
    std::vector<WallContact> cts;
    st_.wall_contacts = 0;
    st_.wall_j = 0.0f;

    auto resolve_contacts = [&]() -> bool {
        // FUN_00194D00: swept SAT uses centre displacement disp_c = cur.c - prev.c,
        // while depth/incidence use mean displacement disp_avg = 0.5 * (disp_c + (corner0 - prev_corner0)).
        float disp_c[3], disp_avg[3];
        for (int i = 0; i < 3; ++i) {
            const float dc = cur.c[i] - st_.box_prev.c[i];
            const float c0 = cur.c[i] + cur.h[0] * cur.ax[0][i] + cur.h[1] * cur.ax[1][i] + cur.h[2] * cur.ax[2][i];
            const float p0 = st_.box_prev.c[i] + st_.box_prev.h[0] * st_.box_prev.ax[0][i] +
                             st_.box_prev.h[1] * st_.box_prev.ax[1][i] + st_.box_prev.h[2] * st_.box_prev.ax[2][i];
            disp_c[i] = dc;
            disp_avg[i] = 0.5f * (dc + (c0 - p0));
        }
        col_->query_walls(cur, disp_c, disp_avg, raw);
        if (raw.empty()) return false;

        WallContact deepest_raw;
        float dmax_raw = 0.01f;
        const bool has_deepest = merge_wall_contacts(raw, cts, deepest_raw, dmax_raw);
        // FUN_001574B0 iterates in the merged list order returned by FUN_001579E0 (no depth sort).
        st_.wall_contacts += static_cast<int>(cts.size());
        if (cts.empty()) return false;

        // Position correction along the deepest contact normal (SLPM_660.22 FUN_001574B0 / FUN_001579E0 / FUN_0016F390):
        // use strictly FUN_001579E0's deepest contact (c.depth > 0.01f), without infinite-plane c.pen push-out which
        // otherwise pins the car against short wall end-caps (such as the 0.25 m pit-wall nose).
        const WallContact* deepest = has_deepest ? &deepest_raw : nullptr;
        const float dmax = has_deepest ? dmax_raw : 0.01f;
        if (deepest) {
            for (int i = 0; i < 3; ++i) st_.pos[i] += static_cast<double>(deepest->normal[i] * dmax);
            box_pose(cur);   // FUN_00159520: shape follows the corrected position before subsequent queries
        }

        // SLPM_660.22 FUN_00142C60 is a 3-lane dot product (vmul.xyz + vaddy.x + vaddz.x); rb+0x2C (w) never enters
        // speed_rb, vn, or vn2 on real PS2 / PCSX2.
        const float speed_rb = std::sqrt(dot3(st_.vel, st_.vel));   // rb+0xA0 (3-lane length)
        const float mu_total = 0.75f + 0.5f;                 // material friction +0x10 (0.75) + flag 0x1000000 term (0.5)
        const float pow_c = std::pow(0.85f, speed_rb);       // FUN_00122E68(0.85, rigid body +0xA0)
        const float dtw = 1.0f / 60.0f;
        for (const auto& c : cts) {
            const float* n = c.normal;
            // FIT / discrepancy vs FUN_00194D00: FUN_00194D00 writes c.point[1] = 0.5f * (box.c.y + min(v0.y, v1.y) - 1.0f),
            // which sits ~0.5 m below the CoG, whereas oracle wall impulses match P.y == st_.pos[1] (r.y = 0). Using c.point[1]
            // adds roll-inertia coupling to eff_mass() and regresses step 5252-5500 from 1 bad frame (max 0.016 m/s) to 29 bad
            // frames (max 1.174 m/s at V5252). Keep st_.pos[1] until the exact Y-projection in FUN_001574B0 / FUN_0016DE60 is
            // confirmed.
            const float P[3] = {c.point[0], static_cast<float>(st_.pos[1]), c.point[2]};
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
            const float vn = vn3;                                // 3-lane dot (FUN_00142C60)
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
                float mom[3];
                cross3(r, ang, mom);
                // FUN_0016E8A0 accumulates r x J, FUN_0016EC70(1.0): L += T, omega = IinvWorld * L, |omega| clamp.
                for (int i = 0; i < 3; ++i) st_.ang_mom[i] += mom[i];
                mul_world_inv_inertia(st_.rot, spec_.body_inv_inertia, st_.ang_mom, st_.omega);
                const float wn = std::sqrt(dot3(st_.omega, st_.omega));
                if (wn > 4.0f) {
                    const float sc = 4.0f / wn;
                    for (int i = 0; i < 3; ++i) { st_.omega[i] *= sc; st_.ang_mom[i] *= sc; }
                }
            };
            apply(F, Jn, Tv);
            st_.wall_j += Jn;
            // Separation boost (FUN_0016E000): 3-lane vn after the impulse within [0, vlim] gets k * vlim more, applied with
            // its full lever arm (FUN_0016E900). vlim = sqrt(2) * |a.n| * dt with a = -9.8 * n -> a.n = -9.8 (3-lane dot).
            if (deepest) {
                float v2[3];
                rel_vel(v2);
                const float vn2 = dot3(v2, n);
                const float vlim = std::sqrt(2.0f * (9.8f * dtw) * (9.8f * dtw));
                if (!(vn2 < 0.0f || vlim < vn2)) {
                    const float jx = vlim * k;
                    const float ex[3] = {n[0] * jx, n[1] * jx, n[2] * jx};
                    apply(ex, jx, ex);
                }
            }
        }
        return true;
    };

    resolve_contacts();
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
    const bool shift_cut = st_.clutch != 1.0f && st_.handbrake == 0.0f && st_.old_gear != 0 && st_.old_gear < st_.gear;
    if (shift_cut) {
        thr_eff = 0.0f;
    }
    const float thr_boost = shift_cut ? 0.0f : st_.throttle;

    // (the former low-rpm FIT is the same oracle rounding of the table index, see eval_torque_curve)
    const float t_full = eval_torque_curve(spec_, rpm_frac) * spec_.peak_torque * st_.boost_fac * spec_.torque_scale;
    const float t_eng =
        t_full * thr_eff -
        (t_full * spec_.engine_brake_scale * (1.0f - thr_eff) * (rpm_frac - spec_.idle_frac)) /
            std::max(spec_.redline_frac - spec_.idle_frac, 1e-4f);

    if (spec_.turbo) {
        // Boost follows the pad throttle, not the rev-cut/shift-cut throttle (oracle: bar stays 1.80 through the limiter cut).
        float b_thr = thr_boost;
        if (st_.gear > 1 && st_.shift_timer != 0.0f) b_thr = 0.0f;
        const float b_base = spec_.boost_time_inv * (rpm_frac / spec_.idle_frac);
        if (b_thr == 0.0f) {
            st_.boost_bar = clampf(b_base * thr_boost, 0.6f, spec_.boost_max);
        } else {
            st_.boost_bar = clampf(b_base * thr_boost, 1.0f, spec_.boost_max);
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
void CarPhysics::pad_filter(const CarInput& in, bool force_brake) {
    st_.thr_hist[st_.thr_idx] = in.throttle;
    st_.thr_idx = (st_.thr_idx + 1) % 15;
    float thr_sum = 0.0f;
    for (float v : st_.thr_hist) thr_sum += v;
    st_.throttle = static_cast<float>(cvt_w((thr_sum / 15.0f) * 255.0f)) / 255.0f;

    st_.brk_hist[st_.brk_idx] = in.brake;
    st_.brk_idx = (st_.brk_idx + 1) % 4;
    float brk_sum = 0.0f;
    for (float v : st_.brk_hist) brk_sum += v;
    st_.brake = static_cast<float>(cvt_w((brk_sum / 4.0f) * 255.0f)) / 255.0f;
    st_.handbrake = static_cast<float>(cvt_w(in.handbrake * 255.0f)) / 255.0f;
    if (force_brake || (st_.throttle <= 0.0f && st_.speed_ms * 3.6f < 3.0f)) st_.brake = 1.0f;
}

// Engine only, gear N, before the control release: the throttle revs the engine against the rev limiter while the
// brake byte is held (oracle wall1 trace V4320..4487).
void CarPhysics::pre_go_engine(const CarInput& in) {
    const float t_eng = engine_torque();
    const float i_e = spec_.engine_inertia + spec_.flywheel_inertia;
    const float min_w = spec_.idle_frac * spec_.max_rpm * kRpmToRad;
    const float max_w = spec_.redline_frac * spec_.max_rpm * kRpmToRad;
    for (int sub = 0; sub < 10; ++sub) {
        st_.omega_e += (t_eng / i_e) * kSubDt;
        st_.omega_e = clampf(st_.omega_e, min_w, max_w);
    }
    st_.rpm = st_.omega_e * kRadToRpm;
    pad_filter(in, true);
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
