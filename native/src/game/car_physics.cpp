#include "game/car_physics.h"
#include "game/ps2_ee.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "formats/car_db.h"
#include "formats/model_pkg.h"
#include "formats/toc.h"
#include "game/car_tuning.h"
#include "platform/log.h"

namespace game {
namespace {

using ee::F;
using ee::M3;
using ee::V3;

constexpr float kDt = 1.0f / 60.0f;
constexpr int kSubsteps = 10;
constexpr float kSubDt = kDt / static_cast<float>(kSubsteps);  // 1/600 s
constexpr float kRpmToRad = 0.10471976f;                       // 2*pi/60
constexpr float kRadToRpm = 9.549296f;                         // 60/(2*pi)
constexpr float kPi = 3.14159265f;
constexpr float kTwoPi = 6.28318530f;

}  // namespace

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

namespace {

float dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

void cross3(const float a[3], const float b[3], float out[3]) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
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

// Normalised engine torque curve evaluator (FUN_00167B20).
F eval_torque_curve(const CarSpec& s, F rpm_frac) {
    if (!(rpm_frac < F(1.0f))) return 0.0f;
    const F f = ee::fmax(rpm_frac, s.idle_frac) * F(32.0f);
    // FUN_00167B20 converts f with cvt.w.s: truncated on the PS2, rounded in the oracle (then the fraction runs -0.5..0.5;
    // measured on 637 oracle frames). See ps2_fpu.h.
    const int i = cvt_w(f.v) - 1;
    if (i >= 32) return s.torque_curve[32];
    if (i < 0) return s.torque_curve[0];
    const F fr = ee::fmax(f - F(1.0f), 0.0f) - F(static_cast<float>(i));
    return fr * F(s.torque_curve[i + 1]) + (F(1.0f) - fr) * F(s.torque_curve[i]);
}

// Chassis values the game derives from the car DB record when it builds the spec: FUN_00172D40 (copy), FUN_00174ED0 (alignment
// settings), FUN_00165140 (units), FUN_001645E0 (wheels) and FUN_001646D0 (masses, springs, dampers, inertia), in the order of
// operations of the game. The last bits matter: the differentials decide on rounding residues (see step()).
// `rec` holds the parts and the other settings already (car_tuning.h); `ride` = height of the axles against the stock car.
void derive_chassis(const uint8_t* rec, const CarTune& tune, const float ride[2], CarSpec& s) {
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
        float x, z, radius, wheel_mass, mass, inv_mass, k, c_comp, c_reb, min_z, antiroll, arm, preload;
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
        const F toe_deg = F(db(a ? 0xA4 : 0x64)) + ee::asin(F(static_cast<float>(toe_set)) / F(2.0f) / (F(ax[a].radius) * F(2.0f) * F(1000.0f))) * F(180.0f) / F(3.14159274f);
        const float toe = ee_mul(toe_deg.v, kDeg);
        const float camber = ee_mul(ee_add(db(a ? 0xA0 : 0x60), ee_mul(0.25f, static_cast<float>(camber_set))), kDeg);
        const float inertia = ee_mul(2.0f, ee_mul(0.5f, ee_mul(ax[a].radius, ee_mul(ax[a].wheel_mass, ax[a].radius))));
        const float sn = ee::sin(camber).v;
        float* hub = a ? s.hub_r : s.hub_f;
        hub[0] = ax[a].x;
        hub[1] = ee_sub(0.0f, ee_add(ax[a].radius, ee_mul(ee_mul(0.5f, width), sn)));
        if (ride[a] != 0.0f) hub[1] = ee_add(ride[a], hub[1]);
        hub[2] = ee_sub(ax[a].z, ee_mul(ax[a].radius, sn));
        (a ? s.wheel_radius_r : s.wheel_radius_f) = ax[a].radius;
        (a ? s.wheel_inertia_r : s.wheel_inertia_f) = inertia;
        s.tyre_wear_rate[a] = db(tyre + 0x38);
        s.tyre_wear_loss[a] = db(tyre + 0x3C);
        (a ? s.tyre_grip_r : s.tyre_grip_f) = db(tyre + 0x40);
        s.tyre_load[a] = ee_mul(db(tyre + 0x4C), db(tyre + 0x48));
        (a ? s.toe_r : s.toe_f) = toe;
        (a ? s.camber_r_rad : s.camber_f_rad) = -camber;
    }

    s.total_mass = ee_add(s.mass, ee_mul(2.0f, ee_add(ax[0].wheel_mass, ax[1].wheel_mass)));
    float inertia[3];
    for (int i = 0; i < 3; ++i) {
        inertia[i] = ee_mul(0.8f, ee_mul(db(0x10 + 4 * i), s.total_mass));
        s.body_inertia[i] = inertia[i];
        s.body_inv_inertia[i] = 1.0f / inertia[i];
    }
    // Centre of mass (spec+0x60, FUN_001646D0): mean of the four hub points + the offset of the record.
    const auto centre = [&](int i, float offset) {
        F sum = 0.0f;
        for (float v : {s.hub_f[i], s.hub_f[i], s.hub_r[i], s.hub_r[i]}) sum = ee::vu_add(sum.v, v);
        return ee::vu_add(ee::vu_mul(sum.v, 0.25f), offset);
    };
    s.com_x = centre(0, db(0x30));
    s.com_y = centre(1, tune.rival ? ee_mul(db(0x34), 0.8f) : db(0x34));
    // Lever of each axle on the centre of mass; the static load is shared by the levers.
    ax[0].arm = ee_sub(ax[0].x, s.com_x);
    ax[1].arm = ee_sub(ax[1].x, s.com_x);
    const float base = ee_sub(ax[0].x, ax[1].x);
    for (int a = 0; a < 2; ++a)
        ax[a].preload = ee_mul(0.5f, ee_mul(kG, ee_mul(ee::fabs(F(ax[1 - a].arm) / F(base)).v, s.total_mass)));

    for (int a = 0; a < 2; ++a) {
        Axle& x = ax[a];
        const size_t sp = a ? 0xF4 : 0xE0;
        // FUN_0016E650: 1 / (1/m + ((I^-1 (r x up)) x r) . up), with the mass without the wheels.
        const V3 lever = {ee::vu_add(x.x, -s.com_x), 0.0f, x.z}, c = ee::cross(lever, {0.0f, 1.0f, 0.0f});
        const float rot = ee::cross({c.x * F(s.body_inv_inertia[0]), 0.0f, c.z * F(s.body_inv_inertia[2])}, lever).y.v;
        x.mass = 1.0f / ee::vu_add(1.0f / s.mass, rot);
        x.inv_mass = 1.0f / x.mass;
        x.k = ee_mul(kG, ee_mul(1000.0f, db(sp)));
        const float crit = chop(std::sqrt(static_cast<double>(ee_mul(ee_mul(4.0f, x.mass), x.k))));   // critical damping
        x.c_comp = ee_mul(db(sp + 4), crit);
        x.c_reb = ee_mul(db(sp + 8), crit);
        x.antiroll = ee_mul(kG, ee_mul(1000.0f, db(sp + 0x10)));
        x.min_z = std::min(0.0f, std::max(-x.preload / x.k, db(a ? 0xDC : 0x9C)));
    }

    s.susp_preload_f = ax[0].preload;    s.susp_preload_r = ax[1].preload;
    s.susp_mass_f = ax[0].mass;          s.susp_mass_r = ax[1].mass;
    s.susp_inv_mass_f = ax[0].inv_mass;  s.susp_inv_mass_r = ax[1].inv_mass;
    s.susp_k_f = ax[0].k;                s.susp_k_r = ax[1].k;
    s.susp_c_comp_f = ax[0].c_comp;      s.susp_c_comp_r = ax[1].c_comp;
    s.susp_c_reb_f = ax[0].c_reb;        s.susp_c_reb_r = ax[1].c_reb;
    s.susp_bump_f = db(0x98);            s.susp_bump_r = db(0xD8);
    s.susp_min_f = ax[0].min_z;          s.susp_min_r = ax[1].min_z;
    s.antiroll_f = ax[0].antiroll;       s.antiroll_r = ax[1].antiroll;
}

// Grip of each surface kind (spec+0x950 + 0x18 * kind, +0x0C; FUN_00170D80), from the tables of the executable:
// (0.8 + 0.04 * grade) * factor * weather. The grade depends on the weather, the tyre compound (car record +0x29 front, +0x2D rear) and its
// level (+0x2A, +0x2E, 0..5); the loose kinds 1 and 8 have their own grade table. Only a rival car (record+0xC4 = 2: full level, 3: its own
// level) gets the compound for the weather at the start (FUN_002C3A50, FUN_00327370); the others keep the tyres they have.
bool load_surface_mu(const IFileSource& game, int course, int weather, const uint8_t* record, bool rival, bool keep_tyres, CarSpec& s, std::string& err) {
    static constexpr uint32_t kTyres[6] = {1, 2, 3, 0, 2, 3};
    const uint32_t w = static_cast<uint32_t>(std::clamp(weather, 0, 5));
    const int type = record ? record[0xC4] : 2;
    for (int a = 0; a < 2; ++a) {
        const int steps = type == 2 ? 5 : record[0x2A + 4 * a];
        const F level = F(static_cast<float>(steps)) / F(5.0f);
        uint32_t compound = record ? std::min<uint32_t>(record[0x29 + 4 * a], 3u) : 0;
        if (!keep_tyres && (type == 2 || type == 3) && steps != 0) compound = course == 11 ? 0 : kTyres[w];
        uint8_t road[8], loose[8], factor[36], wet[4];
        if (!cardb::elf_read(game, 0x3966F0 + 32 * w + 8 * compound, road, sizeof road, err) ||
            !cardb::elf_read(game, 0x3967B0 + 8 * compound, loose, sizeof loose, err) ||
            !cardb::elf_read(game, 0x3967D0 + 36 * compound, factor, sizeof factor, err) ||
            !cardb::elf_read(game, 0x3966D0 + 4 * w, wet, sizeof wet, err))
            return false;
        const auto grade = [&](const uint8_t* t) {
            const F lo = lef(t), hi = lef(t + 4);
            return (level * (hi - lo) + lo) * F(0.04f) + F(0.8f);
        };
        const F mu_road = grade(road), mu_loose = grade(loose);
        for (int k = 0; k < 9; ++k)
            if (rival) {   // the grade and factor of kind 0 for all of them
                const F mu = mu_road * F(lef(factor));
                s.surface_mu[a][k] = ((k == 1 || k == 8 ? mu * F(0.95f) : mu) * F(lef(wet))).v;
            } else s.surface_mu[a][k] = (((k == 1 || k == 8) ? mu_loose : mu_road) * F(lef(factor + 4 * k)) * F(lef(wet))).v;
    }
    return true;
}

// Collision box (FUN_0017AD80, FUN_0017CC60): the bounds of all vertices of the car's body model after they were lowered by the
// mean height of its four hub nodes. Every car of a race is loaded with the detail levels 1 to 4 (load mask 0x1E), so level 1 counts.
bool load_box(const IFileSource& game, const BuildToc& toc, uint32_t car_id, bool wide, CarSpec& s, std::string& err) {
    uint16_t model = 0;
    if (!cardb::model_id_of_car(game, car_id, wide ? 1 : 0, model, err)) return false;
    const cardb::CarTocIds ids = cardb::toc_ids_of_model(model);
    std::vector<uint8_t> raw;
    modelpkg::Package body, shared;
    if (!toc.read_entry(game, ids.lod[1], raw, err) || !modelpkg::parse_package(raw, body, err)) return false;
    if (!toc.read_entry(game, ids.shared, raw, err) || !modelpkg::parse_package(raw, shared, err)) return false;
    if (body.model.meshes.empty() || !body.model.meshes[0].has_geometry) {
        err = "car_physics: unexpected car model";
        return false;
    }
    // The hubs are the nodes 2 to 5 by number: some cars have no node 1, so the place in the list is not the number.
    F sum = 0.0f;
    for (uint32_t i = 2; i <= 5; ++i) {
        const auto hub = std::find_if(shared.model.meshes.begin(), shared.model.meshes.end(), [i](const modelpkg::Mesh& m) { return m.index == i; });
        if (hub == shared.model.meshes.end()) {
            err = "car_physics: car model without hubs";
            return false;
        }
        sum += F(lef(raw.data() + hub->offset + 0x24));
    }
    const F shift = -(sum / F(4.0f));
    bool first = true;
    for (const modelpkg::SubPart& sub : body.model.meshes[0].subs)
        for (const modelpkg::Batch& batch : sub.batches)
            for (const modelpkg::Vertex& vert : batch.verts) {
                // Bit 0 of the height is the strip flag: it takes no part in the sum and stays as it was.
                const uint32_t flag = vert.pos_y_bits & 1;
                const F low = F(ee::from_bits(vert.pos_y_bits & ~1u)) + shift;
                const float p[3] = {vert.pos[0], ee::from_bits((ee::bits(low.v) & ~1u) | flag), vert.pos[2]};
                for (int i = 0; i < 3; ++i) {
                    s.box_min[i] = first ? p[i] : std::min(s.box_min[i], p[i]);
                    s.box_max[i] = first ? p[i] : std::max(s.box_max[i], p[i]);
                }
                first = false;
            }
    if (first) {
        err = "car_physics: car model without vertices";
        return false;
    }
    return true;
}

}  // namespace

