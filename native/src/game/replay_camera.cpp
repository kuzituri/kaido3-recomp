#include "game/replay_camera.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace game {
namespace {

constexpr uint32_t kFilesVa = 0x394FB0;       // [course][direction]: file of the cameras along the road, -1 = none
constexpr uint32_t kMasksVa = 0x3D1B60;       // 38 rows {course, direction, -, -, u32 start entry[10], u32 goal entry[10]}
constexpr uint32_t kMaskRows = 38, kMaskRow = 0x54;
constexpr uint32_t kTocFixed = 0xC66, kTocShake = 0xC56;
constexpr double kWidth = 640.0, kFilm = 50.0;
constexpr uint32_t kRoll = 0x08, kFocal = 0x10, kEye = 0x18, kTarget = 0x78, kShake = 0x160;   // offsets of the channels
constexpr uint32_t kLastKey = 3;

uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
float f32(const uint8_t* p) {
    const uint32_t v = u32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}

void normalise(double v[3]) {
    const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0.0) for (int i = 0; i < 3; ++i) v[i] /= l;
}

}  // namespace

// {parts, cameras, keys, 0}, parts x {road point from, to, -, -, first camera}, cameras x 50 channels {type, value or first key},
// keys x {time, value before, value after, slope before, slope after, type: 0 step, 1 line, 2 curve, 3 last}.
bool ReplayCamera::File::parse(const std::vector<uint8_t>& d) {
    parts.clear();
    cams.clear();
    keys.clear();
    if (d.size() < 16) return false;
    const size_t np = u32(d.data()), nc = u32(d.data() + 4), nk = u32(d.data() + 8);
    if (np > 1024 || nc > 4096 || nk > 1000000 || 16 + 20 * np + 400 * nc + 24 * nk > d.size()) return false;
    const uint8_t* p = d.data() + 16;
    for (size_t i = 0; i < np; ++i, p += 20) parts.push_back({static_cast<int32_t>(u32(p)), static_cast<int32_t>(u32(p + 4)), u32(p + 16)});
    for (size_t i = 0; i < nc; ++i) {
        Camera c;
        for (Channel& ch : c) {
            ch.curve = p[0];
            ch.value = f32(p + 4);
            ch.key = u32(p + 4);
            if (ch.curve != 0 && ch.key >= nk) return false;
            p += 8;
        }
        cams.push_back(c);
    }
    for (size_t i = 0; i < nk; ++i, p += 24) keys.push_back({f32(p), f32(p + 4), f32(p + 8), f32(p + 12), f32(p + 16), u32(p + 20)});
    return !cams.empty() && (keys.empty() || keys.back().type == kLastKey);
}

// FUN_001CA740.
float ReplayCamera::File::value(uint32_t cam, uint32_t offset, float t) const {
    if (cam >= cams.size()) return 0.0f;
    const Channel& ch = cams[cam][offset / 8];
    if (ch.curve == 0) return ch.value;
    size_t last = ch.key + 1;
    while (last + 1 < keys.size() && keys[last].type != kLastKey) ++last;
    if (last >= keys.size()) return keys[ch.key].out;
    const float x = t * keys[last].t;
    size_t i = ch.key;
    while (i + 1 < last && keys[i + 1].t < x) ++i;
    const Key &a = keys[i], &b = keys[i + 1];
    const float d = b.t - a.t;
    if (a.type == 0 || d == 0.0f) return a.out;
    const float s = (x - a.t) / d;
    if (a.type == 1) return a.out * (1.0f - s) + b.in * s;
    const float s2 = s * s, s3 = s2 * s;
    return a.out * (2.0f * s3 - 3.0f * s2 + 1.0f) + a.slope_out * d * (s3 - 2.0f * s2 + s) + b.in * (3.0f * s2 - 2.0f * s3) + b.slope_in * d * (s3 - s2);
}

bool ReplayCamera::load(const IFileSource& game, const CourseInfo& ci, const GlobalCourseLine& road, std::string& err) {
    *this = ReplayCamera{};
    road_ = &road;
    dir_ = ci.sel.dir;
    line_idx_ = road.global_index(ci.start_section, ci.start_point) + (dir_ ? 3 : -3);
    goal_idx_ = road.global_index(ci.goal_section, ci.goal_point);
    BuildToc toc;
    std::vector<uint8_t> d;
    if (!toc.load(game, err)) return false;
    if (!toc.read_entry(game, kTocFixed, d, err) || !fixed_.parse(d) || fixed_.parts.size() < 3) {
        err = "replay cameras: start file: " + err;
        fixed_ = File{};
        return false;
    }
    if (!toc.read_entry(game, kTocShake, d, err) || !shake_.parse(d)) shake_ = File{};
    uint8_t b[kMaskRow];
    if (!cardb::elf_read(game, kFilesVa + 8u * static_cast<uint32_t>(ci.sel.course) + 4u * static_cast<uint32_t>(dir_ ? 1 : 0), b, 4, err)) return false;
    if (const uint32_t id = u32(b); id != 0xFFFFFFFFu && (!toc.read_entry(game, id, d, err) || !parts_.parse(d))) {
        parts_ = File{};
        err = "replay cameras: course file: " + err;
        return false;
    }
    for (uint32_t i = 0; i < kMaskRows; ++i) {
        if (!cardb::elf_read(game, kMasksVa + kMaskRow * i, b, kMaskRow, err)) return false;
        if (b[0] != ci.sel.course || b[1] != ci.sel.dir) continue;
        const auto mask = [&](int entry, size_t at) { return entry >= 0 && entry < 10 ? u32(b + at + 4 * static_cast<size_t>(entry)) & 15u : 15u; };
        start_mask_ = mask(ci.sel.start_entry, 4);
        end_mask_ = mask(ci.sel.goal_entry, 0x2C);
    }
    return true;
}

