#include "game/gymkhana.h"

#include <algorithm>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/day_internal.h"

namespace game {
namespace {

constexpr int32_t kCpCap = 999999999;
constexpr int32_t kCExpCap = 9999;
constexpr size_t kHistoryOff = 0x1C;
constexpr size_t kLevelFlagsOff = 0xC88;
constexpr size_t kSysCExpOff = 0xD0B4;
constexpr size_t kSysGymCaCleared = 0xD05C;
constexpr size_t kSysGymTaCleared = 0xD088;

uint16_t rd_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
int16_t rd_s16(const uint8_t* p) { return static_cast<int16_t>(rd_u16(p)); }
uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
int32_t rd_s32(const uint8_t* p) { return static_cast<int32_t>(rd_u32(p)); }

void add_s32(day_impl::Sys& s, size_t off, int32_t v) {
    s.w32(off, static_cast<uint32_t>(s.s32(off) + v));
}

// 2D cross product F(u, v) = u.z * v.x - u.x * v.z (FUN_001B8620).
float cross_zx(float ux, float uz, float vx, float vz) {
    return uz * vx - ux * vz;
}

}  // namespace

bool GymkhanaTable::load(const IFileSource& game, std::string& err) {
    loaded_ = false;
    BuildToc toc;
    if (!toc.load(game, err)) return false;

    // TA table: TOC 3103, 50 x 0x2C (FUN_0031F880).
    std::vector<uint8_t> ta_raw;
    if (!toc.read_entry(game, kTocTa, ta_raw, err)) return false;
    if (ta_raw.size() < static_cast<size_t>(kRecords) * kTaBytes) {
        err = "gymkhana TA table TOC 3103 truncated";
        return false;
    }
    for (int i = 0; i < kRecords; ++i) {
        const uint8_t* p = ta_raw.data() + static_cast<size_t>(i) * kTaBytes;
        GymkhanaTaRecord rec;
        for (int k = 0; k < 5; ++k) rec.targets[static_cast<size_t>(k)] = rd_u32(p + 0x00 + 4 * k);
        for (int k = 0; k < 5; ++k) rec.prizes[static_cast<size_t>(k)] = rd_u32(p + 0x14 + 4 * k);
        rec.c_exp = rd_u32(p + 0x28);
        ta_[static_cast<size_t>(i)] = rec;
    }

    // CA table: TOC 3104, 50 x 0x30 (FUN_0031F850).
    std::vector<uint8_t> ca_raw;
    if (!toc.read_entry(game, kTocCa, ca_raw, err)) return false;
    if (ca_raw.size() < static_cast<size_t>(kRecords) * kCaBytes) {
        err = "gymkhana CA table TOC 3104 truncated";
        return false;
    }
    for (int i = 0; i < kRecords; ++i) {
        const uint8_t* p = ca_raw.data() + static_cast<size_t>(i) * kCaBytes;
        GymkhanaCaRecord rec;
        rec.limit_frames = rd_u32(p + 0x00);
        for (int k = 0; k < 5; ++k) rec.targets[static_cast<size_t>(k)] = rd_u32(p + 0x04 + 4 * k);
        for (int k = 0; k < 5; ++k) rec.prizes[static_cast<size_t>(k)] = rd_u32(p + 0x18 + 4 * k);
        rec.c_exp = rd_u32(p + 0x2C);
        ca_[static_cast<size_t>(i)] = rec;
    }

    // Gates table: TOC 19239.
    std::vector<uint8_t> gate_raw;
    if (!toc.read_entry(game, kTocGates, gate_raw, err)) return false;
    if (gate_raw.size() < 4) {
        err = "gymkhana gates table TOC 19239 truncated";
        return false;
    }
    const uint32_t lv_count = rd_u32(gate_raw.data());
    if (gate_raw.size() < 4 + 4 * static_cast<size_t>(lv_count)) {
        err = "gymkhana gates table offsets truncated";
        return false;
    }
    levels_.clear();
    levels_.reserve(lv_count);
    for (uint32_t l = 0; l < lv_count; ++l) {
        const uint32_t off = rd_u32(gate_raw.data() + 4 + 4 * l);
        GymkhanaLevel lv;
        if (static_cast<size_t>(off) + 8 <= gate_raw.size()) {
            const uint32_t ng = rd_u32(gate_raw.data() + off);
            lv.cone_mask = rd_u32(gate_raw.data() + off + 4);
            lv.gates.reserve(ng);
            for (uint32_t g = 0; g < ng; ++g) {
                const size_t go = static_cast<size_t>(off) + 8 + 4 * g;
                if (go + 4 > gate_raw.size()) break;
                lv.gates.push_back({rd_s16(gate_raw.data() + go), rd_s16(gate_raw.data() + go + 2)});
            }
        }
        levels_.push_back(std::move(lv));
    }

    // Sponsor table: TOC 3126, 40 x 0x28 (FUN_0031F910).
    std::vector<uint8_t> sp_raw;
    if (!toc.read_entry(game, kTocSponsor, sp_raw, err)) return false;
    if (sp_raw.size() < static_cast<size_t>(kSponsors) * kSponsorBytes) {
        err = "sponsor table TOC 3126 truncated";
        return false;
    }
    for (int i = 0; i < kSponsors; ++i) {
        const uint8_t* p = sp_raw.data() + static_cast<size_t>(i) * kSponsorBytes;
        SponsorRecord sr;
        for (int k = 0; k < 6; ++k) sr.values[k] = rd_s32(p + 0x08 + 4 * k);
        sr.id = rd_s16(p + 0x24);
        sponsors_[static_cast<size_t>(i)] = sr;
    }

    // ELF slot class table (0x3DDBC0, s32[16]) and gymkhana multipliers (0x3B1EA0, f32[10]).
    if (!cardb::elf_read(game, 0x3DDBC0u, reinterpret_cast<uint8_t*>(slot_class_.data()),
                         static_cast<uint32_t>(slot_class_.size() * sizeof(int32_t)), err)) {
        return false;
    }
    if (!cardb::elf_read(game, 0x3B1EA0u, reinterpret_cast<uint8_t*>(gym_mult_.data()),
                         static_cast<uint32_t>(gym_mult_.size() * sizeof(float)), err)) {
        return false;
    }
    // Optional fallback gate bytes (ELF 0x3B1FC0 / 0x3B1FB8).
    uint8_t fb[4] = {};
    if (cardb::elf_read(game, 0x3B1FB8u, fb, 4, err)) {
        fallback_gates_[0] = rd_s16(fb);
    }
    if (cardb::elf_read(game, 0x3B1FC0u, fb, 4, err)) {
        fallback_gates_[1] = rd_s16(fb);
    }
    err.clear();

    loaded_ = true;
    return true;
}

const GymkhanaTaRecord& GymkhanaTable::ta(int level, int course) const {
    const int idx = std::clamp(level, 0, kLevels - 1) * kGroups + gymkhana_course_group(course);
    return ta_[static_cast<size_t>(idx)];
}

const GymkhanaCaRecord& GymkhanaTable::ca(int level, int course) const {
    const int idx = std::clamp(level, 0, kLevels - 1) * kGroups + gymkhana_course_group(course);
    return ca_[static_cast<size_t>(idx)];
}

const GymkhanaLevel& GymkhanaTable::level(int l) const {
    static const GymkhanaLevel kEmpty{};
    if (levels_.empty()) return kEmpty;
    return levels_[static_cast<size_t>(std::clamp(l, 0, static_cast<int>(levels_.size()) - 1))];
}

CategoryEvent GymkhanaTable::make_event(int course, int level, bool is_ca) const {
    CategoryEvent ev;
    ev.course = static_cast<uint8_t>(std::clamp(course, 0, 10));
    ev.table = 3;
    ev.kind = is_ca ? 8u : 7u;
    if (is_ca) {
        const GymkhanaCaRecord& r = ca(level, course);
        ev.ca_limit_frames = r.limit_frames;
        ev.targets = r.targets;
        ev.prizes = r.prizes;
        ev.c_exp = r.c_exp;
    } else {
        const GymkhanaTaRecord& r = ta(level, course);
        ev.ca_limit_frames = r.targets[0];
        ev.targets = r.targets;
        ev.prizes = r.prizes;
        ev.c_exp = r.c_exp;
    }
    return ev;
}

int32_t GymkhanaTable::sponsor_sum(const uint8_t* car_rec) const {
    if (!loaded_ || !car_rec) return 0;
    int32_t sum = 0;
    for (int slot = 0; slot < 16; ++slot) {
        const int8_t id = static_cast<int8_t>(car_rec[0x6C + slot]);
        if (id < 0) continue;
        const int cls = std::clamp(slot_class_[static_cast<size_t>(slot)], 0, 5);
        for (const SponsorRecord& sr : sponsors_) {
            if (sr.id == id) {
                sum += sr.values[cls];
                break;
            }
        }
    }
    return sum;
}

int32_t GymkhanaTable::sponsor_bonus(const uint8_t* car_rec, int cat_table, int gym_level) const {
    const int32_t sum = sponsor_sum(car_rec);
    if (sum == 0) return 0;
    if (cat_table == 0) return sum;
    if (cat_table == 1) return sum * 2;
    if (cat_table == 2) return sum * 3;
    if (cat_table == 3) {
        const int idx = std::clamp(gym_level, 0, 9);
        return static_cast<int32_t>(static_cast<float>(sum) * gym_mult_[static_cast<size_t>(idx)]);
    }
    return 0;
}

bool GymkhanaTable::cleared(const saveio::SaveData& save, int course, int level, bool is_ca) {
    if (!save.usable() || course < 0 || course > 10 || level < 0 || level >= 32) return false;
    const size_t off = (is_ca ? kSysGymCaCleared : kSysGymTaCleared) + 4u * static_cast<size_t>(course);
    return ((save.u32(off) >> level) & 1u) != 0;
}

void GymkhanaRun::reset(const std::vector<GymkhanaGate>& gates,
                        const std::vector<std::array<float, 3>>& grid,
                        float start_x, float start_z) {
    gates_ = gates;
    grid_xz_.clear();
    grid_xz_.reserve(grid.size());
    for (const auto& p : grid) grid_xz_.push_back({p[0], p[2]});
    hist_x_[0] = hist_x_[1] = start_x;
    hist_z_[0] = hist_z_[1] = start_z;
    next_ = 0;
}

void GymkhanaRun::clear() {
    gates_.clear();
    grid_xz_.clear();
    hist_x_[0] = hist_x_[1] = 0.0f;
    hist_z_[0] = hist_z_[1] = 0.0f;
    next_ = 0;
}

bool GymkhanaRun::current_gate(int& a, int& b) const {
    if (next_ < 0 || next_ >= count()) return false;
    a = gates_[static_cast<size_t>(next_)].a;
    b = gates_[static_cast<size_t>(next_)].b;
    return true;
}

bool GymkhanaRun::tick(float x, float z) {
    // History shift register: Q = car (x, z) two ticks before.
    const float qx = hist_x_[1];
    const float qz = hist_z_[1];
    hist_x_[1] = hist_x_[0];
    hist_z_[1] = hist_z_[0];
    hist_x_[0] = x;
    hist_z_[0] = z;

    if (finished() || !active()) return finished();
    if (x == qx && z == qz) return false;

    const GymkhanaGate& g = gates_[static_cast<size_t>(next_)];
    if (g.a < 0 || g.b < 0 ||
        static_cast<size_t>(g.a) >= grid_xz_.size() ||
        static_cast<size_t>(g.b) >= grid_xz_.size()) {
        return false;
    }
    const auto& pt_a = grid_xz_[static_cast<size_t>(g.a)];
    const auto& pt_b = grid_xz_[static_cast<size_t>(g.b)];
    const float ax = pt_a[0], az = pt_a[1];
    const float bx = pt_b[0], bz = pt_b[1];

    const float bax = bx - ax, baz = bz - az;
    const float f_p = cross_zx(bax, baz, x - ax, z - az);
    const float f_q = cross_zx(bax, baz, qx - ax, qz - az);
    if (f_p >= 0.0f && f_q <= 0.0f) {
        const float pqx = x - qx, pqz = z - qz;
        const float s_a = cross_zx(pqx, pqz, ax - qx, az - qz);
        const float s_b = cross_zx(pqx, pqz, bx - qx, bz - qz);
        if ((s_a >= 0.0f && s_b <= 0.0f) || (s_a <= 0.0f && s_b >= 0.0f)) {
            ++next_;
        }
    }
    return finished();
}

CategoryAward gymkhana_apply_award(saveio::SaveData& save, const CategoryTable& cat_table,
                                   const CategoryEvent& ev, int course, int level, bool is_ca,
                                   int rnk, int32_t sponsor_bonus) {
    CategoryAward res;
    if (!save.usable()) return res;
    day_impl::Sys s(save.sys);

    // Statistics counters (table 3; none for retire).
    if (rnk >= 0 && rnk <= 5) {
        const size_t bucket = rnk == 0 ? 0u : (rnk <= 4 ? 4u : 8u);
        const size_t base = kHistoryOff + 3u * 0xCu + bucket;
        add_s32(s, base + 0xCu, 1);
        add_s32(s, base + 0xBB0u, 1);
        add_s32(s, base + 0xB74u, 1);
    }

    // C-EXP: only for 1ST, cap 9999 (all gymkhana records are 0).
    const int lv_before = cat_table.loaded() ? cat_table.class_level(s.s32(kSysCExpOff)) : 0;
    if (rnk == 0) {
        const int32_t cur = s.s32(kSysCExpOff);
        const int32_t nxt = std::min(kCExpCap, cur + static_cast<int32_t>(ev.c_exp));
        res.c_exp_added = nxt - cur;
        s.w32(kSysCExpOff, static_cast<uint32_t>(nxt));
    }
    const int lv_after = cat_table.loaded() ? cat_table.class_level(s.s32(kSysCExpOff)) : 0;
    res.new_level = lv_after;
    if (lv_after > lv_before) {
        res.level_up = true;
        day_impl::event_push(s, 1, static_cast<uint32_t>(lv_after), 0, 0, 0, 0, 0);
    }

    // Fans: gain table 3 = 0; 1ST gives +1 only if level-failed bit is set.
    if (rnk == 0) {
        const size_t lf = kLevelFlagsOff + 4u * static_cast<size_t>(day_impl::current_level(s));
        if ((s.u32(lf) & 3u) != 0) {
            add_s32(s, 0xC30, 1);
            add_s32(s, 0xD6C, 1);
        }
        const bool was_cleared = GymkhanaTable::cleared(save, course, level, is_ca);
        if (!was_cleared) res.first_clear = true;
        const size_t clr_off = (is_ca ? kSysGymCaCleared : kSysGymTaCleared) + 4u * static_cast<size_t>(course);
        s.set_bit(clr_off, level);
    }

    // CP: every time (prize of rank, 5 -> 1, 6 -> 0) + sponsor bonus (1ST only).
    int32_t cp_prize = 0;
    if (rnk >= 0 && rnk <= 4) cp_prize = static_cast<int32_t>(ev.prizes[static_cast<size_t>(rnk)]);
    else if (rnk == 5) cp_prize = 1;
    const int32_t bonus = (rnk == 0) ? sponsor_bonus : 0;
    res.cp_prize = cp_prize;
    res.sponsor_bonus = bonus;
    res.total_cp = cp_prize + bonus;
    if (res.total_cp > 0) {
        s.w32(0xD70, static_cast<uint32_t>(std::min(kCpCap, s.s32(0xD70) + res.total_cp)));
        add_s32(s, 0xC24, res.total_cp);
        add_s32(s, 0xC28, res.total_cp);
        add_s32(s, 0xC78, res.total_cp);
        add_s32(s, 0xC78, res.total_cp);
    }

    return res;
}

bool gymkhana_arrow_yaw(int a, int b, float& yaw_deg) {
    if (a == b || (a == 20 && b == 21)) return false;
    if (b - a == 1) yaw_deg = 90.0f;
    else if (a - b == 1) yaw_deg = -90.0f;
    else if (a < b) yaw_deg = 0.0f;
    else yaw_deg = 180.0f;
    return true;
}

}  // namespace game
