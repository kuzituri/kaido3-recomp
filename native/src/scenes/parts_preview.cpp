#include "scenes/parts_preview.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "platform/log.h"
#include "scenes/course_preview.h"

namespace partslib {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr float kAspect = 0.9125f;

struct Preset {
    float eye[3];
    float target[3];
    float fov_deg;
    float shift_x;
};

// Camera presets (parts_library.md 8.2, 0x3CAB00).
constexpr Preset kPresetA = {{0.0f, 1.65f, 10.0f}, {0.0f, 0.53f, 0.0f}, 33.0f, 0.0f};
constexpr Preset kPresetB = {{0.0f, 1.65f, 10.0f}, {0.0f, 0.45f, 0.0f}, 40.0f, 120.0f};
constexpr Preset kPresetMuffler = {{0.0f, 0.6f, 2.9f}, {0.0f, -0.05f, 0.0f}, 35.0f, 120.0f};

struct ViewRow {
    float pitch0, yaw0, dolly0, spin0;
    float pitch1, yaw1, dolly1, spin1;
};

// Row table (parts_library.md 8.2, 0x3CAB60 + 0x20 * view).
const ViewRow& view_row(int view) {
    static constexpr ViewRow kZero = {0, 0, 0, 2, 0, 0, 0, 1};
    static constexpr ViewRow kRows[0x12] = {
        {0, 0, 0, 2, 0, 0, 0, 1},                         // 0
        {0, -1.5708f, 0, 0, 0, -1.5708f, 0, 0},           // 1 (front, STICKER TUNE)
        {0, 1.5708f, 0, 0, 0, 1.5708f, 0, 0},             // 2 (rear, STICKER TUNE)
        {0, -3.14159f, 0, 0, 0, -3.14159f, 0, 0},         // 3 (-Z flank, STICKER TUNE)
        {0, 0, 0, 0, 0, 0, 0, 0},                         // 4 (+Z flank, STICKER TUNE)
        {0, -3.14159f, 0, 0, 0, -3.14159f, 0, 0},         // 5 (brakes 0x15)
        {0.4f, -1.0f, 0, 0, 0.15f, -2.0f, 2.0f, 0},       // 6 (0x1E)
        {0.4f, 1.0f, 0, 0, 0.15f, 2.0f, 2.0f, 0},         // 7 (0x1F)
        {0, 1.0f, -1.0f, 0, 0, 2.0f, 2.0f, 0},            // 8 (0x20)
        {0.4f, -1.5708f, 0, 0, 0.05f, -2.0f, 2.5f, 0},    // 9 (0x22)
        {0.4f, -1.0f, 0, 0, 0.15f, -2.0f, 3.0f, 0},       // 0xA (0x21)
        {0, 0, 8.0f, 30.0f, 0.2f, 0, 0, 1.0f},            // 0xB (0x1D)
        {0, -2.2f, 0, 0, 0, -2.2f, 0, 0},                 // 0xC (0x26)
        {0.2f, 0, 1.0f, 0, 0.2f, -0.785398f, 6.0f, 0},    // 0xD (0x24)
        {0.4f, -1.5708f, 0, 0, 0, -1.5708f, 3.5f, 0},     // 0xE (0x25)
        {0, 0, 0, 0, 0, 0, 0, 0},                         // 0xF (wheels 0)
        {0.1f, -0.523599f, 0, 0, 0.1f, -0.523599f, 0, 0}, // 0x10 (wheels 1)
        {0.1f, 0.523599f, 0, 0, 0.1f, 0.523599f, 0, 0},   // 0x11 (wheels 2)
    };
    if (view >= 0 && view < 0x12) return kRows[view];
    return kZero;
}

int car_view_num(const Parts& v, Parts::Page active) {
    if (active == Parts::Page::kWheelSide || active == Parts::Page::kWheelList || active == Parts::Page::kWheelOffset) {
        return 0x0F + std::clamp(v.preview_view, 0, 2);
    }
    switch (v.active_part_cat()) {
    case 0x15: return 5;
    case 0x1E: return 6;
    case 0x1F: return 7;
    case 0x20: return 8;
    case 0x21: return 10;
    case 0x22: return 9;
    case 0x23: return 0;
    case 0x24: return 0xD;
    case 0x25: return 0xE;
    case 0x1D: return 0xB;
    case 0x26: return 0xC;
    default: return 0;
    }
}

bool is_class1_muffler_car(uint32_t car_id) {
    // parts_library.md 8.6 (FUN_0031B300)
    switch (car_id) {
    case 6: case 0xC: case 0x15: case 0x16: case 0x17: case 0x1B: case 0x1C:
    case 0x24: case 0x26: case 0x27: case 0x29: case 0x5D: case 0x64: case 0x65:
    case 0x66: case 0x7F: case 0x80: case 0x86: case 0xA0: case 0xA1: case 0xA2:
    case 0xA3: case 0xB3: case 0xB5: case 0xB9:
        return true;
    default:
        return false;
    }
}

float wrap_pi(float a) {
    const float kTwoPi = static_cast<float>(2.0 * kPi);
    while (a > static_cast<float>(kPi)) a -= kTwoPi;
    while (a < -static_cast<float>(kPi)) a += kTwoPi;
    return a;
}

struct V3 {
    double x, y, z;
};

V3 sub(const V3& a, const V3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 norm(const V3& a) {
    const double l = std::sqrt(dot(a, a));
    return l > 0.0 ? V3{a.x / l, a.y / l, a.z / l} : a;
}

// Orbit camera from preset + pitch (raises eye) + yaw (nose +X: yaw 0 right, yaw -2 lower left) + pan + dolly.
garage::Garage3D::View make_view(const Preset& pr, float pitch, float yaw, float dolly, float pan_x, float pan_y) {
    const double dx0 = static_cast<double>(pr.eye[0] - pr.target[0]);
    const double dy0 = static_cast<double>(pr.eye[1] - pr.target[1]);
    const double dz0 = static_cast<double>(pr.eye[2] - pr.target[2]);

    // Pitch about X: positive pitch raises the eye (+Z toward +Y).
    const double cp = std::cos(pitch), sp = std::sin(pitch);
    const double x1 = dx0;
    const double y1 = dy0 * cp + dz0 * sp;
    const double z1 = -dy0 * sp + dz0 * cp;

    // Yaw about Y: (-sin(yaw)*d, y, cos(yaw)*d) for (0, y, d).
    const double cy = std::cos(yaw), sy = std::sin(yaw);
    const double x2 = x1 * cy - z1 * sy;
    const double y2 = y1;
    const double z2 = x1 * sy + z1 * cy;

    // Add pan to target and eye, then move the eye `dolly` units toward the target.
    const V3 target{static_cast<double>(pr.target[0]) + pan_x,
                    static_cast<double>(pr.target[1]) + pan_y,
                    static_cast<double>(pr.target[2])};
    V3 off{x2, y2, z2};
    const double dist = std::sqrt(dot(off, off));
    const double new_dist = std::max(0.1, dist - static_cast<double>(dolly));
    if (dist > 1e-6) {
        const double s = new_dist / dist;
        off = {off.x * s, off.y * s, off.z * s};
    }
    const V3 eye{target.x + off.x, target.y + off.y, target.z + off.z};

    const V3 f = norm(sub(target, eye));
    const V3 right = norm(cross(f, V3{0.0, 1.0, 0.0}));
    const V3 down = cross(f, right);

    garage::Garage3D::View out;
    out.view = modelxf::identity();
    const V3 axes[3] = {right, down, f};
    for (int c = 0; c < 3; ++c) {
        out.view.m[0][c] = static_cast<float>(axes[c].x);
        out.view.m[1][c] = static_cast<float>(axes[c].y);
        out.view.m[2][c] = static_cast<float>(axes[c].z);
        out.view.m[3][c] = static_cast<float>(-dot(eye, axes[c]));
    }
    out.fx = static_cast<float>(320.0 / std::tan(static_cast<double>(pr.fov_deg) * kPi / 360.0));
    out.fy = kAspect * out.fx;
    out.shift = pr.shift_x;
    return out;
}

bool needs_pose_reset(const std::array<uint8_t, game::kSaveCarBytes>& a,
                      const std::array<uint8_t, game::kSaveCarBytes>& b) {
    // carbon bonnet (0x32), carbon boot (0x33), wide body part (0x38, category 0x23)
    return a[0x32] != b[0x32] || a[0x33] != b[0x33] || a[0x38] != b[0x38];
}

}  // namespace

garage::Garage3D::View preset_b_view() {
    return make_view(kPresetB, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
}

garage::Garage3D::View preset_a_view(float pitch, float yaw, float dolly, float pan_x, float pan_y) {
    return make_view(kPresetA, pitch, yaw, dolly, pan_x, pan_y);
}

PartsPreview::Kind PartsPreview::kind_of(const Parts& v) {
    const Parts::Page p = Parts::is_dialog(v.page) ? v.under : v.page;
    if (p == Parts::Page::kMufflerList || p == Parts::Page::kMufflerTip) return Kind::kMuffler;
    if (p == Parts::Page::kDressPreview || p == Parts::Page::kWheelSide ||
        p == Parts::Page::kWheelList || p == Parts::Page::kWheelOffset) {
        return Kind::kCar;
    }
    if (p == Parts::Page::kPartList || p == Parts::Page::kOptionList ||
        p == Parts::Page::kInstallPoint || p == Parts::Page::kColorList) {
        const int rc = v.active_part_cat();
        if (Parts::is_3d_preview_cat(v.cat, rc)) return rc == game::PartList::kMuffler ? Kind::kMuffler : Kind::kCar;
    }
    return Kind::kNone;
}

void PartsPreview::reset() {
    ++load_gen_;
    kind_ = Kind::kNone;
    car_ready_ = false;
    had_car_ = false;
    car_changed_ = false;
    have_wanted_ = false;
    last_label_ = -1;
    last_back_from_ = -1;
    last_view_num_ = -1;
    last_preview_view_ = 0;
    pitch_ = yaw_ = dolly_ = spin_ = 0.0f;
    pitch_t_ = yaw_t_ = dolly_t_ = spin_t_ = 0.0f;
    pan_x_ = pan_y_ = pan_tx_ = pan_ty_ = 0.0f;
    theta_deg_ = 0.0;
    view_ = garage::Garage3D::View{};
    if (load_fut_.valid() && load_fut_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        load_fut_.get();
    }
}

std::array<uint8_t, game::kSaveCarBytes> PartsPreview::wanted_record(const saveio::SaveData& save, const Parts& shown,
                                                                     const PartsData& data) {
    std::array<uint8_t, game::kSaveCarBytes> rec = shown.rec;
    const Parts::Page active = Parts::is_dialog(shown.page) ? shown.under : shown.page;
    if (active == Parts::Page::kWheelSide || !data.valid || !save.usable()) return rec;

    const int id = shown.current_hovered_id();
    if (id < 0) return rec;

    saveio::SaveData sv = save;
    for (size_t i = 0; i < rec.size(); ++i) sv.set_car_byte(i, rec[i]);
    game::Fit f = shown.build_fit();
    f.part = id;
    if (active == Parts::Page::kWheelList) f.option[0] = 0;
    game::fit_part(data.parts, sv, rec.data(), f);
    return rec;
}

void PartsPreview::apply_car(Renderer& r, garage::Garage3D& g3d, const std::shared_ptr<garage::CarFiles>& car,
                             const std::array<uint8_t, game::kSaveCarBytes>& rec) {
    std::string err;
    if (car && g3d.use_car(r, *car, err)) {
        prev_shown_rec_ = shown_rec_;
        shown_rec_ = rec;
        car_changed_ = car_ready_ && needs_pose_reset(prev_shown_rec_, shown_rec_);
        car_ready_ = true;
    } else if (!err.empty()) {
        log_error("parts_preview: car not shown: %s", err.c_str());
    }
}

void PartsPreview::poll_read(Renderer& r, garage::Garage3D& g3d, bool wait) {
    if (!load_fut_.valid()) return;
    if (!wait && load_fut_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const std::shared_ptr<garage::CarFiles> car = load_fut_.get();
    if (fut_gen_ != load_gen_) return;
    apply_car(r, g3d, car, load_rec_);
}

void PartsPreview::start_read(const BuildToc& toc, const IFileSource& game, const saveio::SaveData& save,
                              const std::array<uint8_t, game::kSaveCarBytes>& rec) {
    saveio::SaveData sv = save;
    for (size_t i = 0; i < rec.size(); ++i) sv.set_car_byte(i, rec[i]);
    load_rec_ = rec;
    fut_gen_ = load_gen_;
    load_fut_ = std::async(std::launch::async, [&toc, &game, sv = std::move(sv)] {
        std::string err;
        std::shared_ptr<garage::CarFiles> car = garage::Garage3D::read_car(toc, game, sv, err);
        if (!car) log_error("parts_preview: car not loaded: %s", err.c_str());
        return car;
    });
}

void PartsPreview::sync(Renderer& r, garage::Garage3D& g3d, const BuildToc& toc, const IFileSource& game,
                        const saveio::SaveData& save, const Parts& shown, const PartsData& data) {
    const Kind k = kind_of(shown);
    if (k == Kind::kMuffler) {
        if (!muffler_ready_) {
            std::string err;
            muffler_ready_ = g3d.load_muffler(r, game, err);
            if (!muffler_ready_) log_error("parts_preview: muffler not loaded: %s", err.c_str());
        }
        return;
    }
    if (k != Kind::kCar || !save.usable()) return;

    const bool wait = garage::CoursePreview::wait_for_pictures;
    poll_read(r, g3d, wait);

    const std::array<uint8_t, game::kSaveCarBytes> rec = wanted_record(save, shown, data);
    if (!have_wanted_ || rec != wanted_rec_) {
        wanted_rec_ = rec;
        have_wanted_ = true;
    }
    if (!load_fut_.valid() && (!car_ready_ || wanted_rec_ != shown_rec_) && have_wanted_) {
        start_read(toc, game, save, wanted_rec_);
        if (wait) poll_read(r, g3d, true);
    }
}

void PartsPreview::step(int64_t L, const Parts& shown, const garage::Garage3D& g3d, const PartsData& data) {
    const Kind k = kind_of(shown);
    if (k == Kind::kNone) {
        kind_ = k;
        last_label_ = L;
        return;
    }
    if (k == Kind::kMuffler) {
        muffler_class_ = is_class1_muffler_car(shown.car_id()) ? 1 : 0;
        const int id = shown.current_hovered_id();
        const int level = (data.valid && id >= 0) ? data.parts.part(id).level : 0;
        const int tip = std::clamp(shown.opt_cursor[0], 0, 8);
        muffler_mesh_ = tip * 2 + ((level == 4 || level == 5) ? 1 : 0);
        if (muffler_class_ == 0) {
            view_ = make_view(kPresetMuffler, 0.1f, 1.0f, 1.1f, -0.25f, -0.05f);
        } else {
            view_ = make_view(kPresetMuffler, 0.1f, 0.7f, 0.2f, 0.0f, 0.0f);
        }
        theta_deg_ = 0.0;
        kind_ = k;
        last_label_ = L;
        return;
    }

    // Kind::kCar
    const Parts::Page active = Parts::is_dialog(shown.page) ? shown.under : shown.page;
    const bool is_wheel = active == Parts::Page::kWheelSide || active == Parts::Page::kWheelList || active == Parts::Page::kWheelOffset;
    // The PARTS SHOP shows the canards (0x21) as a single item, with the camera of the lists.
    const bool is_preset_a = is_wheel || (active == Parts::Page::kDressPreview && shown.active_part_cat() != 0x21);
    const Preset& pr = is_preset_a ? kPresetA : kPresetB;
    const int vnum = car_view_num(shown, active);
    const ViewRow& row = view_row(vnum);

    const bool entered = (kind_ != Kind::kCar) || (shown.back_from != last_back_from_);
    const bool first_car = car_ready_ && !had_car_;
    const bool r1_changed = is_wheel && (shown.preview_view != last_preview_view_) && !entered;

    if (!car_ready_) {
        kind_ = k;
        last_label_ = L;
        view_ = make_view(pr, pitch_, yaw_, dolly_, pan_x_, pan_y_);
        return;
    }

    if (entered || first_car || car_changed_) {
        pan_x_ = 0.0f;
        pan_y_ = 0.0f;
        pitch_ = row.pitch0;
        yaw_ = row.yaw0;
        dolly_ = row.dolly0;
        spin_ = row.spin0;
        pan_tx_ = 0.0f;
        pan_ty_ = 0.0f;
        pitch_t_ = row.pitch1;
        yaw_t_ = row.yaw1;
        dolly_t_ = row.dolly1;
        spin_t_ = row.spin1;
        theta_deg_ = 0.0;
        car_changed_ = false;
    } else if (r1_changed || vnum != last_view_num_) {
        pan_tx_ = 0.0f;
        pan_ty_ = 0.0f;
        pitch_t_ = row.pitch1;
        yaw_t_ = row.yaw1;
        dolly_t_ = row.dolly1;
        spin_ = row.spin0;
        spin_t_ = row.spin1;
        theta_deg_ = 0.0;
    }

    // Per-update target overrides (parts_library.md 8.2, FUN_003662E0).
    switch (vnum) {
    case 9:
        pan_tx_ = 0.5f;
        break;
    case 0xC:
        pan_tx_ = 1.0f;
        dolly_t_ = 4.0f;
        break;
    case 0xD: {
        float wx = 0.0f, wy = 0.0f;
        if (g3d.wing_place(wx, wy)) {
            pan_tx_ = wx - 0.15f;
            pan_ty_ = wy - 0.4f;
        } else {
            pan_tx_ = 0.0f;
            pan_ty_ = 0.0f;
        }
        break;
    }
    case 0xF:
        pan_tx_ = 0.0f;
        pan_ty_ = 0.0f;
        dolly_t_ = 0.0f;
        break;
    case 0x10:
        pan_tx_ = g3d.axle_x(true) - 0.4f;
        pan_ty_ = -0.38f;
        dolly_t_ = 5.0f;
        break;
    case 0x11:
        pan_tx_ = g3d.axle_x(false) + 0.4f;
        pan_ty_ = -0.38f;
        dolly_t_ = 5.0f;
        break;
    default:
        break;
    }

    int64_t steps = 1;
    if (last_label_ >= 0 && L == last_label_) steps = 0;
    else if (last_label_ >= 0 && L > last_label_) steps = std::min<int64_t>(L - last_label_, 300);

    for (int64_t i = 0; i < steps; ++i) {
        pan_x_ += (pan_tx_ - pan_x_) / 10.0f;
        pan_y_ += (pan_ty_ - pan_y_) / 10.0f;
        pitch_ += wrap_pi(pitch_t_ - pitch_) / 10.0f;
        yaw_ += wrap_pi(yaw_t_ - yaw_) / 10.0f;
        dolly_ += (dolly_t_ - dolly_) / 10.0f;
        spin_ += (spin_t_ - spin_) / 20.0f;
        if (spin_ != 0.0f) theta_deg_ -= static_cast<double>(spin_) * 0.25;
    }

    view_ = make_view(pr, pitch_, yaw_, dolly_, pan_x_, pan_y_);
    view_.head = !is_wheel && shown.active_part_cat() == 0x25;   // FUN_002A3100
    view_.side = !is_wheel && shown.active_part_cat() == 0x26;
    had_car_ = car_ready_;
    last_back_from_ = shown.back_from;
    last_view_num_ = vnum;
    last_preview_view_ = shown.preview_view;
    kind_ = k;
    last_label_ = L;
}

}  // namespace partslib
