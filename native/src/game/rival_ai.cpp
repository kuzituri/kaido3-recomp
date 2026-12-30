#include "game/rival_ai.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/ps2_ee.h"

namespace game {
namespace {

using ee::F;
using ee::V3;

constexpr float kRadToDeg = 57.29578f;         // 180 / pi (rival_drive.md 3.5, 3.8)
constexpr float kCos45 = 0.70710677f;          // cos(pi / 4) (rival_drive.md 3.8)
constexpr float kBoostBase = 1.1764705f;       // rival_drive.md 3.6
constexpr uint32_t kAiLineTableVa = 0x3B22E0u; // rival_drive.md 2.1

uint32_t le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int32_t les32(const uint8_t* p) { return static_cast<int32_t>(le32(p)); }

float lef(const uint8_t* p) {
    const uint32_t u = le32(p);
    float f = 0.0f;
    std::memcpy(&f, &u, 4);
    return f;
}

float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

float hypot_xz(float dx, float dz) {
    return ee::vu_sqrt(F(dx) * F(dx) + F(dz) * F(dz)).v;
}

float dot_xz(float ax, float az, float bx, float bz) {
    return (F(ax) * F(bx) + F(az) * F(bz)).v;
}

void norm_xz(float& x, float& z) {
    const float l = hypot_xz(x, z);
    if (l > 1e-6f) {
        x = (F(x) / F(l)).v;
        z = (F(z) / F(l)).v;
    }
}

float angle_between_xz(float ax, float az, float bx, float bz) {
    const float la = hypot_xz(ax, az);
    const float lb = hypot_xz(bx, bz);
    if (la <= 1e-6f || lb <= 1e-6f) return 0.0f;
    const float c = clampf(dot_xz(ax, az, bx, bz) / (F(la) * F(lb)).v, -1.0f, 1.0f);
    return std::acos(c) * kRadToDeg;
}

// 2D segment intersection in XZ plane for edge probe (FUN_001C7C30).
bool seg_intersect_xz(float ax, float az, float bx, float bz,
                      float cx, float cz, float dx, float dz, float& t_out) {
    const float rx = (F(bx) - F(ax)).v;
    const float rz = (F(bz) - F(az)).v;
    const float sx = (F(dx) - F(cx)).v;
    const float sz = (F(dz) - F(cz)).v;
    const float denom = (F(rx) * F(sz) - F(rz) * F(sx)).v;
    if (std::fabs(denom) < 1e-6f) return false;
    const float qpx = (F(cx) - F(ax)).v;
    const float qpz = (F(cz) - F(az)).v;
    const float t = (F(qpx) * F(sz) - F(qpz) * F(sx)).v / denom;
    const float u = (F(qpx) * F(rz) - F(qpz) * F(rx)).v / denom;
    if (t >= 0.0f && t <= 1.0f && u >= 0.0f && u <= 1.0f) {
        t_out = t;
        return true;
    }
    return false;
}

}  // namespace

bool GlobalCourseLine::load(const CourseLine& line) {
    centre_.clear();
    edge1_.clear();
    edge2_.clear();
    sec_start_.clear();
    length_.clear();
    for (int s = 0; s < line.sections(); ++s) {
        sec_start_.push_back(static_cast<int>(centre_.size()));
        const int n = line.count(s);
        for (int i = 0; i < n; ++i) {
            std::array<float, 3> c{}, e1{}, e2{};
            if (!line.point(s, i, 0, c.data()) ||
                !line.point(s, i, 1, e1.data()) ||
                !line.point(s, i, 2, e2.data())) {
                return false;
            }
            centre_.push_back(c);
            edge1_.push_back(e1);
            edge2_.push_back(e2);
        }
    }
    length_.assign(centre_.size(), 0.0f);
    for (size_t i = 1; i < centre_.size(); ++i) {
        const F dx = F(centre_[i][0]) - F(centre_[i - 1][0]), dy = F(centre_[i][1]) - F(centre_[i - 1][1]), dz = F(centre_[i][2]) - F(centre_[i - 1][2]);
        length_[i] = (F(length_[i - 1]) + ee::sqrt_fpu(dx * dx + dy * dy + dz * dz)).v;
    }
    return !centre_.empty();
}

// Unit vector first, then 1.5 (FUN_00142A60, FUN_00142CC0): the rounding decides where the car stands.
void GlobalCourseLine::lane_shift(int type, int idx, float out[3]) const {
    out[0] = out[1] = out[2] = 0.0f;
    if (centre_.empty() || (type != 7 && type != 8)) return;
    const size_t i = static_cast<size_t>(std::clamp(idx, 0, total() - 1));
    const ee::V3 u = ee::normalize(ee::sub(ee::load3((type == 7 ? edge1_ : edge2_)[i].data()), ee::load3(centre_[i].data())));
    ee::store3(out, {u.x * F(1.5f), u.y * F(1.5f), u.z * F(1.5f)});
}

void GlobalCourseLine::line(int type, int idx, float out[3]) const {
    if (centre_.empty()) {
        out[0] = out[1] = out[2] = 0.0f;
        return;
    }
    const int i = std::clamp(idx, 0, total() - 1);
    const auto& c = centre_[static_cast<size_t>(i)];
    const auto& e1 = edge1_[static_cast<size_t>(i)];
    const auto& e2 = edge2_[static_cast<size_t>(i)];
    // rival_drive.md 2.2:
    // 0/3 = centre, 1 = edge at lateral 0, 2 = edge at lateral 1,
    // 7 = centre + 1.5 m toward edge 1, 8 = centre + 1.5 m toward edge 2.
    // CourseLine edges 1 and 2 are line types 1 and 2 (+0x1894 of PCSX2 agrees).
    if (type == 1) {
        out[0] = e1[0]; out[1] = e1[1]; out[2] = e1[2];
    } else if (type == 2) {
        out[0] = e2[0]; out[1] = e2[1]; out[2] = e2[2];
    } else if (type == 7 || type == 8) {
        float shift[3];
        lane_shift(type, i, shift);
        ee::store3(out, ee::add(ee::load3(shift), ee::load3(c.data())));
    } else {
        out[0] = c[0]; out[1] = c[1]; out[2] = c[2];
    }
}

// FUN_00192080: fraction along the step idx -> idx + 1, from the distances to the cross lines (edge 1 to edge 2) at both ends.
static float cross_distance(const std::array<float, 3>& e1, const std::array<float, 3>& e2, float x, float z) {
    const float ex = e2[0] - e1[0], ez = e2[2] - e1[2];
    const float len = std::sqrt(ex * ex + ez * ez);
    return len > 1e-6f ? ((x - e1[0]) * ez - (z - e1[2]) * ex) / len : 0.0f;
}

float GlobalCourseLine::step_fraction(int idx, float x, float z) const {
    if (total() < 2) return 0.0f;
    const size_t i = static_cast<size_t>(std::clamp(idx, 0, total() - 2));
    const float a = cross_distance(edge1_[i], edge2_[i], x, z), b = cross_distance(edge1_[i + 1], edge2_[i + 1], x, z);
    return a - b != 0.0f ? a / (a - b) : 0.0f;
}

int GlobalCourseLine::track(int idx, float x, float z, float& frac) const {
    int i = std::clamp(idx, 0, std::max(0, total() - 2));
    for (int n = 0; n < 32; ++n) {
        frac = step_fraction(i, x, z);
        if (frac < 0.0f && i > 0) --i;
        else if (frac >= 1.0f && i < total() - 2) ++i;
        else break;
    }
    frac = clampf(frac, 0.0f, 1.0f);
    return i;
}

bool AiLine::load(const IFileSource& game, int course, int dir_flag, std::string& err) {
    points_.clear();
    segments_.clear();
    ref_ = 3.75f;
    uint8_t b[4];
    const uint32_t va = kAiLineTableVa + static_cast<uint32_t>(course) * 8u + static_cast<uint32_t>(dir_flag ? 4 : 0);
    if (!cardb::elf_read(game, va, b, 4, err)) return false;
    const uint32_t toc_idx = le32(b);
    if (toc_idx == 0xFFFFFFFFu) {
        return true;  // No AI line for this course/direction; caller falls back to simple_follower.
    }
    BuildToc toc;
    std::vector<uint8_t> d;
    if (!toc.load(game, err) || !toc.read_entry(game, toc_idx, d, err)) return false;
    if (d.size() < 0x18 || d[0] != 'A' || d[1] != 'I') {
        err = "rival_ai: bad AI line header for TOC " + std::to_string(toc_idx);
        return false;
    }
    const uint32_t n_pts = le32(d.data() + 0x04);
    const uint32_t n_segs = le32(d.data() + 0x08);
    ref_ = lef(d.data() + 0x0C);
    const size_t seg_off = 0x18 + static_cast<size_t>(n_pts) * 4;
    if (seg_off + static_cast<size_t>(n_segs) * 0x20 > d.size()) {
        err = "rival_ai: truncated AI line TOC " + std::to_string(toc_idx);
        return false;
    }
    points_.reserve(n_pts);
    for (uint32_t i = 0; i < n_pts; ++i) {
        const uint32_t v = le32(d.data() + 0x18 + i * 4);
        Point p;
        p.speed_kmh = static_cast<int>(v & 0x3FFu);
        p.lat = static_cast<float>((v >> 10) & 0x3FFu) / 1000.0f;
        p.grip_ref = static_cast<float>((v >> 20) & 0xFFFu) / 1000.0f;
        points_.push_back(p);
    }
    segments_.reserve(n_segs);
    for (uint32_t i = 0; i < n_segs; ++i) {
        const uint8_t* sp = d.data() + seg_off + static_cast<size_t>(i) * 0x20;
        Segment s;
        s.type = sp[0];
        s.start = les32(sp + 0x04);
        s.end = les32(sp + 0x08);
        s.angle_deg = lef(sp + 0x10);
        s.apex = les32(sp + 0x14);
        segments_.push_back(s);
    }
    return true;
}

int AiLine::point_index(int course_idx) const {
    if (points_.empty()) return 0;
    const int k = course_idx / 2;  // toward zero (rival_drive.md 2.1)
    return std::clamp(k, 0, point_count() - 1);
}

uint8_t AiLine::effective_type(int s, bool rev) const {
    if (s < 0 || s >= segment_count()) return 3;
    const uint8_t t = segments_[static_cast<size_t>(s)].type;
    if (!rev) return t;
    if (t == 1) return 2;
    if (t == 2) return 1;
    return t;
}

// FUN_001C7750 (rival_drive.md 2.1).
int AiLine::track_segment(int last_seg, int course_idx) const {
    if (segments_.empty()) return 0;
    int s = std::clamp(last_seg, 0, segment_count() - 1);
    for (int guard = 0; guard < segment_count(); ++guard) {
        const Segment& seg = segments_[static_cast<size_t>(s)];
        if (course_idx < seg.start) {
            if (s == 0) break;
            --s;
        } else if (course_idx > seg.end) {
            if (s + 1 >= segment_count()) break;
            ++s;
        } else {
            break;
        }
    }
    return s;
}

// rival_drive.md 2.2: racing-line point of table entry k (at least 2 m from both edges).
void AiLine::racing_point(const GlobalCourseLine& road, int k, float out[3]) const {
    if (points_.empty()) {
        road.line(3, 0, out);
        return;
    }
    const int kk = std::clamp(k, 0, point_count() - 1);
    float e1[3], e2[3];
    road.line(1, 2 * kk, e1);
    road.line(2, 2 * kk, e2);
    const float dx = (F(e2[0]) - F(e1[0])).v;
    const float dy = (F(e2[1]) - F(e1[1])).v;
    const float dz = (F(e2[2]) - F(e1[2])).v;
    const float w = ee::vu_sqrt(F(dx) * F(dx) + F(dy) * F(dy) + F(dz) * F(dz)).v;
    const float m = (w > 1e-6f) ? clampf((F(2.0f) / F(w)).v, 0.0f, 0.5f) : 0.5f;
    const float lat = clampf(points_[static_cast<size_t>(kk)].lat, m, 1.0f - m);
    out[0] = (F(e1[0]) + F(dx) * F(lat)).v;
    out[1] = (F(e1[1]) + F(dy) * F(lat)).v;
    out[2] = (F(e1[2]) + F(dz) * F(lat)).v;
}

// ---- RivalAi ----

// Section 1.1: driver init (FUN_001BBC90, FUN_001C2D20, FUN_001C46D0).
void RivalAi::init(int car_index, const AiInfo& info) {
    a_ = RivalAiState{};
    a_.car_index = car_index;
    a_.steer_gain = 1.0f;
    a_.gain_98 = 0.2f;
    a_.ability = (car_index == 1) ? info.ability : 0u;
    a_.rival_id = info.rival_id;
    a_.line_mode = (a_.rival_id == 0x45) ? 2 : 0;
    a_.seg = 0;
    a_.oseg = 0;
}

float RivalAi::wrap180(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

// FUN_001C6390 (rival_drive.md 3.5).
float RivalAi::angle_to(const AiCarView& self, const float target[3]) {
    const float dx = (F(target[0]) - F(self.pos[0])).v;
    const float dz = (F(target[2]) - F(self.pos[2])).v;
    const float d = ee::vu_sqrt(F(dx) * F(dx) + F(dz) * F(dz)).v;
    const float v = std::max(self.speed_kmh, 10.0f);
    const float t = ((F(d) / (F(v) / F(3.6f))) * F(0.2f)).v;
    const float w = self.yaw_rate_deg;
    const float wp = self.yaw_rate_prev_deg;
    const float pred = wrap180((F(self.travel_deg) + F(t) * (F(w) * F(60.0f) + (F(0.5f) * F(t) * (F(w) - F(wp))) * F(60.0f))).v);
    if (d == 0.0f) return 0.0f;
    const F bearing = ee::atan2(F(dz) / F(d), F(dx) / F(d)) * F(kRadToDeg);
    return wrap180((bearing - F(pred)).v);
}

// cone(X, Y) (rival_drive.md 3.4): true if X is ahead of Y in a cone up to 50 m.
bool RivalAi::cone_ahead(const AiCarView& x, const AiCarView& y) {
    const float vx = (F(x.body_pos[0]) - F(y.front[0])).v;
    const float vz = (F(x.body_pos[2]) - F(y.front[2])).v;
    float fx = y.heading_dir[0];
    float fz = y.heading_dir[2];
    norm_xz(fx, fz);
    const float d = dot_xz(fx, fz, vx, vz);
    if (!(d > 0.0f && d < 50.0f)) return false;
    const float ang = angle_between_xz(fx, fz, vx, vz);
    const float half_cone = ((F(2.0f) * F(d) / F(50.0f) + F(1.0f)) * F(2.5f)).v;
    const float max_ang = ee::atan2(F(half_cone), F(d)).v * kRadToDeg;
    return ang < max_ang;
}

// FUN_001C5D20 (rival_drive.md 3.7): does the way to the point meet the outline of the opponent? Three lines: from both front corners
// along the way from the car to the point (a hundred times as long), and from the middle of the car to the point itself.
bool RivalAi::hit_opp(const float point[3], const AiCarView& self, const AiCarView& opp) {
    struct Pt { F x, z; };
    const auto at = [](const float* p) { return Pt{F(p[0]), F(p[2])}; };
    const auto lo = [](F a, F b) { return b <= a ? b : a; };
    const auto hi = [](F a, F b) { return a <= b ? b : a; };
    const auto meets = [&](const Pt& p, const Pt& q, const Pt& a, const Pt& b) {
        const F x0 = lo(p.x, q.x), x1 = hi(p.x, q.x), z0 = lo(p.z, q.z), z1 = hi(p.z, q.z);
        if ((a.x < x0 && b.x < x0) || (a.z < z0 && b.z < z0) || (a.x > x1 && b.x > x1) || (a.z > z1 && b.z > z1)) return false;
        const auto side = [](const Pt& u, const Pt& v, const Pt& w) { return (u.x - v.x) * (w.z - u.z) + (u.z - v.z) * (u.x - w.x); };
        return side(p, q, a) * side(p, q, b) <= F(0.0f) && side(a, b, p) * side(a, b, q) <= F(0.0f);
    };
    const ee::V3 way = ee::scale(ee::sub(ee::load3(point), ee::load3(self.pos)), F(100.0f));
    const Pt from[3] = {at(self.corners[1]), at(self.corners[0]), at(self.pos)};
    const Pt to[3] = {{from[0].x + way.x, from[0].z + way.z}, {from[1].x + way.x, from[1].z + way.z}, at(point)};
    const Pt around[4] = {at(opp.corners[0]), at(opp.corners[1]), at(opp.corners[3]), at(opp.corners[2])};
    for (int e = 0; e < 4; ++e) {
        for (int l = 0; l < 3; ++l) {
            if (meets(from[l], to[l], around[e], around[(e + 1) & 3])) return true;
        }
    }
    return false;
}

// Section 1: pack to pad bytes and decode back (FUN_001BD620).
void RivalAi::quantise(Work& w, CarInput& ci, uint16_t& buttons) {
    const int t = std::clamp(cvt_w((F(w.throttle) * F(255.0f)).v), 0, 255);
    const int b = std::clamp(cvt_w((F(w.brake) * F(255.0f)).v), 0, 255);
    const int x = std::clamp(cvt_w((F(w.aux) * F(255.0f)).v), 0, 255);
    const int s = std::clamp(cvt_w((F(w.steer) / F(2.0f) * F(255.0f) + F(128.0f)).v), 0, 255);
    uint16_t btn = static_cast<uint16_t>(w.buttons & 0x7FC3u);
    if (t) btn |= 0x4u;
    if (b) btn |= 0x8u;
    if (x) btn |= 0x8000u;
    if (s < 128) btn |= 0x10u;
    if (s > 128) btn |= 0x20u;
    buttons = btn;
    ci = CarInput{};
    ci.throttle = static_cast<float>(t) / 255.0f;
    ci.brake = static_cast<float>(b) / 255.0f;
    ci.handbrake = static_cast<float>(x) / 255.0f;
    const int sr = s - (s <= 128 ? 128 : 127);
    ci.steer = -clampf(static_cast<float>(sr) * 2.0f / 255.0f, -1.0f, 1.0f);   // CarInput counts the other way (drive_input.cpp)
    ci.reverse = (btn & 0x200u) != 0;
    ci.automatic = true;
    ci.from_driver = true;
    ci.no_ramp = true;      // AI writes quantised values directly, bypassing human FIR
    ci.steer_type = w.type; // 2 = analog path FUN_00166840
}

AiOutput RivalAi::update(int driver_state, const AiCarView& self, const AiCarView& opp,
                         const GlobalCourseLine& road, const AiLine& ai_line, const AiInfo& info) {
    AiOutput out;
    Work w;
    if (driver_state == 5) {
        update_state5(self, w);
    } else if (driver_state == 6) {
        update_state6(self, opp, road, ai_line, info, w, out);
    } else if (driver_state == 8) {
        update_state8(self, road, info, w);
    }
    quantise(w, out.input, out.buttons);
    return out;
}

// Section 4: countdown rev script (FUN_001C4300).
void RivalAi::update_state5(const AiCarView& self, Work& out) {
    static constexpr float kRevDrops[6] = {0.7f, 0.7f, 0.7f, 0.6f, 0.6f, 0.5f};
    const float r = (self.redline_rpm > 1.0f) ? (F(self.rpm) / F(self.redline_rpm)).v : 0.0f;
    const uint32_t ab = a_.ability;
    float thr = 0.0f;
    if (ab & 2u) {
        if (!(a_.flags & 1u)) {
            thr = 1.0f;
            if (r > 0.9f) a_.flags |= 1u;
        } else {
            thr = 0.0f;
            const uint32_t idx = static_cast<uint32_t>(std::max(0.0f, self.rpm)) % 6u;
            if (r < kRevDrops[idx]) a_.flags &= ~1u;
        }
    } else if (ab & 4u) {
        if (r > 0.901f) thr = (F(a_.throttle) - F(0.05f)).v;
        else if (r > 0.9005f) thr = (F(a_.throttle) - F(0.005f)).v;
        else if (r >= 0.89f) thr = a_.throttle;
        else if (r >= 0.88f) thr = (F(a_.throttle) + F(0.005f)).v;
        else thr = 0.7f;
    } else {
        const int old = a_.countdown_timer;
        a_.countdown_timer += 1;
        thr = (old > 150) ? 1.0f : 0.0f;
    }
    out.throttle = clampf(thr, 0.0f, 1.0f);
    out.brake = 0.0f;
    out.steer = 0.0f;
    out.aux = 0.0f;
    out.type = 0;
    a_.throttle = out.throttle;
}

// Section 4: stopping after result (FUN_001C30F0).
void RivalAi::update_state8(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info, Work& out) {
    const int dir = info.rev ? -1 : 1;
    out.throttle = 0.0f;
    out.brake = 1.0f;
    out.aux = 1.0f;
    out.type = 2;
    float pt[3];
    if (info.course == 8) road.line(3, 0, pt);
    else road.line(3, self.course_idx + 5 * dir, pt);
    const float k = clampf((F(self.speed_kmh) - F(10.0f)).v / 50.0f, 0.0f, 1.0f);
    const float ang = angle_to(self, pt);
    out.steer = (self.max_steer_deg > 1e-4f) ? clampf(((F(k) * F(0.4f) * F(ang)) / F(self.max_steer_deg)).v, -1.0f, 1.0f) : 0.0f;
}

// Section 3.1: top of state 6 (FUN_001C3700).
void RivalAi::update_state6(const AiCarView& self, const AiCarView& opp,
                            const GlobalCourseLine& road, const AiLine& ai_line, const AiInfo& info,
                            Work& out, AiOutput& full_out) {
    out = Work{};
    out.type = 2;
    if (self.contact_bits & 1u) a_.car_contacts += 1;
    if (recovery(self, info, out) == 0) {
        if (ai_line.loaded()) follower(self, opp, road, ai_line, info, out, full_out);
        else simple_follower(self, road, info, out);
    }
    if (out.buttons & 0x100u) {
        if (a_.flash_cooldown < 1) {
            a_.flash_cooldown = 60;
            a_.flash_count += 1;
        } else {
            out.buttons &= ~0x100u;
        }
    }
    // Keep away from the edge (rival_drive.md 3.1).
    if (!(a_.flags & 0x1000u) && !(out.buttons & 0x200u)) {
        const float y = clampf(self.lateral, 0.0f, 1.0f);
        const float m = (y > 0.5f) ? (1.0f - y) : y;
        const float d = (F(self.road_width) * F(m)).v;
        const float rev_sign = info.rev ? -1.0f : 1.0f;
        if (out.steer * (y - 0.5f) * rev_sign > 0.0f && d < 3.0f) {
            out.steer = (d >= 2.0f) ? (F(out.steer) * (F(d) - F(2.0f))).v : 0.0f;
        }
    }
    if (self.brake_filtered > 0.5f) out.buttons |= 0x8u;
    out.throttle = clampf(out.throttle, 0.0f, 1.0f);
    out.brake = clampf(out.brake, 0.0f, 1.0f);
    out.aux = clampf(out.aux, 0.0f, 1.0f);
    out.steer = clampf(out.steer, -1.0f, 1.0f);
    a_.steer = out.steer;
    a_.throttle = out.throttle;
    a_.brake = out.brake;
    a_.aux = out.aux;
    a_.buttons = out.buttons;
    a_.last_lat = self.lateral;
    if (a_.pass_hold > 0) --a_.pass_hold;
    if (a_.timer_68 > 0) --a_.timer_68;
    if (a_.flashed_timer > 0) --a_.flashed_timer;
    if (a_.flash_cooldown > 0) --a_.flash_cooldown;
}

// Section 3.1: simple follower (FUN_001C2AA0) when no AI line file is loaded.
void RivalAi::simple_follower(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info, Work& out) {
    const int dir = info.rev ? -1 : 1;
    float pt[3];
    road.line(3, self.course_idx + 4 * dir, pt);
    const float ang = angle_to(self, pt);
    out.steer = (self.max_steer_deg > 1e-4f) ? (F(0.4f) * F(ang) / F(self.max_steer_deg)).v : 0.0f;
    const float e = self.engine_brake_scale;
    const float cruise = (F(e) / (F(e) + F(1.0f))).v;
    out.throttle = (self.speed_kmh < 50.0f) ? 1.0f : cruise;
}

// Section 3.2: stuck recovery (FUN_001C2DB0).
int RivalAi::recovery(const AiCarView& self, const AiInfo& info, Work& out) {
    if (!(a_.flags & 0xEu)) {
        const uint8_t c = static_cast<uint8_t>(self.contact_bits & 3u);
        if (c) a_.flags |= 0x1000u;
        if (c && self.speed_kmh < 10.0f) {
            a_.stuck_score += 10;
            if (a_.stuck_score > 50) {
                const uint32_t flag = (c & 1u) ? 2u : (self.lateral < 0.5f ? 4u : 8u);
                a_.flags |= flag;
                a_.stuck_timer = 0;
                return recovery(self, info, out);
            }
        } else if (a_.stuck_score > 0) {
            a_.stuck_score -= 1;
        }
        return 0;
    }
    const uint32_t flag = a_.flags & 0xEu;
    float s = 0.0f;
    bool far = false;
    if (flag & 4u) {
        s = -1.0f;
        far = (self.lateral >= 0.5f);
    } else if (flag & 8u) {
        s = 1.0f;
        far = (self.lateral <= 0.5f);
    } else {
        s = 0.0f;
        far = false;
    }
    if (info.rev) s = -s;
    const float ang = (flag & 2u) ? 360.0f
        : std::fabs(angle_between_xz(self.road_dir[0], self.road_dir[2], self.heading_dir[0], self.heading_dir[2]));
    if (ang < 20.0f || static_cast<uint32_t>(a_.stuck_timer) > 60u || far) {
        out.brake = 1.0f;
        out.aux = 1.0f;
        if (self.speed_kmh < 5.0f) {
            a_.flags &= ~0xEu;
            a_.stuck_score = 0;
            a_.stuck_timer = 0;
        }
        a_.stuck_timer = 180;
    } else {
        out.buttons |= 0x200u;
        out.steer = s;
        a_.stuck_timer += 1;
    }
    return 1;
}

// Section 3.4: opponent relation (FUN_001C64D0 / FUN_001C6600).
RivalAi::OppRelation RivalAi::opponent_relation(const AiCarView& self, const AiCarView& opp, const AiInfo& info) const {
    OppRelation g;
    g.gap = (F(self.dist) - F(opp.dist)).v;
    g.state = 4;
    if (self.dist == 0.0f) {
        g.state = 0;
        g.gap = -5.0f;
    } else if (opp.dist != 0.0f && self.dist < info.race_length && opp.dist < info.race_length) {
        if (g.gap < 0.0f) g.state = 0;
        else if (info.night == 1 && !(opp.light_flags & 1u)) g.state = 4;
        else g.state = 1;
        g.flashed = ((opp.light_flags & 4u) != 0) && cone_ahead(self, opp);
        g.behind_opp = cone_ahead(opp, self);
    }
    if (g.state == 0) {
        g.state = 4;
        if (-g.gap < 20.0f) {
            if (-g.gap < 7.5f) g.state = 2;
            else if (self.speed_kmh > opp.speed_kmh) g.state = 0;
        }
    } else if (g.state == 1) {
        g.state = 4;
        if (g.gap < 20.0f) {
            if (g.gap < 7.5f) g.state = 3;
            else if (opp.speed_kmh > self.speed_kmh) g.state = 1;
        }
    }
    return g;
}

// Section 3.6: drift_allowed (FUN_001C85A0).
bool RivalAi::drift_allowed(const AiLine& ai_line, const AiInfo& info, const OppRelation& g) const {
    if (info.car_count == 2) {
        if (g.state == 2 || g.state == 3 || g.gap < -10.0f) return false;
        if (g.gap < 5.0f && !(a_.ability & 0x20u)) return false;
    }
    const int dir = info.rev ? -1 : 1;
    const uint8_t eff = ai_line.effective_type(a_.seg, info.rev);
    if (eff == 3) {
        const int next = std::clamp(a_.seg + dir, 0, ai_line.segment_count() - 1);
        if (ai_line.effective_type(next, info.rev) == 3) return false;
        if (std::fabs(ai_line.segment(next).angle_deg) > 50.0f) return false;
    } else {
        if (std::fabs(ai_line.segment(a_.seg).angle_deg) > 50.0f) return false;
    }
    return true;
}

// Section 3.6: prepare (FUN_001C4770, FUN_001C5330).
RivalAi::Prep RivalAi::prepare(const AiCarView& self, const GlobalCourseLine& road,
                               const AiLine& ai_line, const AiInfo& info, const OppRelation& g) const {
    Prep p;
    p.rev = info.rev;
    p.dir = p.rev ? -1 : 1;
    const int idx = self.course_idx;
    const float lat = road.step_fraction(idx, self.pos[0], self.pos[2]);
    p.frac = lat * 0.5f + ((idx & 1) ? 0.5f : 0.0f);
    if (p.rev) {
        p.frac = 1.0f - p.frac;
        p.lat = 1.0f - lat;
    } else {
        p.lat = lat;
    }
    const uint8_t eff = ai_line.effective_type(a_.seg, p.rev);
    const AiLine::Segment& seg = ai_line.segment(a_.seg);
    if (eff == 3) {
        const int e = (p.rev ? seg.start : seg.end) - 2 * p.dir;
        p.before_brake = p.rev ? (e < idx) : (idx < e);
    } else {
        p.before_brake = (seg.apex < 0) ? true : (p.rev ? (idx < seg.apex + 4) : (seg.apex - 4 < idx));
    }
    p.layout = self.layout;
    if (self.speed_kmh > 10.0f) {
        p.front_slip = ((F(self.wheel_slip_y[0]) + F(self.wheel_slip_y[1])) * F(0.5f)).v;
    }
    p.drift = a_.drift_enable ? 1 : 0;
    if (a_.ability & 8u) p.drift = 0;
    else if (p.drift == 0) p.drift = drift_allowed(ai_line, info, g) ? 1 : 0;

    // Speed scale of this car against the car that recorded the line (FUN_001C5330).
    const int k = ai_line.point_index(idx);
    const float ref_grip = std::max(ai_line.point(k).grip_ref, 0.05f);
    float mu_sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        mu_sum = (F(mu_sum) + F(self.tyre_grip[i / 2]) * F(self.wheel_grip_ratio[i])).v;
    }
    const float mu = std::max((F(0.25f) * F(mu_sum) * F(self.grip_mult)).v, 0.0f);
    const float base = ee::sqrt_fpu(F(mu)).v / ref_grip;
    float r_sum = 0.0f;
    for (int i = 0; i < 4; ++i) {
        r_sum = (F(r_sum) + F(hypot_xz(self.wheel_contact_pos[i][0] - self.com[0],
                                       self.wheel_contact_pos[i][2] - self.com[2]))).v;
    }
    const float r = (self.yaw_inertia > 1e-4f) ? (F(r_sum) / F(self.yaw_inertia)).v : 1.0f;
    const float ai_ref = std::max(ai_line.ref_value(), 0.1f);
    p.speed_factor = (F(base) * (F(0.4f) * (F(self.total_mass) * F(r) / F(ai_ref)) + F(0.6f))).v;
    float f = info.speed_factor;
    if (g.gap < -15.0f && f <= 1.0f) f = 1.0f;
    p.boost = 1.0f;
    if (f > 0.01f) {
        p.speed_factor = (F(p.speed_factor) * F(f)).v;
        if (f >= 1.0f) p.boost = f;
    }
    p.boost = (F(p.boost) * F(kBoostBase)).v;
    p.speed_factor = (F(p.speed_factor) * F((g.gap > 1.0f) ? 0.8f : 0.85f)).v;
    return p;
}

// Section 3.3: follower (FUN_001C1200).
void RivalAi::follower(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                       const AiLine& ai_line, const AiInfo& info, Work& out, AiOutput& full_out) {
    const int idx = self.course_idx;
    const int old_seg = a_.seg;
    a_.seg = ai_line.track_segment(a_.seg, idx);
    const bool seg_changed = (a_.seg != old_seg);
    if (seg_changed) a_.flags &= ~0x3000u;
    const int cars = info.car_count;
    OppRelation g;
    if (cars == 2) {
        a_.oseg = ai_line.track_segment(a_.oseg, opp.course_idx);
        g = opponent_relation(self, opp, info);
    }
    Prep p = prepare(self, road, ai_line, info, g);
    if (a_.line_mode == 2) {
        if (g.gap > -30.0f && g.gap < 0.0f) p.speed_factor = (F(p.speed_factor) * F(0.85f)).v;
    } else {
        p.drift = 0;
    }
    if (info.course == 11 && a_.seg == 94 && info.dir_flag == 0) {
        p.speed_factor = (F(p.speed_factor) * F(0.9f)).v;
    }

    // Line mode A+0xA8 (0 start, 1 moving over, 2 racing line).
    if (a_.line_mode != 2) {
        if (seg_changed && old_seg != 0) a_.line_mode = 1;
        if (self.contact_bits & 3u) {
            a_.line_mode = 2;
        } else {
            const int a_idx = idx - (p.dir > 0 ? 0 : 2);
            float q0[3], q1[3], q[3];
            ai_line.racing_point(road, ai_line.point_index(a_idx), q0);
            ai_line.racing_point(road, ai_line.point_index(a_idx + 2), q1);
            for (int i = 0; i < 3; ++i) q[i] = (F(q0[i]) + (F(q1[i]) - F(q0[i])) * F(p.frac)).v;
            if (hypot_xz(self.pos[0] - q[0], self.pos[2] - q[2]) < 0.5f) a_.line_mode = 2;
        }
    }

    // Target point T (section 3.5: FUN_001C6C70, FUN_001C6900).
    float target[3] = {self.pos[0], self.pos[1], self.pos[2]};
    float steer_ang = 0.0f;
    bool valid_target = true;
    if (a_.line_mode == 2) {
        const float v = std::max(30.0f, self.speed_kmh);
        const float L = (F(0.6f) * (F(v) / F(3.6f)) + F(5.0f) * F(p.frac)).v;
        const int s = cvt_w((F(L) / F(5.0f)).v);
        const float f = ((F(L) - F(5.0f) * F(static_cast<float>(s))) / F(5.0f)).v;
        const int check = idx + 2 * p.dir;
        if (check < 0 || check >= road.total()) {
            valid_target = false;
            target[0] = target[1] = target[2] = 0.0f;
        } else {
            float pa[3], pb[3];
            ai_line.racing_point(road, ai_line.point_index(idx + 2 * p.dir * s), pa);
            ai_line.racing_point(road, ai_line.point_index(idx + 2 * p.dir * (s + 1)), pb);
            p.line_heading = ee::atan2(F(pb[2]) - F(pa[2]), F(pb[0]) - F(pa[0])).v * kRadToDeg;
            for (int i = 0; i < 3; ++i) target[i] = (F(pa[i]) * (F(1.0f) - F(f)) + F(pb[i]) * F(f)).v;
        }
    } else if (ai_line.segment(a_.seg).type == 3) {
        const int i = idx + p.dir;
        float p0[3], p1[3], p2[3], p3[3];
        road.line(3, i, p0);
        road.line(3, i + p.dir, p1);
        road.line(3, i + 2 * p.dir, p2);
        road.line(3, i + 3 * p.dir, p3);
        for (int c = 0; c < 3; ++c) {
            const float aa = (F(p0[c]) + (F(p1[c]) - F(p0[c])) * F(p.frac)).v;
            const float bb = (F(p2[c]) + (F(p3[c]) - F(p2[c])) * F(p.frac)).v;
            target[c] = (F(self.pos[c]) + (F(bb) - F(aa))).v;
        }
    } else {
        road.line(3, idx + 3 * p.dir, target);
    }

    // Target rate limit (section 3.5).
    if (!(a_.flags & 0x1000u) && a_.target_valid == 1.0f) {
        const float step = (F(self.speed_kmh) / F(3.6f) / F(60.0f) * F(1.2f)).v;
        const float dx = (F(target[0]) - F(a_.target[0])).v;
        const float dy = (F(target[1]) - F(a_.target[1])).v;
        const float dz = (F(target[2]) - F(a_.target[2])).v;
        const float len = ee::vu_sqrt(F(dx) * F(dx) + F(dy) * F(dy) + F(dz) * F(dz)).v;
        if (len > step && len > 1e-6f) {
            const float s = (F(step) / F(len)).v;
            target[0] = (F(a_.target[0]) + F(dx) * F(s)).v;
            target[1] = (F(a_.target[1]) + F(dy) * F(s)).v;
            target[2] = (F(a_.target[2]) + F(dz) * F(s)).v;
        }
    }
    if (a_.flags & 0x1000u) a_.target_valid = 0.0f;
    a_.target[0] = target[0];
    a_.target[1] = target[1];
    a_.target[2] = target[2];
    a_.target_valid = 1.0f;

    steer_ang = valid_target ? angle_to(self, target) : 0.0f;

    // Passing (only cars == 2, section 3.7).
    if (cars == 2) {
        if (g.gap > 5.0f || g.gap < -10.0f) {
            if (a_.pass_hold < 1) {
                a_.flags &= ~0xC0u;
                a_.pass_ac = 0;
            }
        }
        bool run_pass = false;
        if ((g.state == 0 || g.state == 2) && g.gap > -10.0f && g.gap < -1.0f) {
            run_pass = true;
        } else {
            a_.flags &= 0xC0u;  // Per rival_drive.md 3.7: wipes every other flag.
            if (a_.flags) run_pass = true;
            else a_.pass_70 = a_.pass_74 = a_.pass_78 = a_.pass_side = 0;
        }
        if (run_pass) {
            a_.pass_side = pass_step(self, opp, road, ai_line, g, target);
            a_.flags |= 0x40u;
            if (a_.pass_hold == 0) a_.pass_hold = 30;
            steer_ang = angle_to(self, target);
        }
    }

    // Steering gain A+0x94 (section 3.5).
    if (p.front_slip != 0.0f && a_.line_mode == 2) {
        a_.steer_gain = (F(a_.steer_gain) + F(std::fabs(p.front_slip) > 0.3f ? -0.1f : 0.1f)).v;
    } else {
        a_.steer_gain = 0.4f;
    }
    a_.steer_gain = clampf(a_.steer_gain, 0.1f, 2.0f);
    out.steer = (self.max_steer_deg > 1e-4f) ? (F(a_.steer_gain) * (F(steer_ang) / F(self.max_steer_deg))).v : 0.0f;

    // Edge probe (FUN_001C77F0, section 3.7).
    float bias = 0.0f;
    if ((info.battle_kind != 4u || p.drift) && (g.gap > 5.0f || cars == 1 || p.drift)) {
        bias = edge_probe(self, road, info);
        if (bias != 0.0f) p.speed_factor = (F(p.speed_factor) * F(0.9f)).v;
    }

    speed_and_pedals(self, opp, road, ai_line, info, g, p, bias, out, full_out);
}

// Section 3.7: pass() (FUN_001C54C0).
int RivalAi::pass_step(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                       const AiLine& ai_line, const OppRelation& g, float target[3]) {
    float e1[3], e2[3];
    road.line(1, opp.course_idx, e1);
    road.line(2, opp.course_idx, e2);
    float nx = (F(e2[0]) - F(e1[0])).v;
    float nz = (F(e2[2]) - F(e1[2])).v;
    norm_xz(nx, nz);
    float d1 = 10000.0f, d2 = 10000.0f;
    for (int i = 0; i < 4; ++i) {
        const float cx = opp.corners[i][0], cz = opp.corners[i][2];
        d1 = std::min(d1, std::fabs(dot_xz(cx - e1[0], cz - e1[2], nx, nz)));
        d2 = std::min(d2, std::fabs(dot_xz(cx - e2[0], cz - e2[2], nx, nz)));
    }
    if (g.gap <= -3.0f && hit_opp(target, self, opp)) a_.pass_78 -= 1;
    else a_.pass_78 = 30;
    if (a_.pass_78 >= 0) {
        a_.pass_70 = a_.pass_74 = 0;
        return 0;
    }
    int t = a_.pass_side;
    if (t < 2) {
        t = 3;
        const uint8_t st = ai_line.segment(a_.oseg).type;
        if (st == 3) {
            if (d2 < d1) t = 2;
        } else if (st == 1) {
            t = 2;
        }
    }
    int side = (t == 2) ? 1 : 2;
    if (std::fabs(g.gap) < 6.5f) side = (opp.lateral < self.lateral) ? 2 : 1;
    const float s1[3] = {(F(e1[0]) + F(nx) * F(d1) * F(0.5f)).v, opp.corners[0][1], (F(e1[2]) + F(nz) * F(d1) * F(0.5f)).v};
    const float s2[3] = {(F(e2[0]) - F(nx) * F(d2) * F(0.5f)).v, opp.corners[0][1], (F(e2[2]) - F(nz) * F(d2) * F(0.5f)).v};
    const auto set_t = [&](const float p[3]) {
        target[0] = p[0]; target[1] = p[1]; target[2] = p[2];
    };
    if ((a_.flags & 0xC0u) && ((side == 1 && d1 > 0.5f) || (side == 2 && d2 > 0.5f))) {
        set_t(side == 1 ? s1 : s2);
        return side + 1;
    }
    if (side == 1 && ((d1 > 1.0f && !hit_opp(s2, self, opp)) || (a_.pass_70 < 30 && d1 > 0.5f))) {
        set_t(s1); a_.pass_70 += 1; a_.pass_74 = 0; return 2;
    }
    if (side == 2 && ((d2 > 1.0f && !hit_opp(s2, self, opp)) || (a_.pass_74 < 30 && d2 > 0.5f))) {
        set_t(s2); a_.pass_74 += 1; a_.pass_70 = 0; return 3;
    }
    if (side == 2 && d1 > 1.0f && !hit_opp(s2, self, opp)) {
        set_t(s1); a_.pass_70 += 1; a_.pass_74 = 0; return 2;
    }
    if (side == 1 && d2 > 1.0f && !hit_opp(s2, self, opp)) {
        set_t(s2); a_.pass_74 += 1; a_.pass_70 = 0; return 3;
    }
    a_.pass_70 = a_.pass_74 = 0;
    set_t(d2 < d1 ? s1 : s2);
    return side + 1;
}

// Section 3.7: edge probe (FUN_001C77F0, FUN_001C7C30).
float RivalAi::edge_probe(const AiCarView& self, const GlobalCourseLine& road, const AiInfo& info) {
    const int dir = info.rev ? -1 : 1;
    const float len = (F(self.speed_kmh) / F(3.6f)).v;
    const int start = self.course_idx - 2 * dir;
    const int steps = cvt_w((F(self.speed_kmh) / F(2.5f)).v) + 4;
    float best_t[2] = {2.0f, 2.0f};
    for (int c = 0; c < 2; ++c) {
        const float ax = self.corners[c][0], az = self.corners[c][2];
        const float bx = (F(ax) + F(self.travel_dir[0]) * F(len)).v;
        const float bz = (F(az) + F(self.travel_dir[2]) * F(len)).v;
        for (int e = 1; e <= 2; ++e) {
            float prev[3];
            road.line(e, start - dir, prev);
            for (int k = 0; k <= steps; ++k) {
                float cur[3];
                road.line(e, start + dir * k, cur);
                float t = 0.0f;
                if (seg_intersect_xz(ax, az, bx, bz, prev[0], prev[2], cur[0], cur[2], t)) {
                    best_t[c] = std::min(best_t[c], t);
                }
                prev[0] = cur[0]; prev[1] = cur[1]; prev[2] = cur[2];
            }
        }
    }
    float b = 0.0f;
    if (best_t[0] < 1.5f || best_t[1] < 1.5f) {
        if (best_t[0] < best_t[1]) b = -0.01f;
        else if (best_t[1] < best_t[0]) b = 0.01f;
    }
    if (b == 0.0f) a_.edge_bias = 0.0f;
    else if (a_.edge_bias * b < 0.0f) a_.edge_bias = b;
    else a_.edge_bias = (F(a_.edge_bias) + F(b)).v;
    return a_.edge_bias;
}

// Section 3.7 & 3.8: speed, pedals, drift/handbrake help, tactics (FUN_001C00C0).
void RivalAi::speed_and_pedals(const AiCarView& self, const AiCarView& opp, const GlobalCourseLine& road,
                               const AiLine& ai_line, const AiInfo& info, const OppRelation& g,
                               Prep& p, float bias, Work& out, AiOutput& full_out) {
    const auto avg_speed = [&](int i) {
        float sum = 0.0f;
        for (int d : {-4, -2, 0, 2, 4}) sum += static_cast<float>(ai_line.point(ai_line.point_index(i + d)).speed_kmh);
        return sum * 0.2f;
    };
    const int idx = self.course_idx;
    const float e_brk = self.engine_brake_scale;
    const float cruise = (F(e_brk) / (F(e_brk) + F(1.0f))).v;
    float v0 = (F(avg_speed(idx)) * (F(1.0f) - F(p.frac)) + F(avg_speed(idx + 2 * p.dir)) * F(p.frac)).v;
    if (v0 <= 10.0f) v0 = std::max(10.0f, avg_speed(idx + 4 * p.dir));
    const float V = (F(v0) * F(p.speed_factor)).v;
    p.target_speed = V;
    float limit = V;
    out.throttle = 0.0f;
    out.brake = 0.0f;

    bool early_return = false;
    if (p.before_brake && std::fabs(out.steer) < 0.1f) {
        const AiLine::Segment& seg = ai_line.segment(a_.seg);
        const int e = (p.rev ? seg.start : seg.end) - 2 * p.dir;
        float Vc = (F(p.speed_factor) * F(avg_speed(e)) * F(0.9f)).v;
        const float D = (F(std::fabs((1.0f - p.lat) + static_cast<float>(idx - e))) * F(2.5f) + F(2.5f)).v;
        if (p.drift) {
            Vc = (F(Vc) + F(10.0f)).v;
        } else {
            const int next = std::clamp(a_.seg + p.dir, 0, ai_line.segment_count() - 1);
            if (ai_line.effective_type(next, p.rev) != 3) {
                const float k = clampf(((std::fabs(ai_line.segment(next).angle_deg) - 30.0f) / 30.0f) * 0.3f + 0.7f, 0.0f, 1.0f);
                Vc = (F(Vc) * F(k)).v;
                limit = Vc;
            }
        }
        // GUESS: spec+0x108/+0x10C are OPEN; using brake_str_f / brake_str_r with preload spec+0x1D0/+0x2E0.
        const float a_force = std::fabs(((F(self.susp_preload_f) * F(self.brake_str_f) +
                                          F(self.susp_preload_r) * F(self.brake_str_r)) * F(1.5f)).v);
        const float v_frame = (F(self.speed_kmh) / F(3.6f) / F(60.0f)).v;
        const float tr = (v_frame > 1e-6f) ? (F(D) / F(v_frame)).v : 1e9f;
        const float decel = (self.total_mass > 1e-4f) ? (F(a_force) / F(self.total_mass)).v : 1.0f;
        const float tb = (((F(self.speed_kmh) - F(Vc)) / F(3.6f)) / F(decel) * F(60.0f) / F(0.5f)).v;
        const bool must = (tr < tb) && (self.speed_kmh > Vc + 2.0f) && (self.speed_kmh > limit);
        if (D > 20.0f) {
            if (must) {   // brake hard first, then only as much as the slowing needs
                p.target_speed = Vc;
                if (a_.brake == 0.0f) out.brake = 0.5f;
                else if ((self.speed_kmh - Vc) > (self.prev_speed_kmh - self.speed_kmh) * tr) out.brake = (F(a_.brake) + F((1.0f / 6.0f))).v;
                early_return = true;
            } else {
                limit = 1000.0f;
            }
        } else {
            if (must) {
                p.target_speed = Vc;
                out.throttle = 0.0f;
                if (static_cast<float>(seg.end - seg.start) * 2.5f > 5.0f && a_.brake == 0.0f) out.brake = 0.2f;
                early_return = true;
            } else if (self.speed_kmh > Vc) {
                p.target_speed = Vc;
                out.throttle = cruise;
                early_return = true;
            } else {
                limit = 1000.0f;
            }
        }
    }

    if (!early_return) {
        if (a_.pass_side == 1) {
            a_.pass_side = 0;
            out.throttle = 0.0f;
        } else if (self.speed_kmh > limit + 1.0f) {
            out.throttle = (F(a_.throttle) - F(0.1f)).v;
            out.brake = (F(a_.brake) + F(0.1f)).v;
        } else if (self.speed_kmh > limit * 0.95f) {
            out.throttle = cruise;
            out.brake = (F(a_.brake) - F(0.1f)).v;
        } else {
            out.throttle = (F(a_.throttle) + F(0.1f)).v;
            out.brake = (F(a_.brake) - F(0.1f)).v;
        }
        out.throttle = clampf(out.throttle, 0.0f, 1.0f);
        out.brake = clampf(out.brake, 0.0f, 1.0f);
    }

    // Section 3.8: after the pedals.
    out.throttle = clampf(out.throttle, 0.0f, 1.0f);
    if (a_.line_mode == 0 && !p.before_brake) {
        out.throttle = 1.0f;
        out.brake = 0.0f;
        out.aux = 0.0f;
    }
    if (a_.line_mode == 2) out.steer = (F(out.steer) + F(bias)).v;
    if (p.drift) drift_control(self, ai_line, info, p, out);
    else handbrake_help(self, cruise, out);
    const uint8_t eff = ai_line.effective_type(a_.seg, p.rev);
    if (a_.line_mode == 2) tactics(self, opp, info, g, p, (eff == 3 && out.brake == 0.0f), out, full_out);
    if (bias > 0.2f) {
        out.aux = 1.0f;
        out.throttle = 0.0f;
    }
    if (!(a_.flags & 0x1000u)) {
        float pa[3], pb[3];
        road.line(3, idx, pa);
        road.line(3, idx + p.dir, pb);
        float rx = pb[0] - pa[0], rz = pb[2] - pa[2];
        float tx = self.travel_dir[0], tz = self.travel_dir[2];
        norm_xz(rx, rz);
        norm_xz(tx, tz);
        const float h = dot_xz(rx, rz, tx, tz);
        if (h > kCos45) {
            if (eff == 2) {
                out.steer = clampf(out.steer, -0.05f, 1.0f);
                if (!p.drift) out.brake = 0.0f;
            } else if (eff == 1) {
                out.steer = clampf(out.steer, -1.0f, 0.05f);
                if (!p.drift) out.brake = 0.0f;
            }
        }
    }
    // FUN_001C4E10: forward only, brake = 0 past specific points on courses 14 and 17.
    if (!p.rev) {
        if (info.course == 14 && idx > road.global_index(2, 170)) out.brake = 0.0f;
        if (info.course == 17 && idx > road.global_index(0, 520)) out.brake = 0.0f;
    }
    if (info.course == 11) {
        const int gpts[2] = {road.global_index(3, 128), road.global_index(2, 190)};
        for (int gp : gpts) {
            const int lo = std::min(gp - 15 * p.dir, gp + 5 * p.dir);
            const int hi = std::max(gp - 15 * p.dir, gp + 5 * p.dir);
            if (idx > lo && idx < hi && self.speed_kmh > 150.0f) out.throttle = cruise;
        }
    }
    if (!self.wheel_grounded[2] && !self.wheel_grounded[3]) out.steer = 0.0f;
}

// Section 3.8: handbrake_help (FUN_001BFB70).
void RivalAi::handbrake_help(const AiCarView& self, float cruise, Work& out) const {
    if ((self.layout == 0u || (self.layout == 4u && self.tyre_front_64 > 0.6f)) && out.throttle <= cruise) {
        const float w = self.yaw_rate_deg;
        if ((out.steer > 0.0f && w > 0.2f) || (out.steer < 0.0f && w < -0.2f)) out.aux = 1.0f;
    }
}

// Section 3.8: drift_control (FUN_001BF7C0).
void RivalAi::drift_control(const AiCarView& self, const AiLine& ai_line, const AiInfo& info,
                            const Prep& p, Work& out) {
    if (a_.flags & 0x2000u) {
        a_.flags &= ~0x600u;
        return;
    }
    const float sa = std::fabs(self.slip_rad) * kRadToDeg;
    if (sa < 1.0f && (a_.flags & 0x600u)) a_.flags |= 0x2000u;
    if (self.speed_kmh > p.target_speed * 1.1f || (self.speed_kmh > p.target_speed * 0.9f && (a_.flags & 0x600u))) {
        const float R = self.wheel_load[1] + self.wheel_load[3];
        const float L = self.wheel_load[0] + self.wheel_load[2];
        const uint8_t eff = ai_line.effective_type(a_.seg, info.rev);
        if (!(a_.flags & 0x400u) && a_.steer < 0.0f && eff == 1) {
            out.steer *= 3.0f;
            out.throttle = 0.0f;
            out.brake = 1.0f;
            if (R * 2.0f < L || (R * 1.5f < L && (a_.flags & 0x200u)) || sa > 10.0f) {
                out.steer = -1.0f;
                out.aux = 1.0f;
                a_.flags |= 0x200u;
            }
        }
        if (!(a_.flags & 0x200u) && a_.steer > 0.0f && eff == 2) {
            out.steer *= 3.0f;
            out.throttle = 0.0f;
            out.brake = 1.0f;
            if (L * 2.0f < R || (L * 1.5f < R && (a_.flags & 0x400u)) || sa > 10.0f) {
                out.steer = 1.0f;
                out.aux = 1.0f;
                a_.flags |= 0x400u;
            }
        }
    } else if (a_.flags & 0x600u) {
        a_.flags |= 0x2000u;
    }
    out.aux = clampf(out.aux, a_.aux - 0.1f, a_.aux + 1.0f);
}

// Section 3.9: weave.
void RivalAi::weave(float lat, float& steer) {
    if (!(a_.flags & 0x100u)) {
        if (lat < 0.6f) {
            steer -= 0.1f;
        } else {
            steer += 0.1f;
            a_.flags |= 0x100u;
        }
    } else {
        if (lat > 0.4f) {
            steer += 0.1f;
        } else {
            steer -= 0.1f;
            a_.flags &= ~0x100u;
        }
    }
}

// Section 3.9: tactics and catch-up (FUN_001C09F0).
void RivalAi::tactics(const AiCarView& self, const AiCarView& opp, const AiInfo& info,
                      const OppRelation& g, const Prep& p, bool use_steer, Work& out, AiOutput& full_out) {
    float P = p.boost;
    const float cap = (F(1.3f) * F(P)).v;
    float mult = 1.0f;
    const uint32_t ab = a_.ability;
    const float gap = g.gap;

    if (g.flashed) a_.flashed_timer = 60;
    if (gap > 2.0f) {
        a_.timer_68 = 0;
        a_.flash_count = 0;
        a_.flags &= ~0x10u;
    }
    if (gap < -2.0f) {
        if (!(a_.flags & 0x10u)) {
            const int digit = std::abs(cvt_w((F(self.speed_kmh) * F(10.0f)).v)) % 10;
            a_.timer_68 = ((digit >> 1) + 1) * 60;
        }
        a_.flags |= 0x10u;
    }
    if (gap < -70.0f) a_.flags |= 0x800u;
    if (gap > -50.0f) a_.flags &= ~0x800u;
    if ((a_.flags & 0x800u) && info.hard == 0u) {
        mult = 1.3f;
        P = (F(P) * F(1.3f)).v;
    }
    if (a_.flags & 0xC0u) mult = (F(mult) * F(1.1f)).v;
    if ((a_.flags & 0x10u) && (ab & 0x2000u)) {
        const float k = (info.hard == 0u) ? 1.2f : 1.05f;
        mult = (F(mult) * F(k)).v;
        P = (F(P) * F(k)).v;
    }
    if (a_.timer_68 > 0 && (ab & 0x1000u)) out.throttle = (F(out.throttle) * F(0.8f)).v;
    if ((ab & 0x20000u) && info.night == 1 && gap >= -10.0f) {
        if (gap > 2.0f && !(self.light_flags & 1u)) out.buttons |= 0x4000u;
        else if (self.light_flags & 1u) out.buttons |= 0x4000u;
    }
    if ((ab & 0x8000u) && gap > 10.0f && use_steer) weave(self.lateral, out.steer);
    if ((ab & 0x10000u) && (g.state == 2 || g.state == 3) && use_steer) {
        const float s = clampf(((F(self.lateral) - F(opp.lateral)) * F(2.0f) * F(std::min(1.0f, gap + 0.5f))).v, -0.5f, 0.5f);
        out.steer = (F(out.steer) + F(s)).v;
    }
    if (g.behind_opp && gap < -10.0f) {
        if ((ab & 0x400u) && a_.flash_count < 3) out.buttons |= 0x100u;
        if (ab & 0x800u) out.buttons |= 0x100u;
    }
    if (a_.flashed_timer > 0) {
        if (ab & 0x40u) out.throttle = (F(out.throttle) * F(1.5f)).v;
        if (ab & 0x80u) {
            out.throttle = 1.0f;
            mult = (F(mult) * F(1.2f)).v;
        }
        if (ab & 0x100u) out.throttle = (F(out.throttle) * F(0.9f)).v;
        if (ab & 0x200u) out.throttle = (F(out.throttle) * F(0.5f)).v;
        if ((ab & 0x4000u) && use_steer) weave(self.lateral, out.steer);
    }
    full_out.set_multipliers = true;
    full_out.torque_mult = clampf(mult, 1.0f, 1.3f);
    full_out.grip_mult = (P < 0.8f) ? 0.8f : std::min(P, cap);
}

}  // namespace game