ReplayPick ReplayCamera::pick(uint32_t seed) const {
    uint32_t s = seed * 2654435769u + 1u;
    const auto next = [&s] {
        s = s * 1103515245u + 12345u;
        return s >> 16 & 0x7FFFu;
    };
    const auto allowed = [](int32_t i, uint32_t mask) {
        for (int k = 0; k < 4 && (mask >> i & 1u) == 0; ++k) i = (i + 1) & 3;
        return i;
    };
    ReplayPick p;
    p.line_up = static_cast<int32_t>(next() >> 13);
    p.end = allowed(static_cast<int32_t>(next() >> 13), end_mask_);
    p.start = allowed(static_cast<int32_t>(next() >> 13), start_mask_);
    if (seed % 3 == 1) p.parts[0] = p.parts[1] = 0xFFFFFFFFu;
    if (seed % 3 == 2)
        for (uint32_t& w : p.parts)
            for (int i = 0; i < 32; ++i) w |= (next() < 0x4000u ? 1u : 0u) << i;
    return p;
}

void ReplayCamera::reset(const ReplayPick& p) {
    pick_ = p;
    shot_ = ReplayShot{};
    have_car_ = false;
    part_ = -1;
}

int ReplayCamera::part_of(int idx) const {
    for (size_t i = 0; i < parts_.parts.size(); ++i) {
        const Part& p = parts_.parts[i];
        if ((p.from <= idx && idx < p.to) || (p.to < idx && idx <= p.from)) return static_cast<int>(i);
    }
    return -1;
}

void ReplayCamera::ride(const float pos[3], const float rot[9]) {
    std::copy(pos, pos + 3, car_pos_);
    std::copy(rot, rot + 9, car_rot_);
    have_car_ = true;
}

// FUN_00156910: Catmull-Rom through four points of the centre line, and the axes there.
ReplayCamera::Frame ReplayCamera::road_frame(int idx, double t) const {
    Frame fr{};
    float p[4][3], e1[2][3], e2[2][3];
    for (int k = 0; k < 4; ++k) road_->line(0, idx - 1 + k, p[k]);
    for (int k = 0; k < 2; ++k) {
        road_->line(1, idx + k, e1[k]);
        road_->line(2, idx + k, e2[k]);
    }
    const double t2 = t * t, t3 = t2 * t;
    double *along = fr.rot[0], *up = fr.rot[1], *across = fr.rot[2];
    for (int i = 0; i < 3; ++i) {
        fr.at[i] = 0.5 * (p[0][i] * (-t + 2 * t2 - t3) + p[1][i] * (2 - 5 * t2 + 3 * t3) + p[2][i] * (t + 4 * t2 - 3 * t3) + p[3][i] * (t3 - t2));
        along[i] = (p[2][i] - p[0][i]) * (1 - t) + (p[3][i] - p[1][i]) * t;
        across[i] = (e1[0][i] - e2[0][i]) * (1 - t) + (e1[1][i] - e2[1][i]) * t;
    }
    normalise(along);
    normalise(across);
    for (int i = 0; i < 3; ++i) up[i] = across[(i + 1) % 3] * along[(i + 2) % 3] - across[(i + 2) % 3] * along[(i + 1) % 3];
    if (up[1] < 0.0)
        for (int i = 0; i < 3; ++i) up[i] = -up[i], across[i] = -across[i];
    return fr;
}

