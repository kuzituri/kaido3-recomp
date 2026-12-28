#include "game/ghost_run.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace game {
namespace {
uint32_t u32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | static_cast<uint32_t>(p[3]) << 24; }
int16_t s16(const uint8_t* p) { return static_cast<int16_t>(p[0] | p[1] << 8); }
float f32(const uint8_t* p) {
    const uint32_t v = u32(p);
    float f;
    std::memcpy(&f, &v, 4);
    return f;
}
}  // namespace

// Table 0x3D71B0 (FUN_0023C120): {file, file of the easier run} per rival. File: {offset of the controls, ..race request..};
// controls {n, n x {channel, 64 values, 64 lengths}}, room for 512; then {frames, a record of 0x70 bytes for every 10 frames}:
// place, 5 x 3 steps in mm, 5 x 3 s16 (not identified), 5 x quaternion.
bool GhostRun::load(const IFileSource& game, int rival_id, bool easier, std::string& err) {
    frames_ = 0;
    poses_.clear();
    for (auto& c : ch_) c.clear();
    if (rival_id < 0 || rival_id >= 0x15C) return false;
    uint8_t row[8];
    if (!cardb::elf_read(game, 0x3D71B0u + 8u * static_cast<uint32_t>(rival_id), row, 8, err)) return false;
    const uint32_t file = u32(row + (easier ? 4 : 0));
    if (file == 0 || file == 0xFFFFFFFFu) return false;
    BuildToc toc;
    std::vector<uint8_t> d;
    if (!toc.load(game, err) || !toc.read_entry(game, file, d, err)) return false;
    const size_t at = d.size() >= 4 ? u32(d.data()) : d.size();
    constexpr size_t kRoom = 4 + 512 * 0x84;
    // The place records follow the controls after 12 bytes that hold nothing known.
    const size_t places = at + kRoom + 12;
    if (at > d.size() || places + 4 > d.size() || u32(d.data() + at) > 512) {
        err = "ghost: unexpected recording";
        return false;
    }
    const uint32_t recs = u32(d.data() + at);
    for (uint32_t i = 0; i < recs; ++i) {
        const uint8_t* r = d.data() + at + 4 + 0x84 * static_cast<size_t>(i);
        const uint32_t c = u32(r);
        if (c >= ch_.size()) continue;
        for (int k = 0; k < 64; ++k) ch_[c].insert(ch_[c].end(), r[0x44 + k], r[4 + k]);
    }
    const uint32_t frames = u32(d.data() + places);
    const size_t keys = static_cast<size_t>(frames) / 10;
    if (keys == 0 || places + 4 + 0x70 * keys > d.size()) {
        err = "ghost: unexpected places in the recording";
        return false;
    }
    for (size_t k = 0; k < keys; ++k) {
        const uint8_t* r = d.data() + places + 4 + 0x70 * k;
        for (int j = 0; j < 5; ++j) {
            Pose p{};
            for (int a = 0; a < 3; ++a) p.pos[a] = static_cast<double>(f32(r + 4 * a)) + 0.001 * s16(r + 12 + 6 * j + 2 * a);
            double n = 0.0;
            for (int a = 0; a < 4; ++a) {
                p.q[a] = s16(r + 0x48 + 8 * j + 2 * a);
                n += p.q[a] * p.q[a];
            }
            n = std::sqrt(std::max(n, 1.0));
            for (double& v : p.q) v /= n;
            poses_.push_back(p);
        }
    }
    frames_ = static_cast<int>(poses_.size()) * 2 - 1;
    return true;
}