int engine_wear_percent(const uint8_t* record) {
    const F wear = std::min(100.0f, lef(record + 0xC8));
    const F part = ((F(lef(record + 0xCC)) / F(10.0f)) * F(0.001f) + wear) / F(100.0f);
    return static_cast<int>((F(std::clamp(part.v, 0.0f, 1.0f)) * F(30.0f)).v);
}

bool CarPhysics::load_spec(const IFileSource& game, uint32_t car_id, const CarTune& tune, int course, int weather, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    std::vector<uint8_t> db;
    if (!toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    const size_t base = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (base + cardb::kCarDbRecBytes > db.size()) {
        err = "car_physics: car id " + std::to_string(car_id) + " out of range in car DB";
        return false;
    }
    TunedCar tuned;
    if (!tune_car(game, db.data() + base, tune.record, tuned, err)) return false;
    const uint8_t* rec = tuned.rec.data();

    spec_ = CarSpec{};
    spec_.car_id = car_id;
    if (!load_box(game, toc, car_id, tune.record && tune.record[0x38] != 0, spec_, err)) return false;
    spec_.mass = lef(rec + 0x214);
    spec_.wheelbase = lef(rec + 0x218);
    spec_.drive_layout = le32(rec + 0x164);
    spec_.front_share = lef(rec + 0x16C);
    if (spec_.drive_layout > 1 && tune.split_set != 0) spec_.front_share = (F(1.0f) - F(static_cast<float>(tune.split_rear)) / F(20.0f)).v;
    spec_.gear_count = std::min<uint32_t>(le32(rec + 0x170), 8u);

    for (int i = 0; i < 9; ++i) spec_.gear_ratios[i] = std::fabs(lef(rec + 0x180 + i * 4));
    for (int i = 0; i < 9; ++i) spec_.gear_eff[i] = lef(rec + 0x1C8 + i * 4);
    spec_.final_drive = lef(rec + 0x174);

    spec_.max_rpm = lef(rec + 0x31C);
    spec_.redline_rpm = lef(rec + 0x324);
    spec_.idle_rpm = lef(rec + 0x258);
    if (spec_.max_rpm > 1.0f) {
        spec_.idle_frac = spec_.idle_rpm / spec_.max_rpm;
        spec_.redline_frac = clampf(spec_.redline_rpm / spec_.max_rpm, 0.0f, 1.0f);
    }

    if (tune.record) {   // assists of the car settings (FUN_00170B60, FUN_00168D60)
        const int tcs = static_cast<int8_t>(tune.record[0x56]);
        spec_.tcs_enabled = tcs != 0;
        spec_.tcs_slip = std::clamp((F(1.0f) - (F(static_cast<float>(tcs)) * F(0.1f)) * F(0.9f)).v, 0.0f, 1.0f);
        spec_.abs_enabled = tune.record[0x57] != 0;
    }

    spec_.peak_torque = lef(rec + 0x328);
    if (tune.record) {
        const int percent = engine_wear_percent(tune.record);   // applied by FUN_00172D40
        spec_.peak_torque = (F(spec_.peak_torque) * (F(100.0f - static_cast<float>(percent)) / F(100.0f))).v;
    }
    float curve_sum = 0.0f;
    for (int i = 0; i < 32; ++i) {
        spec_.torque_curve[i] = lef(rec + 0x32C + i * 4);
        curve_sum = ee_add(curve_sum, spec_.torque_curve[i]);
    }
    spec_.torque_curve[32] = lef(rec + 0x32C + 32 * 4);
    spec_.torque_scale = lef(rec + 0x3B0);
    spec_.engine_brake_scale = lef(rec + 0x3B4);
    spec_.engine_inertia = ee_mul(ee_mul(curve_sum, spec_.peak_torque), 2.0e-5f);   // FUN_00165140
    spec_.flywheel_inertia = lef(rec + 0x3B8);

    spec_.turbo = le32(rec + 0x3BC) != 0;
    spec_.speed_dial = rec[0x3D8];
    spec_.tach_type = rec[0x3D9];
    spec_.drive_icon = drive_icon(car_id, rec);
    spec_.turbo_alt = le32(rec + 0x3D0) != 0;
    const float boost_t = lef(rec + 0x3C0);
    spec_.boost_time_inv = boost_t > 0.0f ? 1.0f / boost_t : 5.0f;
    spec_.boost_max = lef(rec + 0x3C4);
    spec_.boost_drop = lef(rec + 0x3CC);

    for (int i = 0; i < 9; ++i) spec_.shift_times[i] = lef(rec + 0x1EC + i * 4);
    spec_.rev_ramp = 1.0f / lef(rec + 0x22C);
    spec_.flame_level = le32(rec + 0x2E0) == 2 ? 5 : tune.flame_part;
    spec_.drag_scale = lef(rec + 0x23C);
    spec_.downforce_f = ee_mul(lef(rec + 0x230), 0.00092774292f);
    spec_.downforce_r = ee_mul(lef(rec + 0x234), 0.00092774292f);
    const float bf = lef(rec + 0x10C);
    const float br = lef(rec + 0x11C);
    const float af = lef(rec + 0x110);
    const float ar = lef(rec + 0x120);
    const float bb = lef(rec + 0x140);
    spec_.handbrake_str = std::max(0.0f, lef(rec + 0x138));
    if (lef(rec + 0x128) > 20.0f) {
        spec_.disc_max = lef(rec + 0x128);
        spec_.disc_fade = lef(rec + (tune.rival ? 0x128 : 0x12C));
    }
    if (bf > 0.0f) spec_.brake_str_f = bf;
    if (br > 0.0f) spec_.brake_str_r = br;
    if (af > 0.0f && af < 1.0f) spec_.abs_f = af;
    if (ar > 0.0f && ar < 1.0f) spec_.abs_r = ar;
    if (bb > 0.0f && bb < 1.0f) spec_.brake_bias = bb;

    for (int i = 0; i < 3; ++i) {
        spec_.lsd_f[i] = lef(rec + 0x88 + 4 * i);
        spec_.lsd_r[i] = lef(rec + 0xC8 + 4 * i);
    }

    const float ride[2] = {tuned.ride_f, tuned.ride_r};
    derive_chassis(rec, tune, ride, spec_);
    if (!load_surface_mu(game, course, weather, tune.record, tune.rival, tune.keep_tyres, spec_, err)) return false;
    if (spec_.drive_layout == 2) {   // spec+0xBC, from the table of the split type (DB+0x168, FUN_00172D40)
        uint8_t ptr[4], gain[4];
        if (!cardb::elf_read(game, 0x396AA0 + 4 * le32(rec + 0x168), ptr, sizeof ptr, err) || !cardb::elf_read(game, le32(ptr) + 8, gain, sizeof gain, err))
            return false;
        spec_.split_gain = lef(gain);
    }

    // Automatic upshift thresholds (FUN_00168970): driven wheel speed (rad/s) above which gear g shifts up.
    {
        const F r = spec_.drive_layout == 0 ? spec_.wheel_radius_f : spec_.wheel_radius_r;
        spec_.auto_up[0] = 0.0f;
        if (r > F(0.0f) && spec_.max_rpm > 1.0f) {
            spec_.auto_up[spec_.gear_count] = (F(103.0f) / r).v;
            for (uint32_t g = 1; g < spec_.gear_count; ++g) {
                const F k0 = F(spec_.gear_ratios[g]) * F(spec_.final_drive);
                const F k1 = F(spec_.gear_ratios[g + 1]) * F(spec_.final_drive);
                const F lim = F(0.95f) * F(spec_.redline_frac);
                for (F v = 0.0f; v < F(103.0f); v = v + F(0.02777778f)) {
                    const F w = v / r;
                    const F rpm_frac = ((w * F(kRadToRpm)) / F(spec_.max_rpm)) * k0;
                    if (rpm_frac > lim) {
                        spec_.auto_up[g] = w.v;
                        break;
                    }
                    const F lhs = F(spec_.gear_eff[g]) * k0 * eval_torque_curve(spec_, rpm_frac);
                    const F f1 = ((w * F(kRadToRpm)) / F(spec_.max_rpm)) * k1;
                    const F rhs = (F(spec_.gear_eff[g + 1]) * k1 * eval_torque_curve(spec_, f1)) * F(0.9f);
                    if (lhs < rhs) {
                        spec_.auto_up[g] = w.v;
                        break;
                    }
                }
            }
        }
    }

    log_info("car_physics: loaded car %u (mass=%.0f/%.0f, layout=%u, gears=%u, max_rpm=%.0f, peak_tq=%.1f)",
             car_id, spec_.mass, spec_.total_mass, spec_.drive_layout, spec_.gear_count, spec_.max_rpm,
             spec_.peak_torque);
    return true;
}

// Placement on the start slot (FUN_0016FE30): 0.3 m above the road, along the course line, then 60 steps without input in which the car
// settles on its suspension and the engine starts from 0 rpm (FUN_0013EC20).
void CarPhysics::reset(const float slot[3], const float ahead[3], const float behind[3], const float right[3], const float left[3], const float* shift) {
    st_ = CarPhysicsState{};
    const V3 p0 = ee::load3(slot);
    const V3 along = ee::sub(ee::load3(ahead), ee::load3(behind));
    const V3 above = ee::cross(ee::sub(ee::load3(right), ee::load3(left)), along);
    const V3 fwd = ee::normalize(along), up = ee::normalize(above), side = ee::normalize(ee::cross(along, above));
    const ee::Quat q = ee::quat_normalize(ee::quat_from_matrix({{fwd, up, side}}));
    const M3 rot = ee::quat_to_matrix(q);
    st_.quat[0] = q.x.v; st_.quat[1] = q.y.v; st_.quat[2] = q.z.v; st_.quat[3] = q.w.v;
    for (int i = 0; i < 3; ++i) ee::store3(st_.rot + 3 * i, rot.r[i]);
    GroundHit road;
    if (!col_ || !col_->query_ground(p0.x.v, p0.y.v, p0.z.v, road)) road.surface_y = slot[1];
    std::fill(std::begin(st_.wheel_strip), std::end(st_.wheel_strip), col_ ? col_->find_strip(p0.x.v, p0.y.v, p0.z.v, -1) : -1);
    V3 org = {p0.x, F(0.300000012f) + F(road.surface_y), p0.z};
    if (shift) org = ee::add(org, ee::load3(shift));
    const V3 pos = ee::add(org, ee::mul(rot, {spec_.com_x, spec_.com_y, 0.0f}));   // FUN_0016F2C0
    ee::store3(st_.origin, org);
    st_.placed = true;
    st_.pos[0] = pos.x.v; st_.pos[1] = pos.y.v; st_.pos[2] = pos.z.v;
    st_.gear = 0;
    st_.old_gear = 0;
    st_.clutch = 0.0f;   // clutch 0 before GO (+0.05 per frame from the control release)
    st_.tyre_grip[0] = spec_.tyre_grip_f;
    st_.tyre_grip[1] = spec_.tyre_grip_r;
    for (int i = 0; i < 60; ++i) {
        st_.brake = 0.0f;
        step(CarInput{}, false);
    }
    st_.brake = 0.0f;
    std::memcpy(st_.cam_q, st_.quat, sizeof st_.cam_q);
}

void CarPhysics::step(const CarInput& raw_in, bool control_active, bool world_done) {
    // Before GO the car stands in N with the brake held: the throttle revs the engine and the steering works, the gearbox does not.
    CarInput in = raw_in;
    if (control_active) st_.started = true;
    else in.cross_up = in.square_down = false;

    // A computer driver writes its input just before the car step of the same frame (FUN_001BB250, SEEN pr8: the input of a frame follows
    // from the state one frame before); the pad works one frame later.
    if (in.from_driver) {
        pad_filter(in, false);   // before GO only the car of the pad stands on the brake
        st_.steer_pad = in.steer;
    }

    // World step (FUN_00158960: shape update, FUN_00157340 sweep query, FUN_001574B0 response). The game runs it on the pose the previous
    // car step left, so a frame that reaches a wall is drawn (and shown by the speedometer) before the impulse changes it.
    const float inv_mass = 1.0f / spec_.total_mass;
    if (!world_done) {
        world_begin();
        world_walls();
        world_end();
    }

    // 1. Frame start (FUN_0016CF00): hub points (FUN_0016CB70) and ground query / road frame (FUN_0016C750), before the suspension, the gearbox
    // and the steering. From here to the integration the arithmetic follows the EE FPU / VU0 bit for bit and keeps the game's order of
    // operations (ps2_ee.h). The game's side axis is Bg = A x N; the angles and side forces below use the game's signs, the members of
    // st_ (steering, slip, lateral forces, roll) have the opposite sign.
    const float prev_vel_fwd = dot3(st_.vel, st_.rot + 0);
    const double pos_start[3] = {st_.pos[0], st_.pos[1], st_.pos[2]};
    const F dt = kDt, sdt = kSubDt;
    const M3 rot = ee::load9(st_.rot);
    const V3 pos = {static_cast<float>(st_.pos[0]), static_cast<float>(st_.pos[1]), static_cast<float>(st_.pos[2])};
    V3 vel = ee::load3(st_.vel);
    V3 omega = ee::load3(st_.omega);
    const V3 org = body_origin();
    st_.placed = false;
    const auto point_velocity = [&](const V3& p) { return ee::add(vel, ee::cross(omega, ee::sub(p, pos))); };   // FUN_0016F000

    const float kHubLocal[4][3] = {   // spec+0x380+0x60*w (x fwd, y up, z right); wheel 0 is on the right
        {spec_.hub_f[0], spec_.hub_f[1], -spec_.hub_f[2]},
        {spec_.hub_f[0], spec_.hub_f[1], spec_.hub_f[2]},
        {spec_.hub_r[0], spec_.hub_r[1], -spec_.hub_r[2]},
        {spec_.hub_r[0], spec_.hub_r[1], spec_.hub_r[2]},
    };
    V3 hub1f[4], hub200[4], contact_pos[4];
    GroundHit ghit[4];
    F h210[4];
    V3 N{};
    for (int w = 0; w < 4; ++w) {
        const V3 loc = ee::load3(kHubLocal[w]);
        hub1f[w] = ee::mul_point(rot, org, loc);
        hub200[w] = ee::mul_point(rot, org, {loc.x, loc.y + F(st_.susp_z[w]), loc.z});
        if (col_ && col_->loaded()) col_->query_ground(hub200[w].x.v, hub200[w].y.v, hub200[w].z.v, st_.wheel_strip[w], ghit[w]);
        st_.wheel_kind[w] = ghit[w].kind;
        N = ee::add(N, ee::load3(ghit[w].normal));
        const uint8_t kind = ghit[w].kind;
        const F surf0 = (kind == 4) ? -0.005f : (kind == 8 ? 0.05f : 0.0f);   // surface table +0x00
        h210[w] = (hub200[w].y - F(ghit[w].surface_y)) + surf0;               // wheel+0x210
        contact_pos[w] = {hub1f[w].x, hub1f[w].y - h210[w], hub1f[w].z};      // wheel+0x250
        ee::store3(st_.wheel_contact_pos[w], contact_pos[w]);
    }
    N = ee::normalize(N);
    ee::store3(st_.road_normal, N);

    // Road frame (FUN_0016C750): A = norm(N x R), Bg = norm(A x N).
    const V3 A = ee::normalize(ee::cross(N, rot.r[2]));
    const V3 Bg = ee::normalize(ee::cross(A, N));
    F slip_g;                                 // C+0x6C
    const M3 road = {{A, N, Bg}};
    const V3 v_road = ee::mul_t(road, vel);   // C+0x190
    const F roll_g = ee::dot(ee::cross(N, rot.r[1]), A);   // C+0x68
    {
        slip_g = slip_angle(vel, A, Bg);
        st_.slip_est = -slip_g.v;
        st_.yaw_rate = ee::dot(rot.r[1], omega).v;
        st_.body_roll = -roll_g.v;
    }

    // Wheel force vectors (C+0x9E0 + 0x10 * w) and the body torque, summed in the order of the game.
    V3 Fw[4] = {}, T_tot{};

    // 2. Suspension (FUN_0016C5D0 / FUN_00167710 / FUN_00167880).
    F f_susp[4];
    bool contact[4] = {};
    {
        const F z_old[4] = {st_.susp_z[0], st_.susp_z[1], st_.susp_z[2], st_.susp_z[3]};
        for (int w = 0; w < 4; ++w) {
            const bool fr = (w < 2);
            const F m = fr ? spec_.susp_mass_f : spec_.susp_mass_r;
            const F im = fr ? spec_.susp_inv_mass_f : spec_.susp_inv_mass_r;
            const F k = fr ? spec_.susp_k_f : spec_.susp_k_r;
            const F c70 = fr ? spec_.susp_c_comp_f : spec_.susp_c_comp_r;
            const F c74 = fr ? spec_.susp_c_reb_f : spec_.susp_c_reb_r;
            const F bump = F(0.8f) * F(fr ? spec_.susp_bump_f : spec_.susp_bump_r);
            const F min_tr = fr ? spec_.susp_min_f : spec_.susp_min_r;
            const F arb = fr ? spec_.antiroll_f : spec_.antiroll_r;
            const F preload = fr ? spec_.susp_preload_f : spec_.susp_preload_r, zero = 0.0f;
            const uint8_t kind = ghit[w].kind;
            // Road texture (FUN_00166570): sinusoid of the hub x/z with the surface amplitude (table +0x08).
            const F amp = (kind == 7) ? 0.01f : (kind == 8 ? 0.02f : 0.005f);
            const F u = hub1f[w].x / F(0.341296911f), vv = hub1f[w].z / F(0.584795296f);
            const F fu = u - F(std::floor(u.v)), fv = vv - F(std::floor(vv.v));
            const F kTau = 6.28318548f;
            const F tex = -(((F(1.0f) + ee::sin(kTau * fv + kTau * fu)) / F(2.0f)) * amp);
            const F x = -h210[w] - tex;
            const F v0 = ee::dot(ee::neg(point_velocity(hub1f[w])), N);   // hub velocity along the road normal

            const F z = z_old[w];
            F pos_s = z + x;
            F load;
            const F arb_d = F(0.5f) * (z_old[w ^ 1] - z);
            const F lim = (((((F(9.8f) * m) / k) + z) * k - arb * arb_d) * dt) / c74;
            if (!(x > zero) && zero < lim && x < -lim) {   // off the ground
                pos_s = z - lim;
                load = preload + (-preload);
            } else {
                F P = v0 * m - (x > zero ? c70 : c74) * x;
                F v = v0;
                for (int i = 0; i < kSubsteps; ++i) {
                    F f = (pos_s < bump) ? (zero - k * pos_s) : ((zero - k * pos_s) - F(20.0f) * (k * (pos_s - bump)));
                    f = f - (v <= zero ? c74 : c70) * v;
                    P = P + f * sdt;
                    v = P * im;
                    pos_s = pos_s + v * sdt;
                }
                load = preload + (m * -(v - v0)) / dt;
            }
            if (pos_s < min_tr) { pos_s = min_tr; load = zero; }
            if (load <= zero) load = zero;
            st_.susp_z[w] = pos_s.v;
            f_susp[w] = load;
            contact[w] = load > zero;
            st_.wheel_load[w] = load.v;
        }
        for (int w = 0; w < 4; ++w) Fw[w] = ee::scale(N, f_susp[w]);
    }

    // FUN_0016CF00 (0x0016CF50..0x0016CF90): collision body +0x80 = -min(wheel+0x1B0) after FUN_0016C5D0 suspension.
    st_.box_b80 = -std::min(std::min(st_.susp_z[0], st_.susp_z[1]), std::min(st_.susp_z[2], st_.susp_z[3]));

    // Traction control (FUN_0016C410): while the driven wheels spin the throttle closes by 1/30 per frame, and it opens again as slowly.
    if (spec_.tcs_enabled) {
        const int w0 = spec_.front_share < 0.5f ? 2 : 0;
        const F slip = (F(st_.wheel_slip_x[w0]) + F(st_.wheel_slip_x[w0 + 1])) / F(2.0f);
        const F spin = ee::fabs(F(st_.wheel_omega[w0]) + F(st_.wheel_omega[w0 + 1]));
        if (slip <= F(spec_.tcs_slip) || spin / F(2.0f) <= F(30.0f)) st_.tcs_count = std::max(st_.tcs_count - 1, 0);
        else st_.tcs_count = std::min(st_.tcs_count + 1, 29);
        const F open = F(1.0f) - F(static_cast<float>(st_.tcs_count)) * F(0.033333335f);
        st_.throttle = (F(st_.throttle) * ee::fmin(ee::fmax(open, 0.0f), 1.0f)).v;
    }

    // 3. Gearbox & clutch.
    if (control_active) gearbox(in, v_road.x);

    // 4. Steering ramp (digital) or analog sine map (type 2, FUN_00166840), and steering geometry (FUN_0016C200),
    // using the current slip and yaw rate. The pad is the one of the previous frame (FUN_001709A0).
    const bool analog = (in.steer_type == 2);
    if (analog) steer_analog(st_.steer_pad);
    else steer_ramp(st_.steer_pad);
    steer_geometry(analog);
    const F steer_g = -st_.steer_angle;   // C+0x140

    // 5. Wheel frames (FUN_0016BD20, after the suspension update): toe = static + lateral-force compliance + 0.1 * roll steer
    // from the wheel travel z (atan2(z, hub lateral offset)); camber (wheel+0x1D0) is the static value, sign by side.
    V3 fwd_w[4], lat_w[4];   // wheel+0x240 / +0x230
    F camber[4];
    {
        const F lat_f = kHubLocal[0][2], lat_r = kHubLocal[2][2];
        const F kf = 3.56189662e-06f, kr = -1.78094831e-06f;
        const F toe_f = spec_.toe_f, toe_r = spec_.toe_r;
        const auto fy = [&](int w) { return F(-st_.wheel_fy[w]); };   // wheel+0x2CC
        const F r0 = F(0.1f) * -ee::atan2(st_.susp_z[0], lat_f), r1 = F(0.1f) * ee::atan2(st_.susp_z[1], lat_f);
        const F r2 = F(-0.1f) * -ee::atan2(st_.susp_z[2], lat_r), r3 = F(-0.1f) * ee::atan2(st_.susp_z[3], lat_r);
        const F ang[4] = {steer_g + (toe_f + (r0 + kf * fy(0))), steer_g + (-toe_f + (r1 + kf * fy(1))),
                          toe_r + (r2 + kr * fy(2)), -toe_r + (r3 + kr * fy(3))};
        for (int w = 0; w < 4; ++w) {
            const F sn = ee::sin(ang[w]), cs = ee::cos(ang[w]);
            fwd_w[w] = ee::add(ee::scale(A, cs), ee::scale(Bg, -sn));
            lat_w[w] = ee::add(ee::scale(A, sn), ee::scale(Bg, cs));
        }
        camber[0] = -spec_.camber_f_rad; camber[1] = spec_.camber_f_rad;
        camber[2] = -spec_.camber_r_rad; camber[3] = spec_.camber_r_rad;
    }

    // FUN_0016BB80: the part of the load along the world up that is tangential to the ground under the wheel only turns the body
    // (FUN_0016E8A0: r x V). The anti-dive / squat terms (spec+0x71C..0x724) are 0 in the car DB records.
    for (int w = 0; w < 4; ++w) {
        if (!contact[w]) continue;
        const V3 up = ee::scale({0.0f, 1.0f, 0.0f}, f_susp[w]);
        const V3 nw = ee::load3(ghit[w].normal);
        T_tot = ee::add(T_tot, ee::cross(ee::sub(contact_pos[w], pos), ee::sub(up, ee::scale(nw, ee::dot(nw, up)))));
    }

    // 6. Per-wheel peak grip (FUN_0016B8B0, spec 4.2 & 4.3)
    const auto pac = [](F x, F b, F c, F d, F e) {   // Pacejka magic formula, in the game's order
        const F k1 = e / b;
        return d * ee::sin(c * ee::atan(b * (k1 * ee::atan(b * x) + (F(1.0f) - e) * x)));
    };
    F grip_peak[4];
    for (int w = 0; w < 4; ++w) {
        if (!contact[w]) continue;
        const F nominal = spec_.tyre_load[w / 2];
        const F align = F(1.0f) - ee::fabs((roll_g + camber[w]) / F(1.57079637f));
        const F mu = F(spec_.surface_mu[w / 2][ghit[w].kind < 9 ? ghit[w].kind : 1]) * pac((F(0.2f) * f_susp[w]) / nominal, 5.4f, 1.855f, 1.0f, -0.207f);
        const F g = ee::fmax(align * mu, 0.0f);
        grip_peak[w] = (F(st_.tyre_grip[w / 2]) * g) * nominal;
        if (st_.grip_mult != 1.0f) grip_peak[w] = F(st_.grip_mult) * grip_peak[w];
    }

    // 7. Centre diff split for 4WD (FUN_0016B5D0) and engine torque/boost (FUN_0016B3C0 / FUN_0016B070).
    F front_share = spec_.front_share;   // layout 3 always, the others in N and in reverse
    F rear_share = F(1.0f) - front_share;
    if (spec_.drive_layout == 0) front_share = 1.0f;
    else if (spec_.drive_layout == 1) front_share = 0.0f;
    else if (spec_.drive_layout == 2 && st_.gear > 0) {
        // The more the axles differ in speed, the more goes to the front. The term with the acceleration (C+0x60) is always 0 in the game.
        const F diff = ee::fabs((F(st_.wheel_omega[2]) + F(st_.wheel_omega[3])) - (F(st_.wheel_omega[0]) + F(st_.wheel_omega[1])));
        const F move = (F(spec_.split_gain) * diff) * F(0.5f);
        front_share = ee::fmin(front_share + move, 0.5f);
        rear_share = ee::fmax(rear_share - move, 0.5f);
    } else if (spec_.drive_layout >= 4 && st_.gear > 0) {
        const F wf = ee::fabs(F(0.5f) * ee::fabs(F(st_.wheel_omega[0]) + F(st_.wheel_omega[1])));
        const F wr = ee::fabs(F(0.5f) * ee::fabs(F(st_.wheel_omega[2]) + F(st_.wheel_omega[3])));
        const F sum = wf + wr;
        front_share = 0.5f;
        if (sum > F(0.0f)) front_share = ee::fmin(wr / sum, 0.5f);
    }
    if (spec_.drive_layout != 2) rear_share = F(1.0f) - front_share;
    front_share_now_ = front_share.v;
    const F t_eng = engine_torque();

    F ratio = 0.0f;   // negative in reverse (0x0016A220)
    if (spec_.gear_count == 1) {
        if (st_.gear != 0) ratio = F(st_.cvt_ratio) * F(spec_.final_drive);
        if (st_.gear < 0) ratio = -ratio;
    } else if (st_.gear > 0) ratio = F(spec_.gear_ratios[st_.gear]) * F(spec_.final_drive);
    else if (st_.gear < 0) ratio = -(F(spec_.gear_ratios[0]) * F(spec_.final_drive));
    const F k_clutch = (st_.gear != 0) ? (F(st_.clutch) * F(st_.clutch)) : F(0.0f);
    const F i_e = F(spec_.engine_inertia) + F(spec_.flywheel_inertia);
    const F i_axle_f = F(0.5f) * F(spec_.wheel_inertia_f);
    const F i_axle_r = F(0.5f) * F(spec_.wheel_inertia_r);

    // Standstill hold (FUN_0016ACB0): below 0.08 m/s without throttle the car is frozen, until a throttle or a speed of 1 m/s frees it.
    // The game also frees a held car that is pushed by another one (not ported, there is no other car).
    if (!(st_.speed_ms < 1.0f) || st_.throttle != 0.0f || st_.rev_throttle != 0.0f) st_.held = false;
    if (((st_.throttle == 0.0f && st_.rev_throttle == 0.0f) || st_.gear == 0) && (contact[0] || contact[1] || contact[2] || contact[3]) && ee::fabs(st_.speed_ms) < F(0.08f))
        st_.held = true;
    if (!control_active) st_.held = true;   // C+0x958: set at the placement, cleared at GO
    if (st_.held) {
        st_.old_gear = st_.gear;
        st_.gear = 0;
        for (float& w : st_.wheel_omega) w = 0.0f;
        vel = {0.0f, vel.y, 0.0f};
        omega = V3{};
        // FUN_0016F0B0 sets the momentum and derives the velocity from it, which can cost the last bit.
        const V3 mom = ee::scale(vel, spec_.total_mass);
        vel = ee::scale(mom, inv_mass);
        ee::store3(st_.vel, vel);
        ee::store3(st_.lin_mom, mom);
        ee::store3(st_.omega, omega);
        ee::store3(st_.ang_mom, V3{});
    }

    F fy_acc[4];
    for (int s = 0; s < kSubsteps; ++s) {
        // ABS modulation (FUN_00165DA0): active at >= 10 km/h while braking; releases per-wheel brake
        // whenever braking slip magnitude sqrt(sx^2 + sy^2) exceeds (1 - abs_factor) on a grounded wheel.
        F wheel_brake_eff[4] = {st_.brake, st_.brake, st_.brake, st_.brake};
        for (int w = 0; w < 4; ++w) st_.abs_active[w] = false;
        if (spec_.abs_enabled && !(F(3.5999999f) * F(st_.speed_ms) < F(10.0f)) && st_.brake > 0.0f) {
            for (int w = 0; w < 4; ++w) {
                if (!contact[w]) continue;
                const F thresh = F(1.0f) - F((w < 2) ? spec_.abs_f : spec_.abs_r);
                const F sx = st_.wheel_slip_x[w], sy = st_.wheel_slip_y[w];
                if (sx < F(0.0f) && ee::vu_sqrt(sy * sy + sx * sx) > thresh) {
                    wheel_brake_eff[w] = 0.0f;
                    st_.abs_active[w] = true;
                }
            }
        }

        // Per-wheel brake force (FUN_00165C90): static load * (brake_str * (2 * bias)) * wheel_brake_eff; the handbrake is added on the rear
        // wheels, outside the ABS factor.
        F brake_force[4], disc_part[4] = {1.0f, 1.0f, 1.0f, 1.0f};   // disc_part: share of the discs (without the handbrake)
        for (float& x : st_.brake_x) x = 0.0f;
        if (st_.brake > 0.0f || st_.handbrake > 0.0f) {
            const F pre_f = spec_.susp_preload_f, pre_r = spec_.susp_preload_r, bias = spec_.brake_bias;
            const F bf_f = pre_f * (F(spec_.brake_str_f) * (F(2.0f) * bias));
            const F bf_r = pre_r * (F(spec_.brake_str_r) * (F(2.0f) * (F(1.0f) - bias)));
            const F hand = F(st_.handbrake) * (pre_r * F(spec_.handbrake_str));
            const F fade = F(1.0f) - (F(st_.brake_heat) * F(0.8f)) / F(100.0f);   // hot brakes lose up to 80 %
            for (int w = 0; w < 4; ++w) {
                const F disc = wheel_brake_eff[w] * ((w < 2 ? bf_f : bf_r) * fade);
                brake_force[w] = (w < 2) ? disc : disc + hand;
                if (w >= 2) disc_part[w] = brake_force[w] == F(0.0f) ? F(0.0f) : disc / brake_force[w];
            }
        }

        // Tyre forces (FUN_00165650, spec 4.1): slip from the frozen rigid-body velocity at the hub point +0x200.
        F fx[4], fy[4];
        const F frac = sdt / dt;
        for (int w = 0; w < 4; ++w) {
            const F radius = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const F v_per = F(st_.wheel_omega[w]) * radius;
            const V3 vp = point_velocity(hub200[w]);
            const F vx = ee::dot(vp, fwd_w[w]), vlat = ee::dot(vp, lat_w[w]);
            const F l_roll = ee::length({v_per, 0.0f, 0.0f}), l_hub = ee::length({vx, 0.0f, vlat});
            const V3 dv = ee::sub({vx, 0.0f, vlat}, {v_per, 0.0f, 0.0f});
            const F slip_speed = ee::length(dv);
            F sr, sl;
            if (slip_speed != F(0.0f)) {
                const F low = F(0.000600000028f) / sdt;
                const F dv_tot = ee::fmax(low, slip_speed);
                const F den = ee::fmax(low, l_roll < l_hub ? l_hub : l_roll);
                sr = ee::fmin(ee::fmax((v_per - vx) / den, -1.0f), 1.0f);
                sl = ee::fmin(ee::fmax((F(0.0f) - vlat) / den, -1.0f), 1.0f);
                F fx_n = pac(sr, 26.66f, 1.5f, 1.0f, 0.643f) * (ee::fabs(dv.x) / dv_tot);
                F fy_n = pac(sl, 7.11f, 1.41f, 1.0f, 0.0815f) * (ee::fabs(dv.z) / dv_tot);
                const F inv = F(1.0f) / ee::vu_sqrt(fy_n * fy_n + fx_n * fx_n);
                if (inv <= F(1.0f)) { fx_n = fx_n * inv; fy_n = fy_n * inv; }
                // Surface quadratic drag (table 0x00396EF0: 0.0002 on kind 8 grass/dirt).
                const F drag = (ghit[w].kind == 8) ? 0.0002f : 0.0f;
                fx[w] = fx_n * grip_peak[w] - (grip_peak[w] * (vx * ee::fabs(vx))) * drag;
                fy[w] = fy_n * grip_peak[w] - (grip_peak[w] * (vlat * ee::fabs(vlat))) * drag;
            }
            // Also for a wheel in the air: the ABS and the traction control of the next frame read it.
            // wheel+0x108 is negated when vx < 0, so that < 0 is always braking.
            st_.wheel_slip_x[w] = (vx < F(0.0f)) ? -sr.v : sr.v;
            st_.wheel_slip_y[w] = -sl.v;
            st_.wheel_slip_speed[w] = slip_speed.v;   // wheel+0x314 (the last substep's value is what the wear reads)
            fy_acc[w] = fy_acc[w] + fy[w] * frac;
            Fw[w] = ee::add(Fw[w], ee::scale(ee::add(ee::scale(fwd_w[w], fx[w]), ee::scale(lat_w[w], fy[w])), frac));
        }

        // Rolling resistance (FUN_0016AF40)
        for (int w = 0; w < 4; ++w) {
            if (!contact[w]) continue;
            const F radius = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const F axle_i = (w < 2) ? spec_.wheel_inertia_f : spec_.wheel_inertia_r;
            const F d = sdt * (ee::fabs((F(0.015f) * f_susp[w]) * radius) / (axle_i / F(2.0f)));
            const F wo = st_.wheel_omega[w];
            if (wo > F(0.0f)) st_.wheel_omega[w] = ee::fmax(wo - d, 0.0f).v;
            else if (wo < F(0.0f)) st_.wheel_omega[w] = ee::fmin(wo + d, 0.0f).v;
        }

        // Drivetrain & engine speed integration (FUN_0016A190): per-wheel load torque includes brake force opposing omega.
        F t_wheel[4];
        for (int w = 0; w < 4; ++w) {
            const F radius = (w < 2) ? spec_.wheel_radius_f : spec_.wheel_radius_r;
            const float wo = st_.wheel_omega[w];
            const F sgn = (wo == 0.0f) ? 0.0f : ((wo > 0.0f) ? -1.0f : 1.0f);
            t_wheel[w] = radius * (ee::fabs(brake_force[w]) * sgn - fx[w]);
        }
        const F t_load_f = t_wheel[0] + t_wheel[1];
        const F t_load_r = t_wheel[2] + t_wheel[3];
        const F k_open = F(1.0f) - k_clutch;

        F dw_e;   // engine acceleration with the clutch closed
        F dw_wf = t_load_f / i_axle_f, dw_wr = t_load_r / i_axle_r;
        const F two = 2.0f, four = 4.0f;
        const F w_mean = st_.w_mean_prev;   // C+0x8A0: mean of the two axle means left by the previous substep
        if (spec_.drive_layout >= 2) {
            const F drive = (t_load_f + t_eng * (ratio * front_share)) / i_axle_f + (t_load_r + t_eng * (ratio * rear_share)) / i_axle_r;
            const F num = ((ratio * sdt) * drive + ratio * ((two * w_mean) * two)) - four * F(st_.omega_e);
            const F den = sdt * (four + i_e * ((ratio * ratio) * (front_share / i_axle_f + rear_share / i_axle_r)));
            dw_e = num / den;
            const F t_drive = ratio * (t_eng - i_e * dw_e);
            dw_wf = k_clutch * ((t_load_f + front_share * t_drive) / i_axle_f) + k_open * dw_wf;
            dw_wr = k_clutch * ((t_load_r + rear_share * t_drive) / i_axle_r) + k_open * dw_wr;
        } else {
            // One driven axle (0x0016A500..0x0016A5B4); FUN_00169FB0 turns the other one.
            const F i_ax = (spec_.drive_layout == 0) ? i_axle_f : i_axle_r;
            const F t_load = (spec_.drive_layout == 0) ? t_load_f : t_load_r;
            F& dw = (spec_.drive_layout == 0) ? dw_wf : dw_wr;
            const F i2 = two * i_ax;
            const F slip_acc = ((ratio * (two * w_mean)) / two - F(st_.omega_e)) / sdt;
            const F a_w = (t_load + ratio * (t_eng - i_e * slip_acc)) / (i2 + i_e * (ratio * ratio));
            dw_e = slip_acc + ratio * a_w;
            dw = k_clutch * a_w + k_open * (t_load / i2);
        }
        dw_e = k_clutch * dw_e + k_open * (t_eng / i_e);
        st_.w_mean_prev = 0.0f;

        // FUN_001698D0 limited-slip differential on each driven axle. a = axle acceleration sum, I = per-wheel inertia,
        // t_wheel = r * (brake - fx).
        const auto lsd = [&](int w0, F a, F I, F r, F kthr, F kcoast, F pre) {
            const int w1 = w0 + 1;
            if (ee::fabs(a) <= F(0.01f)) {
                for (int q = 0; q < 2; ++q) {
                    if (brake_force[w0 + q] == F(0.0f)) continue;
                    st_.wheel_omega[w0 + q] = 0.0f;
                    st_.w_mean_prev = (F(st_.w_mean_prev) * F(0.25f)).v;
                }
                return;
            }
            const F t0 = t_wheel[w0], t1 = t_wheel[w1], zero = 0.0f;
            const F f0 = ee::fabs(fx[w0]), f1 = ee::fabs(fx[w1]);
            const F ai = a * I;
            const F lim = pre + ((st_.throttle > 0.0f) ? kthr : kcoast) * ee::fabs(ai);
            F x0, x1;
            if (f0 == zero && f1 == zero) {
                x0 = x1 = a / F(2.0f);
            } else {
                // 0x00169A94..0x00169ABC: when one wheel is off the ground (fx = 0), d of the other one below is zero up to the rounding
                // error, and its sign decides which wheel gets the locking torque.
                x0 = (((t0 * f0 + f1 * ai) - t1 * f1) / I) / (f0 + f1);
                x1 = a - x0;
            }
            F d0 = x0 * I - t0, d1 = x1 * I - t1;
            const F ad0 = ee::fabs(d0), ad1 = ee::fabs(d1);
            const bool b1 = !(ad0 <= ad1);
            const F diff = b1 ? ad0 - ad1 : ad1 - ad0;
            if (diff < lim) {
                x1 = ((F(st_.wheel_omega[w0]) + a * sdt) - F(st_.wheel_omega[w1])) / (F(2.0f) * sdt);
                x0 = a - x1;
            } else {
                const F h = F(0.5f) * lim;
                if (b1 == (d0 > zero)) { d0 = d0 - h; d1 = d1 + h; }
                else { d0 = d0 + h; d1 = d1 - h; }
                x0 = (d0 + t0) / I;
                x1 = (d1 + t1) / I;
            }
            // 0x00169BB8..0x00169D24: a wheel that would cross zero (or that the brake holds) stops, and the part of its
            // acceleration it did not use is taken from the other wheel (never past zero). Two passes, because the
            // second wheel can stop after the first one was checked.
            F xs[2] = {x0, x1};
            bool stopped[2] = {false, false};
            for (int pass = 0; pass < 2; ++pass) {
                for (int q = 0; q < 2; ++q) {
                    if (stopped[q]) continue;
                    const F wo = st_.wheel_omega[w0 + q];
                    F wn = wo + sdt * xs[q];
                    if (wo * wn < zero) stopped[q] = true;
                    else if (wo == zero && ee::fabs(xs[q]) < (r * ee::fabs(brake_force[w0 + q])) / I) stopped[q] = true;
                    if (!stopped[q]) continue;
                    const F excess = xs[q] - (zero - wo) / sdt;
                    const F xp = xs[1 - q];
                    const F xn = (xp * excess <= zero) ? xp + excess : xp - excess;
                    xs[1 - q] = (xn * xp <= zero) ? zero : xn;
                }
            }
            for (int q = 0; q < 2; ++q) {
                float& wo = st_.wheel_omega[w0 + q];
                const F old = wo, torque = r * ee::fabs(brake_force[w0 + q]);
                wo = stopped[q] ? 0.0f : (F(wo) + sdt * xs[q]).v;
                if (torque > zero && old != zero)
                    st_.brake_x[w0 + q] = ee::fabs((((F(wo) - old) * I) / sdt - (ee::fabs(I * xs[q]) - torque)) / r * disc_part[w0 + q]).v;
            }
            const F half = 0.5f, sum = F(st_.wheel_omega[w0]) + F(st_.wheel_omega[w1]), mean = st_.w_mean_prev;
            st_.w_mean_prev = (mean == zero ? half * sum : half * (mean + half * sum)).v;
        };
        // FUN_00169FB0: undriven axle.
        const auto roll_free = [&](int w0, F I, F r) {
            for (int w = w0; w < w0 + 2; ++w) {
                const F free = F(st_.wheel_omega[w]) + ((-fx[w] * r) / I) * sdt;
                const F d = sdt * ((ee::fabs(brake_force[w]) * r) / I);
                F wn = free;
                if (free > F(0.0f)) wn = (free <= d) ? F(0.0f) : free - d;
                else if (free < F(0.0f)) wn = (free < -d) ? free + d : F(0.0f);
                st_.wheel_omega[w] = wn.v;
                if (ee::fabs(brake_force[w]) > F(0.0f)) st_.brake_x[w] = ee::fabs((((wn - free) * I) / sdt) / r * disc_part[w]).v;
            }
        };
        if (spec_.drive_layout == 1) roll_free(0, i_axle_f, spec_.wheel_radius_f);
        else lsd(0, dw_wf, i_axle_f, spec_.wheel_radius_f, spec_.lsd_f[0], spec_.lsd_f[1], spec_.lsd_f[2]);
        if (spec_.drive_layout == 0) roll_free(2, i_axle_r, spec_.wheel_radius_r);
        else lsd(2, dw_wr, i_axle_r, spec_.wheel_radius_r, spec_.lsd_r[0], spec_.lsd_r[1], spec_.lsd_r[2]);
        turn_engine(dw_e.v);
    }
    for (int w = 0; w < 4; ++w) st_.wheel_fy[w] = -fy_acc[w].v;   // wheel+0x2CC (mean over the substeps)

    // Rigid body forces & torques (FUN_0016AA50 + FUN_0016A810 + FUN_0016E9B0, spec 4.4, 5.5), once per frame.
    {
        // FUN_0016AA50: aero drag along the road axes from the frame-start velocity, the downforce (spec+0x714 front / 0x718 rear) *
        // vA^2/2 along -N on each wheel (contact or not), and the induced drag along -v_hat, only when vA > 0.
        const F vA = v_road.x, vB = v_road.z, zero = 0.0f;
        const F vA2 = vA * vA, kd = F(spec_.drag_scale) * F(st_.drag_mult);   // spec+0x710 * C+0x96C
        F fl = F(0.6f) * (kd * (vA2 * F(spec_.drag_coeff)));
        F ft = F(0.6f) * (kd * ((vB * vB) * F(spec_.drag_lat_coeff)));
        if (vA > zero) fl = -fl;
        if (vB > zero) ft = -ft;
        V3 F_body = ee::add(ee::scale(A, fl), ee::scale(Bg, ft));
        if (vA > zero) {
            const F q = F(0.5f) * vA2;
            const V3 down = ee::scale(ee::neg(N), q);
            const V3 df = ee::scale(down, spec_.downforce_f), dr = ee::scale(down, spec_.downforce_r);
            const V3 ind = ee::scale(ee::scale(ee::neg(ee::normalize(vel)), q), 2.0f);
            F_body = ee::add(F_body, ee::scale(ind, F(spec_.downforce_f) + F(spec_.downforce_r)));
            for (int w = 0; w < 4; ++w) Fw[w] = ee::add(Fw[w], w < 2 ? df : dr);
        }
        // FUN_0016A810: when the last wheel leaves the ground and when the first one lands, the centre of mass is set again from the body
        // origin (the game has one for each case, spec+0x60 and +0x70, with the same value: only the last bit changes).
        V3 com = pos;
        const bool airborne = !(contact[0] || contact[1] || contact[2] || contact[3]);
        if (airborne != st_.airborne) com = ee::add(org, ee::mul(rot, {spec_.com_x, spec_.com_y, 0.0f}));
        st_.airborne = airborne;
        V3 F_tot{};
        for (int w = 0; w < 4; ++w) {   // FUN_0016E900
            T_tot = ee::add(T_tot, ee::cross(ee::sub(contact_pos[w], com), Fw[w]));
            F_tot = ee::add(F_tot, Fw[w]);
        }
        F_tot = ee::add(F_tot, F_body);
        if (st_.held) F_tot = ee::add(F_tot, {-F_tot.x, 0.0f, -F_tot.z});

        // Tumble protection (FUN_0016A810 wheel loop): while the car's up vector has U.y < 0.9 the body angular velocity is REPLACED by U x N:
        // FUN_0016EE40 rebuilds L = R I R^T (U x N), then the frame's accumulated torque is added on top.
        V3 L = ee::load3(st_.ang_mom);
        if (rot.r[1].y < F(0.9f)) {
            const V3 b = ee::mul_t(rot, ee::cross(rot.r[1], N));
            L = ee::mul(rot, {F(spec_.body_inertia[0]) * b.x, F(spec_.body_inertia[1]) * b.y, F(spec_.body_inertia[2]) * b.z});
        }

        // FUN_0016E9B0: L += T * dt (no angular damping), omega = IinvWorld * L with the current rotation (the quaternion is advanced
        // after omega), |omega| clamp (body+0x70 = 4) scales L too.
        const V3 inv_i = ee::load3(spec_.body_inv_inertia);
        L = ee::add(L, ee::scale(T_tot, dt));
        V3 om = ee::mul(ee::world_inv_inertia(rot, inv_i), L);
        clamp_spin(L, om);
        ee::store3(st_.ang_mom, L);
        ee::store3(st_.omega, om);
        const F wl = ee::length(om);
        if (wl > zero) {
            const V3 axis = ee::scale(om, F(1.0f) / wl);
            const F half = F(0.5f) * (wl * dt), sn = ee::sin(half);
            const ee::Quat dq = {sn * axis.x, sn * axis.y, sn * axis.z, ee::cos(half)};
            const ee::Quat q = ee::quat_normalize(ee::quat_mul(dq, {st_.quat[0], st_.quat[1], st_.quat[2], st_.quat[3]}));
            st_.quat[0] = q.x.v; st_.quat[1] = q.y.v; st_.quat[2] = q.z.v; st_.quat[3] = q.w.v;
            const M3 m = ee::quat_to_matrix(q);
            for (int i = 0; i < 3; ++i) ee::store3(st_.rot + 3 * i, m.r[i]);
        }
        F_tot = ee::add(F_tot, {0.0f, F(-9.8f) * F(spec_.total_mass), 0.0f});
        V3 p = ee::add(ee::load3(st_.lin_mom), ee::scale(F_tot, dt));
        V3 v_new = ee::scale(p, inv_mass);
        const F v_len = ee::length(v_new), v_max = 103.0f;
        if (v_len > v_max) {
            v_new = ee::scale(ee::scale(v_new, F(1.0f) / v_len), v_max);
            p = ee::scale(v_new, spec_.total_mass);
        }
        ee::store3(st_.lin_mom, p);
        ee::store3(st_.vel, v_new);
        const V3 pn = ee::add(com, ee::scale(v_new, dt));
        st_.pos[0] = pn.x.v; st_.pos[1] = pn.y.v; st_.pos[2] = pn.z.v;
    }

    for (int i = 0; i < 3; ++i) st_.vel_avg[i] = static_cast<float>((st_.pos[i] - pos_start[i]) * 60.0);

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
    st_.speed_ms = ee::length(ee::load3(st_.vel)).v;
    st_.accel_ms2 = (vel_fwd - prev_vel_fwd) / kDt;

    update_camera_filter();

    brake_discs();

    // Tyre wear (FUN_00169110) on the ground kinds of the new pose: every wheel gets the mean of the four, and the grip of the next
    // step falls with the 4th power of the wear.
    {
        const M3 r1 = ee::load9(st_.rot);
        const V3 o1 = body_origin();
        F sum = 0.0f;
        for (float& c : st_.ground_shade) c = 0.0f;
        for (int w = 0; w < 4; ++w) {
            const V3 h = ee::mul_point(r1, o1, {kHubLocal[w][0], F(kHubLocal[w][1]) + F(st_.susp_z[w]), kHubLocal[w][2]});
            GroundHit hit;
            if (col_ && col_->loaded()) col_->query_ground(h.x.v, h.y.v, h.z.v, st_.wheel_strip[w], hit);
            st_.wheel_kind[w] = hit.kind;
            ee::store3(st_.ground_point[w], {h.x, hit.hit ? F(hit.draw_y) : h.y, h.z});
            for (int i = 0; i < 3; ++i) st_.ground_shade[i] += 0.25f * hit.shade[i];
            const F mu = spec_.surface_mu[w / 2][hit.kind < 9 ? hit.kind : 1];
            const F work = F(9.99999975e-06f) * (F(st_.wheel_slip_speed[w]) * F(st_.wheel_load[w]));
            const F x = F(0.1f) * ((mu * mu) * (dt * (F(spec_.tyre_wear_rate[w / 2]) * work)));
            sum += ee::fmin(ee::fmax(x, 0.0f), 0.05f) * F(0.15625f);   // wear setting 1
        }
        if (st_.tyre_wear < 1.0f) st_.tyre_wear = ee::fmin(F(st_.tyre_wear) + sum / F(4.0f), 1.0f).v;
        const F m = (F(st_.tyre_wear) + F(st_.tyre_wear)) / F(2.0f), m2 = m * m, m4 = m2 * m2;
        for (int a = 0; a < 2; ++a)
            st_.tyre_grip[a] = (F(a ? spec_.tyre_grip_r : spec_.tyre_grip_f) * (F(1.0f) - F(spec_.tyre_wear_loss[a]) * m4)).v;
    }

    exhaust_flame();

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

    end_slip();

    // 9. Pad filtering + auto-brake hold at the end of the step.
    if (!in.from_driver) {
        pad_filter(in, !control_active);
        st_.steer_pad = in.steer;
    }
}

// Temperature of the brake discs and the heat of the brakes, which weakens them (FUN_00169670).
void CarPhysics::brake_discs() {
    const F dt = kDt, cool = F(150.0f) * dt, zero = 0.0f, low = 20.0f, top = spec_.disc_max;
    const bool braking = st_.brake > 0.0f;
    F heat = st_.brake_heat, warm = 0.0f;
    for (int w = 0; w < 4; ++w) {
        if (braking) warm = F(0.01f) * (dt * (F(st_.wheel_omega[w]) * (F(st_.brake_x[w]) * F(spec_.wheel_radius_f))));
        F t = F(st_.disc_temp[w]) + warm;
        t = ee::fmin(ee::fmax(t - (cool * (t - low)) / (top - low), low), top);
        st_.disc_temp[w] = t.v;
        if (braking && cool < warm && F(spec_.disc_fade) < t)
            heat = ee::fmin(ee::fmax(heat + (F(0.2f) * (t - F(spec_.disc_fade))) / top, zero), 100.0f);
    }
    st_.brake_heat = ee::fmin(ee::fmax(heat - dt * F(0.5f), zero), 100.0f).v;
}

// Body frame origin (FUN_0016DF60). Right after the placement it is the given point, which can differ from this in the last bit.
V3 CarPhysics::body_origin() const {
    if (st_.placed) return ee::load3(st_.origin);
    return ee::sub(ee::load3f(st_.pos), ee::mul(ee::load9(st_.rot), {spec_.com_x, spec_.com_y, 0.0f}));
}

// Collision box at the current pose (FUN_00159720, FUN_0015B4E0): its bottom follows the lowest wheel.
Obb CarPhysics::box_pose() const {
    V3 lo = ee::load3(spec_.box_min);
    const V3 hi = ee::load3(spec_.box_max);
    lo.y = lo.y - F(st_.box_b80);
    const V3 centre = ee::scale(ee::add(lo, hi), 0.5f), half = ee::scale(ee::sub(hi, lo), 0.5f);
    const M3 rot = ee::load9(st_.rot);
    const V3 org = body_origin();
    Obb b;
    b.c = ee::mul_point(rot, org, centre);
    b.corner0 = ee::mul_point(rot, org, hi);
    const F h[3] = {half.x, half.y, half.z};
    for (int k = 0; k < 3; ++k) {
        b.ax[k] = rot.r[k];
        const F d = ee::dot(rot.r[k], b.corner0);        // the six planes of the box, from which the query takes its half extents
        b.h[k] = F(0.5f) * (d + (F(2.0f) * h[k] - d));
        b.half[k] = h[k];
        b.plane[k] = d;
        b.plane[k + 3] = F(2.0f) * h[k] - d;
    }
    for (int i = 0; i < 8; ++i) b.corners[i] = ee::mul_point(rot, org, {(i & 1) != 0 ? lo.x : hi.x, (i & 2) != 0 ? lo.y : hi.y, (i & 4) != 0 ? lo.z : hi.z});
    return b;
}

// World step: wall and cone contacts of the box swept from the previous frame's pose (FUN_00157340) and their response (FUN_001574B0).
void CarPhysics::world_begin() {
    st_.wall_hit_count = 0;
    if (!col_ || !col_->loaded()) return;
    st_.box_now = box_pose();
    if (!st_.box_valid) st_.box_prev = st_.box_now;
    st_.box_valid = true;
}

void CarPhysics::world_end() {
    if (!col_ || !col_->loaded()) return;
    st_.box_prev = st_.box_now;
    st_.speed_ms = ee::length(ee::load3(st_.vel)).v;
}

void CarPhysics::push_box(const ee::V3& dp) {
    set_centre(ee::add(ee::load3f(st_.pos), dp));
    st_.box_now.c = ee::add(st_.box_now.c, dp);
    st_.box_now.corner0 = ee::add(st_.box_now.corner0, dp);
    for (V3& p : st_.box_now.corners) p = ee::add(p, dp);
    for (int k = 0; k < 3; ++k) {
        const F d = ee::dot(st_.box_now.ax[k], dp);
        st_.box_now.plane[k] = st_.box_now.plane[k] + d;
        st_.box_now.plane[k + 3] = st_.box_now.plane[k + 3] - d;
    }
    st_.world_push = ee::add(st_.world_push, dp);
}

void CarPhysics::set_centre(const ee::V3& pos) {
    st_.pos[0] = pos.x.v; st_.pos[1] = pos.y.v; st_.pos[2] = pos.z.v;
    st_.placed = false;
}

void CarPhysics::world_walls() {
    if (!col_ || !col_->loaded()) return;
    const F inv_mass = 1.0f / spec_.total_mass;
    std::vector<WallContact> raw, contacts;
    col_->query_walls(st_.box_now, st_.box_prev, st_.wheel_strip, raw);
    const WallContact* deepest = merge_wall_contacts(raw, contacts);

    if (deepest) push_box(ee::scale(deepest->normal, deepest->depth));   // out of the wall
    if (contacts.empty()) return;
    const V3 pos = ee::load3f(st_.pos);

    const F zero = 0.0f, one = 1.0f;
    const M3 inv_i = ee::world_inv_inertia(ee::load9(st_.rot), ee::load3(spec_.body_inv_inertia));
    V3 vel = ee::load3(st_.vel), mom = ee::load3(st_.lin_mom), omega = ee::load3(st_.omega), L = ee::load3(st_.ang_mom);
    const F spin_part = ee::pow(0.850000024f, ee::length(vel));   // the faster the car, the less a hit turns it
    const F restitution = F(0.5f) * F(0.100000001f), grip = 0.75f;
    for (const WallContact& c : contacts) {
        const V3& n = c.normal;
        const V3 r = ee::sub({c.point.x, c.cone ? c.point.y : pos.y, c.point.z}, pos);
        const F mu = c.cone || rival_ ? grip : grip + F(0.5f);
        const auto point_vel = [&] { return ee::add(vel, ee::cross(omega, r)); };
        const auto eff_mass = [&](const V3& dir) {   // FUN_0016E540
            const V3 t = ee::cross(ee::mul(inv_i, ee::cross(r, dir)), r);
            return one / (inv_mass + ee::dot(t, dir));
        };
        const auto apply = [&](const V3& force, const V3& torque) {   // FUN_0016EC70
            L = ee::add(L, torque);
            omega = ee::mul(inv_i, L);
            clamp_spin(L, omega);
            mom = ee::add(mom, force);
            vel = ee::scale(mom, inv_mass);
        };

        const V3 v = point_vel();
        const F vn = -ee::dot(v, n);
        if (vn < zero) continue;
        F k = eff_mass(n);
        const F j = vn * k;
        if (j <= zero) continue;
        const F jn = j * (one + restitution);
        V3 force = ee::scale(n, jn);
        const V3 torque = ee::cross(r, ee::scale(force, c.cone ? zero : spin_part));
        if (ee::dot(v, v) != zero) {   // friction (FUN_0016E0F0): no torque
            V3 t = ee::cross(n, ee::cross(n, v));
            if (ee::dot(t, t) > F(0.00999999978f)) {
                t = ee::normalize(t);
                const F vt = -ee::dot(v, t);
                F jt = zero;
                if (!(vt < zero)) {
                    k = eff_mass(t);
                    jt = vt * k;
                }
                const V3 slide = ee::scale(t, ee::fmin(jn * mu, jt));
                force = c.cone ? ee::sub(force, slide) : ee::add(force, slide);   // a cone lets the car slide on faster, as in the game
            }
        }
        apply(force, torque);
        if (st_.wall_hit_count < static_cast<int>(std::size(st_.wall_hits))) ++st_.wall_hit_count;
        st_.wall_hits[st_.wall_hit_count - 1] = {j.v, n, c.point};   // the last one is always kept
        if (deepest) {   // FUN_0016E000: a car that leaves the wall slower than this gets a push along the normal
            const F v2 = ee::dot(point_vel(), n);
            const F an = ee::dot(ee::scale(n, -9.80000019f), n);
            const F lim = ee::vu_sqrt((F(2.0f) * an) * (F(kDt) * (an * F(kDt))));
            if (zero <= v2 && v2 <= lim && lim * k != zero) {
                const V3 push = ee::scale(n, lim * k);
                apply(push, ee::cross(r, push));
            }
        }
    }
    ee::store3(st_.vel, vel);
    ee::store3(st_.lin_mom, mom);
    ee::store3(st_.omega, omega);
    ee::store3(st_.ang_mom, L);
}

// Gearbox and clutch (FUN_00167C90). v_fwd: speed along the road's forward axis (C+0x190).
void CarPhysics::gearbox(const CarInput& in, ee::F v_fwd) {
    const F one = 1.0f, step = 0.05f, frac = st_.rpm_frac;
    st_.shifted = false;
    const auto close_clutch = [&] { st_.clutch = ee::fmin(F(st_.clutch) + step, one).v; };

    const bool automatic = in.automatic || spec_.gear_count == 1;   // FUN_0016CF00
    if (spec_.gear_count == 1) {   // CVT: the ratio moves between those of the entries 1 (low) and 8 (high) of the table
        const F low = spec_.gear_ratios[1], high = spec_.gear_ratios[8], w = st_.w_mean_prev;
        if (st_.gear < 1) {
            st_.cvt_ratio = low.v;
        } else {
            F want = low;   // full throttle: low, released: high
            if (st_.throttle != 0.0f || !(st_.rpm < 2500.0f)) want = low + (one - F(st_.throttle)) * (high - low);
            F target = want < high ? high : low < want ? low : want;
            if (one < w) {   // the ratio that keeps the engine at 86 % of the redline
                const F keep = (F(0.86f) * (F(kRpmToRad) * F(spec_.redline_rpm))) / (w * F(spec_.final_drive));
                if (keep <= want && !(keep < high)) target = keep;
            }
            const F idle = F(kRpmToRad) * (F(spec_.idle_frac) * F(spec_.max_rpm));
            const F turn = w * F(spec_.final_drive);
            // Below twice the idle speed the game takes the result of a comparison (1) as the ratio.
            if (!((F(2.0f) * idle) / (turn < F(0.0f) ? -turn : turn) <= target)) target = one;
            const F rate = 1.0034717f, now = st_.cvt_ratio;
            const F lo = now / rate, hi = now * rate;
            st_.cvt_ratio = (target < lo ? lo : hi < target ? hi : target).v;
        }
    }

    const bool rev = st_.rev_throttle != 0.0f;
    if (rev && st_.gear == -1 && st_.clutch == 1.0f) return;   // driving backwards
    if (st_.gear == 0 && st_.throttle > 0.0f && st_.brake > 0.0f) {   // N with throttle and brake: the clutch stays open
        st_.clutch = 0.0f;
        return;
    }
    if (st_.shift_timer > 0.0f) {   // a gear change is running: nothing else happens until it ends
        st_.shift_timer = (F(st_.shift_timer) - F(kDt)).v;
        if (st_.rpm < 2000.0f && st_.throttle == 0.0f && !rev && st_.old_gear == 0) {   // throttle released during a launch: back to N
            st_.shift_timer = 0.0f;
            st_.clutch = 1.0f;
            st_.gear = 0;
            return;
        }
        if (st_.shift_timer > 0.0f) {
            bool done = false;
            if (st_.old_gear == 0) {
                st_.clutch = (one - F(st_.shift_timer) * F(st_.shift_inv)).v;
            } else if (st_.gear < st_.old_gear) {   // down: the revs have risen
                done = F(st_.omega_e) > F(kRpmToRad) * (F(0.8f) * F(spec_.redline_rpm));
            } else if (st_.gear > st_.old_gear) {   // up: the revs have fallen to the new gear
                done = F(st_.omega_e) < F(st_.w_mean_prev) * (F(spec_.gear_ratios[st_.gear]) * F(spec_.final_drive));
            }
            if (done) {
                st_.clutch = 1.0f;
                st_.shift_timer = 0.0f;
            }
            return;
        }
        st_.shift_timer = 0.0f;
        st_.clutch = 1.0f;
    }

    // Automatic shifts use the clutch state from before this frame's close step.
    bool up = false, down = false;
    if (automatic && st_.gear > 0 && !in.shift_hold && st_.clutch == 1.0f) {
        const int w0 = spec_.drive_layout == 1 ? 2 : 0;
        const int w1 = spec_.drive_layout == 0 ? 2 : 4;
        const int count = w1 - w0;
        F w_sum = 0.0f, s_sum = 0.0f;
        int s_cnt = 0;
        for (int i = w0; i < w1; ++i) {
            w_sum = w_sum + F(st_.wheel_omega[i]);
            if (st_.wheel_slip_x[i] != -1.0f) {
                s_sum = s_sum + F(st_.wheel_slip_x[i]);
                ++s_cnt;
            }
        }
        const F w = w_sum / F(static_cast<float>(count));
        const F slip = s_cnt > 0 ? s_sum / F(static_cast<float>(s_cnt)) : F(1.0f);
        up = w > F(spec_.auto_up[st_.gear]) && slip < F(0.1f);
        down = w < F(0.8f) * F(spec_.auto_up[st_.gear - 1]);
    }

    // Braking in 2nd or higher at low revs opens the clutch (in AT only while a shift button is held).
    if (st_.brake != 0.0f && st_.gear >= 2 && frac <= F(2.0f) * F(spec_.idle_frac) && (!automatic || in.shift_hold)) st_.clutch = 0.0f;
    else close_clutch();

    const auto shift = [&](int gear) {
        st_.old_gear = st_.gear;
        st_.gear = gear;
        st_.clutch = 0.0f;
        st_.shift_timer = gear != 0 ? spec_.shift_times[st_.old_gear] : 0.0f;
        if (gear != 0) st_.shift_inv = 1.0f / st_.shift_timer;
        st_.shifted = true;
    };
    if (up || (in.cross_up && st_.gear > 0)) {
        if (st_.gear < static_cast<int>(spec_.gear_count)) return shift(st_.gear + 1);
    } else if (down || (in.square_down && st_.gear > 1)) {
        return shift(st_.gear - 1);
    } else if (st_.gear == 0 && st_.throttle != 0.0f) {
        // Launch: 0.3 s from low revs, the shift time of the record above half the redline. The clutch keeps its value.
        st_.old_gear = 0;
        st_.gear = 1;
        st_.shift_timer = frac <= F(0.5f) * F(spec_.redline_frac) ? 0.3f : spec_.shift_times[0];
        st_.shift_inv = 1.0f / st_.shift_timer;
        return;
    } else if (rev && (v_fwd < one || st_.gear == 0)) {
        if (st_.gear != -1) return shift(-1);   // from a standstill, or from a slow forward roll in gear
    } else if (st_.gear != 0 && st_.clutch == 1.0f && frac < F(1.5f) * F(spec_.idle_frac) && (st_.throttle == 0.0f || (st_.gear == -1 && !rev))) {
        return shift(0);   // idling in gear
    } else if (st_.gear == 1 && v_fwd < F(-1.0f)) {
        return shift(0);   // rolling backwards
    }
    if (spec_.drive_layout != 0 && st_.gear > 0) {
        if (st_.handbrake > 0.0f) st_.clutch = 0.0f;
        else close_clutch();
    }
}

// Slip angle of the body, C+0x6C (FUN_0016C750), in the signs of the game. A, Bg: road axes.
ee::F CarPhysics::slip_angle(const ee::V3& vel, const ee::V3& A, const ee::V3& Bg) {
    const F v2 = ee::fmin(ee::dot(vel, vel), 10.0f);
    const F va = ee::fabs(ee::dot(vel, A)), vb = ee::dot(vel, Bg);
    const F beta = (ee::fabs(vb) < F(0.3f) * va) ? vb / va : ee::atan2(vb, va);
    return (-v2 / F(10.0f)) * beta;
}

// The same at the end of a step, on the new pose: FUN_0016CF00 runs FUN_0016CB70 and FUN_0016C750 a second time there.
void CarPhysics::end_slip() {
    const M3 rot = ee::load9(st_.rot);
    const V3 org = body_origin();
    V3 N{};
    for (int w = 0; w < 4; ++w) {
        const float* hub = w < 2 ? spec_.hub_f : spec_.hub_r;
        const V3 p = ee::mul_point(rot, org, {hub[0], F(hub[1]) + F(st_.susp_z[w]), (w & 1) ? hub[2] : -hub[2]});
        GroundHit hit;
        if (col_ && col_->loaded()) col_->query_ground(p.x.v, p.y.v, p.z.v, st_.wheel_strip[w], hit);
        N = ee::add(N, ee::load3(hit.normal));
        if (col_) st_.wheel_strip[w] = col_->find_strip(p.x.v, p.y.v, p.z.v, st_.wheel_strip[w]);
    }
    N = ee::normalize(N);
    const V3 A = ee::normalize(ee::cross(N, rot.r[2])), Bg = ee::normalize(ee::cross(A, N));
    st_.slip_end = -slip_angle(ee::load3(st_.vel), A, Bg).v;
}

// Steering input ramp (FUN_00166B40, used for the d-pad and the stick alike: the stick only sets a partial target).
void CarPhysics::steer_ramp(float target) {
    const F dt = kDt, zero = 0.0f;
    const F a = F(spec_.steer_rate_out) * dt, b = F(spec_.steer_rate_in) * dt;
    const F delta = F(st_.steer_angle) - F(st_.slip_end);   // the game moves the steering before a wall changes the velocity
    const F err = F(target) - F(st_.steer_s);
    const F d = (err > zero) ? ee::fmin(err, delta <= zero ? a : b) : ee::fmax(err, -(delta >= zero ? a : b));
    st_.steer_s = clampf((F(st_.steer_s) + d).v, -1.0f, 1.0f);
}

// Analog steering path (type 2, FUN_00166840): no ramp, sine mapping of target * max_steer_rad.
void CarPhysics::steer_analog(float target) {
    const F m = spec_.max_steer_rad;
    const F den = ee::sin(m);
    st_.steer_s = den == F(0.0f) ? 0.0f : clampf((ee::sin(F(target) * m) / den).v, -1.0f, 1.0f);
}

// Steering geometry (FUN_0016C200): speed-dependent lock (or full max_steer_rad for analog type 2),
// extended towards the slip direction (counter-steer).
void CarPhysics::steer_geometry(bool lock_max) {
    const F M = spec_.max_steer_rad, c = spec_.steer_speed_c, half_pi = 1.57079637f;
    const F over = ee::fmax(ee::fabs(st_.speed_ms) - F(1.29999995f), 0.0f);
    const F L = lock_max ? M : ee::fmin(ee::fmax(c * (M / (c + over)), 0.0f), M);
    const F ca = F(st_.slip_est) * F(0.6f) + F(st_.yaw_rate) * F(0.4f);
    F lo = -L, hi = L;
    if (ca < lo) lo = ee::fmax(ca, -half_pi);
    else if (ca > hi) hi = ee::fmin(ca, half_pi);
    st_.steer_angle = (st_.steer_s >= 0.0f) ? (lo * F(st_.steer_s)).v : (hi * F(-st_.steer_s)).v;
    // C+0x14C: smoothed visual front-wheel steering angle.
    st_.steer_vis = ((F(st_.steer_vis) + ee::fmin(ee::fmax(st_.steer_angle, -M), M)) * F(0.5f)).v;
}

// Rev limiter, engine torque (FUN_0016B3C0 + FUN_00167B20) and boost update (FUN_0016B070).
ee::F CarPhysics::engine_torque() {
    const F one = 1.0f, zero = 0.0f;
    const F frac = st_.rpm_frac, idle = spec_.idle_frac, redline = spec_.redline_frac;
    F thr = st_.gear == -1 ? st_.rev_throttle : st_.throttle;
    if (st_.rev_cut_timer > 0.0f) {
        st_.rev_cut_timer = (F(st_.rev_cut_timer) - F(kDt)).v;
        if (st_.rev_cut_timer < 0.0f) st_.rev_cut = false;
        thr = zero;
    } else {
        st_.rev_cut = !(frac < redline);
        st_.rev_cut_timer = st_.rev_cut ? 0.05f : 0.0f;
    }
    // While the clutch is open for a shift: throttle closed on the way up, fully open on the way down.
    if (st_.clutch != 1.0f && st_.handbrake == 0.0f && st_.old_gear != 0 && st_.gear != 0) {
        if (st_.gear < st_.old_gear) thr = one;
        else if (st_.gear > st_.old_gear) thr = zero;
    }
    st_.thr_eng_prev = st_.thr_eng;
    st_.thr_eng = thr.v;

    const F t_full = F(spec_.torque_scale) * (eval_torque_curve(spec_, frac) * (F(spec_.peak_torque) * F(st_.boost_fac)));
    const F t_brake = ((t_full * (F(spec_.engine_brake_scale) * (one - thr))) * (frac - idle)) / (redline - idle);
    const F t_on = st_.torque_mult != 1.0f ? (F(st_.torque_mult) * t_full) * thr : t_full * thr;
    const F t_eng = t_on - t_brake;

    if (spec_.turbo) {
        F thr_b = st_.throttle, thr_s = thr_b;
        if (st_.gear == -1) {
            thr_s = st_.rev_throttle;
            thr_b = F(st_.clutch) * thr_s;
        }
        if (st_.gear > 1 && st_.shift_timer != 0.0f) thr_s = zero;
        if (st_.gear > 0 && ((st_.old_gear != 0 && st_.clutch < 1.0f) || st_.rev_cut)) thr_b = zero;
        const F bmax = spec_.boost_max;
        const F base = F(spec_.boost_time_inv) * (frac / idle);
        F bar = ee::fmin(ee::fmax(base * thr_b, thr_s == zero ? 0.6f : 1.0f), bmax);
        if (thr_s != zero) {
            if (thr_s == one) bar = ee::fmin(ee::fmax(one + base, one + F(0.7f) * (bmax - one)), bmax);
            const F xf = frac / redline;
            if (!(xf <= F(0.8f))) bar = bar - bar * (F(0.5f) * (xf - F(0.8f)));
        }
        st_.boost_bar = bar.v;
        st_.boost_fac = (one - F(spec_.boost_drop) * ((bmax - bar) / (bmax - F(0.6f)))).v;
        if (spec_.turbo_alt) st_.boost_fac = 1.0f;
    } else {
        st_.boost_fac = 1.0f;
    }
    return t_eng;
}

// Exhaust flame (FUN_001693F0): full throttle at high revs charges it; when it is charged, a throttle cut (rev limiter, lift) or a
// gear change fires it for one frame.
void CarPhysics::exhaust_flame() {
    st_.flame_scale = 0.0f;
    const F zero = 0.0f, dt = kDt, level = static_cast<float>(spec_.flame_level), limit = spec_.redline_frac, frac = st_.rpm_frac;
    if (spec_.flame_level < 3) {
        st_.flame_charge = 0.0f;
        return;
    }
    F charge = st_.flame_charge;
    if (F(st_.thr_eng) <= F(0.8f) || frac <= F(0.5f) * limit || st_.gear <= 0) {
        charge = charge - dt;
    } else {
        const F rate = dt * level / F(static_cast<float>(st_.gear));
        charge = charge + (spec_.turbo ? (F(spec_.boost_max) / F(3.0f)) * rate : rate / F(3.0f));
    }
    charge = ee::fmin(ee::fmax(charge, zero), F(5.0f) + F(4.0f) * (dt * level));
    st_.flame_charge = charge.v;
    if (charge < F(5.0f)) return;
    const bool cut = !(F(st_.thr_eng_prev) - F(st_.thr_eng) <= F(0.2f));
    if (!cut && !(st_.shifted && st_.old_gear != 0)) return;
    st_.flame_charge = 0.0f;
    const F low = F(0.7f) * limit;
    if (frac <= low || st_.gear <= 0) return;
    st_.flame_scale = (level * ((frac - low) / limit) / F(static_cast<float>(st_.gear))).v;
}

// Engine speed after one substep (end of FUN_0016A190). The game keeps the rev fraction and rebuilds the speed from it.
void CarPhysics::turn_engine(ee::F dw) {
    const F to_rad = kRpmToRad, max_rpm = spec_.max_rpm, idle = spec_.idle_frac;
    const F lo = to_rad * (idle * max_rpm), hi = to_rad * max_rpm;
    const F w = ee::fmin(ee::fmax(F(st_.omega_e) + dw * F(kSubDt), lo), hi);
    const F frac = ee::fmin(ee::fmax((F(kRadToRpm) * w) / max_rpm, idle), spec_.redline_frac);
    const F rpm = frac * max_rpm;
    st_.rpm_frac = frac.v;
    st_.rpm = rpm.v;
    st_.omega_e = (to_rad * rpm).v;
}

void CarPhysics::apply_contact_impulse(const ee::V3& dP, const ee::V3& dL) {
    const F inv_mass = 1.0f / spec_.total_mass;
    const M3 inv_i = ee::world_inv_inertia(ee::load9(st_.rot), ee::load3(spec_.body_inv_inertia));
    V3 p = ee::add(ee::load3(st_.lin_mom), dP);
    V3 v = ee::scale(p, inv_mass);
    V3 L = ee::add(ee::load3(st_.ang_mom), dL);
    V3 om = ee::mul(inv_i, L);
    clamp_spin(L, om);
    ee::store3(st_.lin_mom, p);
    ee::store3(st_.vel, v);
    ee::store3(st_.ang_mom, L);
    ee::store3(st_.omega, om);
}

// |omega| limit of the rigid body (body+0x70 = 4), applied to L as well (FUN_0016E9B0 / FUN_0016EC70).
void CarPhysics::clamp_spin(ee::V3& L, ee::V3& om) {
    const F w2 = ee::dot(om, om);
    if (!(w2 > F(4.0f) * F(4.0f))) return;
    const F s = F(4.0f) / ee::vu_sqrt(w2);
    L = ee::scale(L, s);
    om = ee::scale(om, s);
}

// Pad filtering at the end of a frame (FUN_001BF180 -> 15-tap FIR throttle, 4-tap FIR brake, u8/255) and the auto-brake
// hold of FUN_001BDCF0: the brake byte is forced to 1.0 before GO, and once neither throttle has been pressed for 60 frames
// below 3 km/h (the counter also runs before GO). The reverse button ramps its own throttle (0x00166A08).
void CarPhysics::pad_filter(const CarInput& in, bool force_brake) {
    st_.thr_hist[st_.thr_idx] = in.throttle;
    st_.thr_idx = (st_.thr_idx + 1) % 15;
    float thr_sum = 0.0f;
    for (float v : st_.thr_hist) thr_sum += v;
    st_.throttle = in.no_ramp ? in.throttle : static_cast<float>(cvt_w((thr_sum / 15.0f) * 255.0f)) / 255.0f;

    st_.brk_hist[st_.brk_idx] = in.brake;
    st_.brk_idx = (st_.brk_idx + 1) % 4;
    float brk_sum = 0.0f;
    for (float v : st_.brk_hist) brk_sum += v;
    st_.brake = in.no_ramp ? in.brake : static_cast<float>(cvt_w((brk_sum / 4.0f) * 255.0f)) / 255.0f;
    st_.handbrake = in.no_ramp ? in.handbrake : static_cast<float>(cvt_w(in.handbrake * 255.0f)) / 255.0f;
    st_.rev_throttle = in.reverse ? ee::fmin(F(st_.rev_throttle) + F(spec_.rev_ramp) * F(kDt), 1.0f).v : 0.0f;
    if (in.from_driver) return;   // the hold on the brake belongs to the pad: the rival waits for GO without a brake (SEEN)
    if (force_brake) st_.idle_frames = 60;
    else if (in.throttle > 0.0f || in.reverse || !(st_.speed_ms * 3.6f < 3.0f)) st_.idle_frames = 0;
    else st_.idle_frames = std::min(st_.idle_frames + 1, 60);
    if (st_.idle_frames >= 60) st_.brake = 1.0f;
}

void CarPhysics::reset_camera_filter() { quat_from_rot(st_.rot, st_.cam_q); }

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