// FUN_001C9A60 / FUN_001C91D0: a fixed point, one that moves with the car and one that hangs on the road, mixed by weights.
void ReplayCamera::point(const File& f, uint32_t cam, float t, uint32_t base, int fixed_idx, double out[3]) const {
    const auto offset = [&](uint32_t at, double v[3]) {   // metres along, up and across
        const double x = f.value(cam, at, t), y = f.value(cam, at + 8, t), z = f.value(cam, at + 16, t);
        v[0] = 10.0 * z;
        v[1] = 10.0 * y;
        v[2] = -10.0 * x;
    };
    for (int i = 0; i < 3; ++i) out[i] = 10.0 * f.value(cam, base + 8 * static_cast<uint32_t>(i), t);
    double v[3];
    if (const double w = f.value(cam, base + 0x30, t); w != 0.0 && fixed_idx < 0) {
        offset(base + 0x18, v);
        for (int i = 0; i < 3; ++i) out[i] = (1 - w) * out[i] + w * (car_pos_[i] + v[0] * car_rot_[i] + v[1] * car_rot_[3 + i] + v[2] * car_rot_[6 + i]);
    }
    if (const double w = f.value(cam, base + 0x50, t); w != 0.0) {
        offset(base + 0x38, v);
        const double at = f.value(cam, base + 0x58, t), whole = std::trunc(at);
        const Frame fr = road_frame(fixed_idx >= 0 ? fixed_idx : static_cast<int>(whole), at - whole);
        for (int i = 0; i < 3; ++i) out[i] = (1 - w) * out[i] + w * (fr.at[i] + v[0] * fr.rot[0][i] + v[1] * fr.rot[1][i] + v[2] * fr.rot[2][i]);
    }
    if (fixed_idx >= 0 && dir_ != 1) {   // half a turn about the start point
        float c[3];
        road_->line(0, fixed_idx, c);
        out[0] = 2.0 * c[0] - out[0];
        out[2] = 2.0 * c[2] - out[2];
    }
}

void ReplayCamera::shoot(const File& f, uint32_t cam, float t, int fixed_idx) {
    if (cam >= f.cams.size()) return;
    const float mm = f.value(cam, kFocal, t);
    if (mm <= 0.0f) return;
    point(f, cam, t, kEye, fixed_idx, shot_.eye);
    point(f, cam, t, kTarget, fixed_idx, shot_.target);
    shot_.roll = f.value(cam, kRoll, t) * 3.14159265358979323846 / 180.0;
    shot_.focal = kWidth * kFilm / mm;
    shot_.on = true;
}

// FUN_00136BC0: the target trembles, less with a long focal length.
void ReplayCamera::shake(float amount, int64_t c) {
    if (amount <= 0.0001f || shake_.cams.empty() || shake_.parts.empty()) return;
    const double wide = std::clamp((kWidth * kFilm / shot_.focal - 20.0) / 50.0, 0.0, 1.0), a = std::clamp((1.0 - wide) * amount, 0.0, 1.0);
    const float t = static_cast<float>(c % 300) / 300.0f;
    for (int i = 0; i < 3; ++i) {
        const uint32_t at = 0xB0 + 8 * static_cast<uint32_t>(i);
        shot_.target[i] += a * (shake_.value(shake_.parts[0].cam, at, t) - shake_.value(shake_.parts[0].cam, at, 0.0f));
    }
}

const ReplayShot& ReplayCamera::step(int64_t n, int64_t goal, const float pos[3], const float rot[9], int idx, float frac) {
    if (!have_car_) {
        std::copy(pos, pos + 3, car_pos_);
        std::copy(rot, rot + 9, car_rot_);
        have_car_ = true;
    }
    const int64_t m = n + 2, go = m - kLineUp - 1;   // the cameras run ahead of the countdown (SEEN rp2, rp6)
    if (goal >= 0) {
        shoot(fixed_, fixed_.parts[2].cam + static_cast<uint32_t>(pick_.end & 3), std::clamp(static_cast<float>(goal) / kEnd, 0.0f, 1.0f), goal_idx_);
    } else if (go < 0) {
        shoot(fixed_, fixed_.parts[0].cam + static_cast<uint32_t>(pick_.line_up & 3), std::clamp(static_cast<float>(m) / kLineUp, 0.0f, 1.0f), line_idx_);
    } else if (go < kStart || parts_.parts.empty()) {
        shoot(fixed_, fixed_.parts[1].cam + static_cast<uint32_t>(pick_.start & 3), std::clamp(static_cast<float>(go) / kStart, 0.0f, 1.0f), line_idx_);
    } else {
        part_ = part_of(idx);
        if (part_ >= 0) {
            const size_t i = static_cast<size_t>(part_);
            const Part& p = parts_.parts[i];
            const int lo = std::min(p.from, p.to), len = std::abs(p.to - p.from) + 1;
            const float t = std::clamp((static_cast<float>(idx - lo) + frac) / static_cast<float>(len), 0.0f, 1.0f);
            const uint32_t cam = p.cam + (i < 64 ? pick_.parts[i / 32] >> (i % 32) & 1u : 0u);
            shoot(parts_, cam, t, -1);
            shake(parts_.value(cam, kShake, t), go);
        }
    }
    std::copy(pos, pos + 3, car_pos_);
    std::copy(rot, rot + 9, car_rot_);
    return shot_;
}

}  // namespace game