GhostRun::Pose GhostRun::pose(int frame) const {
    const int f = std::clamp(frame, 0, frames_ - 1);
    Pose p = poses_[static_cast<size_t>(f / 2)];
    if (f % 2 == 0) return p;
    const Pose& b = poses_[static_cast<size_t>(f / 2) + 1];
    double dot = 0.0, n = 0.0;
    for (int a = 0; a < 4; ++a) dot += p.q[a] * b.q[a];
    for (int a = 0; a < 4; ++a) {
        p.q[a] += dot < 0.0 ? -b.q[a] : b.q[a];
        n += p.q[a] * p.q[a];
    }
    for (double& v : p.q) v /= std::sqrt(n);
    for (int a = 0; a < 3; ++a) p.pos[a] = 0.5 * (p.pos[a] + b.pos[a]);
    return p;
}

CarInput GhostRun::input(int frame) const {
    const auto at = [&](int c) -> int {
        const auto& v = ch_[static_cast<size_t>(c)];
        return frame >= 0 && static_cast<size_t>(frame) < v.size() ? v[static_cast<size_t>(frame)] : c == 3 ? 128 : 0;
    };
    CarInput in;
    in.throttle = static_cast<float>(at(0)) / 255.0f;
    in.brake = frame >= frames_ ? 1.0f : static_cast<float>(at(1)) / 255.0f;
    in.handbrake = static_cast<float>(at(2)) / 255.0f;
    in.steer = std::clamp(static_cast<float>(128 - at(3)) / 127.0f, -1.0f, 1.0f);
    in.automatic = true;
    in.steer_type = 2;
    return in;
}

void GhostRun::place(int frame, CarPhysics& car) const {
    const auto rows = [](const Pose& p) {
        return ee::quat_to_matrix({static_cast<float>(p.q[0]), static_cast<float>(p.q[1]), static_cast<float>(p.q[2]), static_cast<float>(p.q[3])});
    };
    const Pose now = pose(frame), a = pose(frame - 1), b = pose(frame + 1);
    const ee::M3 rot = rows(now), ra = rows(a), rb = rows(b);
    const CarSpec& sp = car.spec();
    CarPhysicsState& st = car.state_mut();
    float before[3];   // centre of mass one frame before and after: its speed
    float after[3];
    float r9[9], a9[9], b9[9];
    for (int i = 0; i < 3; ++i) {
        ee::store3(r9 + 3 * i, rot.r[i]);
        ee::store3(a9 + 3 * i, ra.r[i]);
        ee::store3(b9 + 3 * i, rb.r[i]);
    }
    for (int i = 0; i < 3; ++i) {
        st.pos[i] = now.pos[i] + static_cast<double>(sp.com_x) * r9[i] + static_cast<double>(sp.com_y) * r9[3 + i];
        before[i] = sp.com_x * a9[i] + sp.com_y * a9[3 + i];
        after[i] = sp.com_x * b9[i] + sp.com_y * b9[3 + i];
        st.vel[i] = static_cast<float>((b.pos[i] - a.pos[i]) + (after[i] - before[i])) * 30.0f;
        st.vel_avg[i] = st.vel[i];
        st.lin_mom[i] = st.vel[i] * sp.total_mass;
    }
    st.placed = false;
    std::memcpy(st.rot, r9, sizeof r9);
    for (int i = 0; i < 4; ++i) st.quat[i] = static_cast<float>(now.q[i]);
    std::memcpy(st.forward, r9, sizeof st.forward);
    ee::V3 om = {}, mom = {};
    for (int i = 0; i < 3; ++i) {   // turning speed: half the sum of row x change of the row
        const ee::V3 d = ee::scale(ee::sub(rb.r[i], ra.r[i]), ee::F(30.0f));
        om = ee::add(om, ee::scale(ee::cross(rot.r[i], d), ee::F(0.5f)));
    }
    for (int i = 0; i < 3; ++i) mom = ee::add(mom, ee::scale(rot.r[i], ee::F(sp.body_inertia[i]) * ee::dot(rot.r[i], om)));
    ee::store3(st.omega, om);
    ee::store3(st.ang_mom, mom);
    st.speed_ms = std::sqrt(st.vel[0] * st.vel[0] + st.vel[1] * st.vel[1] + st.vel[2] * st.vel[2]);
}

}  // namespace game
