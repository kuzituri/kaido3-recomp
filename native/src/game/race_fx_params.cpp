#include "game/race_fx_params.h"

#include <cstring>

#include "formats/car_db.h"

namespace game {
namespace {

constexpr uint32_t kEmitterTable = 0x3CB570;
constexpr uint32_t kSkidDesc = 0x3CB550;
constexpr uint32_t kDescTable = 0x3CC700;   // {descriptor address, picture number} per particle type
constexpr uint32_t kFlameTable = 0x3CF0E0;  // the same layout, the two particles of the exhaust flame
constexpr size_t kMaxKeys = 16;

RaceFxParams g_fx;

template <typename T>
T at(const uint8_t* p, size_t off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}

bool read_curve(const IFileSource& game, uint32_t va, bool integer, std::vector<FxKey>& out, std::string& err) {
    out.clear();
    if (va == 0) return true;   // no curve (type 3)
    for (size_t i = 0; i < kMaxKeys; ++i) {
        uint8_t b[8];
        if (!cardb::elf_read(game, va + static_cast<uint32_t>(8 * i), b, sizeof b, err)) return false;
        const float t = at<float>(b, 0);
        if (t < 0.0f) break;
        out.push_back({t, integer ? static_cast<float>(at<int32_t>(b, 4)) : at<float>(b, 4)});
    }
    if (out.empty()) err = "race effects: empty curve";
    return !out.empty();
}

bool read_desc(const IFileSource& game, uint32_t table, uint32_t type, FxDesc& d, std::string& err) {
    uint8_t e[4], b[0xD0];
    if (!cardb::elf_read(game, table + 8 * type, e, sizeof e, err)) return false;
    if (!cardb::elf_read(game, at<uint32_t>(e, 0), b, sizeof b, err)) return false;
    d.mass = at<float>(b, 0x04);
    d.mass_var = at<float>(b, 0x08);
    d.size0 = at<float>(b, 0x0C);
    d.size_var = at<float>(b, 0x10);
    d.spin = static_cast<float>(b[0x15]);
    for (int i = 0; i < 3; ++i) d.col[i] = at<float>(b, 0x18 + 4 * i);
    for (int i = 0; i < 3; ++i) d.fall[i] = b[0x9C] ? at<float>(b, 0x40 + 4 * i) * at<float>(b, 0x4C) : 0.0f;
    d.lift = b[0xA0] ? at<float>(b, 0x64) : 0.0f;
    d.drag = b[0xA8] != 0;
    d.lift_scale = at<float>(b, 0x6C);
    d.cone = at<float>(b, 0x7C);
    d.cone_var = at<float>(b, 0x80);
    d.speed = at<float>(b, 0x84);
    d.speed_var = at<float>(b, 0x88);
    d.box = b[0x70] ? at<float>(b, 0x8C) : 0.0f;   // +0x70 selects the spawn function: 0 = from a point
    d.ring = b[0x70] == 2;
    d.life = at<float>(b, 0x94);
    d.life_var = at<float>(b, 0x98);
    d.upright = (at<uint16_t>(b, 0xC8) & 0x20) != 0;
    d.opaque = at<uint16_t>(b, 0xCA) == 2;
    d.additive = (at<uint16_t>(b, 0xCA) & 4) != 0;
    return read_curve(game, at<uint32_t>(b, 0xBC), true, d.alpha, err) && read_curve(game, at<uint32_t>(b, 0xC0), false, d.size, err);
}

}  // namespace

const RaceFxParams& race_fx() { return g_fx; }

bool load_race_fx(const IFileSource& game, std::string& err) {
    if (g_fx.loaded) return true;
    RaceFxParams p;
    uint8_t e[0xB0], s[0x14];
    if (!cardb::elf_read(game, kEmitterTable, e, sizeof e, err) || !cardb::elf_read(game, kSkidDesc, s, sizeof s, err)) return false;
    p.rate_base = at<float>(e, 0x08);
    p.rate_slip = at<float>(e, 0x0C);
    p.smoke_scale = at<float>(e, 0x10);
    p.slip_min_kmh = at<float>(e, 0x14);
    p.dirt_rate = at<float>(e, 0x18);
    p.dirt_left_rate = at<float>(e, 0x1C);
    p.dirt_scale = at<float>(e, 0x2C);
    p.wet_rate = at<float>(e, 0x44);
    p.wet_scale = at<float>(e, 0x50);
    p.w_dirt_rate = at<float>(e, 0x30);
    p.w_dirt_left_rate = at<float>(e, 0x34);
    p.w_dirt_scale = at<float>(e, 0x40);
    p.w_wet_rate = at<float>(e, 0x54);
    p.w_wet_scale = at<float>(e, 0x60);
    p.w_road_rate = at<float>(e, 0x7C);
    p.w_road_scale = at<float>(e, 0x84);
    p.w_slip_min_kmh = at<float>(e, 0x88);
    p.leaf_rate = at<float>(e, 0x64);
    p.leaf_lo = at<float>(e, 0x68);
    p.leaf_hi = at<float>(e, 0x6C);
    p.petal_rate = at<float>(e, 0x70);
    p.petal_lo = at<float>(e, 0x74);
    p.petal_hi = at<float>(e, 0x78);
    p.skid_nodes = at<uint32_t>(e, 0x94);
    p.skid_slip_kmh = at<float>(e, 0x98);
    p.skid_frames_min = at<int32_t>(e, 0x9C);
    p.skid_frames_max = at<int32_t>(e, 0xA0);
    p.skid_life = at<int32_t>(s, 0x00);
    p.skid_width = at<float>(s, 0x04);
    p.skid_alpha = at<float>(s, 0x08);
    p.skid_fade = at<int32_t>(s, 0x0C);
    p.skid_far = at<float>(s, 0x10);
    for (int t = 0; t < RaceFxParams::kTypes; ++t)
        if (!read_desc(game, kDescTable, static_cast<uint32_t>(t), p.type[t], err)) return false;
    if (!read_desc(game, kFlameTable, 0, p.flame[0], err) || !read_desc(game, kFlameTable, 1, p.flame[1], err))
        return false;
    p.loaded = true;
    g_fx = p;
    return true;
}

}  // namespace game
