#include "game/category.h"

#include <algorithm>
#include <array>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/day_internal.h"
#include "platform/log.h"

namespace game {
namespace {

constexpr int32_t kCpCap = 999999999;
constexpr int32_t kCExpCap = 9999;
constexpr size_t kHistoryOff = 0x1C;
constexpr size_t kLevelFlagsOff = 0xC88;
constexpr size_t kSysCExpOff = 0xD0B4;
constexpr size_t kSysOpenOff[3] = {0, 0xD044, 0xD048};
constexpr size_t kSysClearedOff[3] = {0xD04C, 0xD054, 0xD058};
constexpr int32_t kFanDelta[3] = {1, 5, 10};

uint16_t rd_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
int16_t rd_s16(const uint8_t* p) { return static_cast<int16_t>(rd_u16(p)); }
uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

void add_s32(day_impl::Sys& s, size_t off, int32_t v) {
    s.w32(off, static_cast<uint32_t>(s.s32(off) + v));
}

bool in_set_id(uint16_t car_id, uint8_t value) {
    if (value == 0) {
        return car_id == 142 || (car_id >= 147 && car_id <= 150) || car_id == 152 || car_id == 154;
    }
    if (value == 1) {
        return car_id == 141 || (car_id >= 143 && car_id <= 146) || car_id == 151 || car_id == 153;
    }
    if (value == 2) return car_id >= 82 && car_id <= 93;
    if (value == 3) return car_id >= 96 && car_id <= 100;
    return true;
}

bool eval_single_cond(const CategoryCond& c, const uint8_t* car_rec, const uint8_t* db,
                      uint16_t car_id, const CategoryCarMetrics* metrics) {
    const uint8_t maker = db[0x2F5];
    const bool is_rival = car_rec && car_rec[0xC4] == 3;
    const bool is_special = maker == 0x11;
    // category_race.md 4: rival car passes only types 0 and 7; special maker 0x11 passes only 0 and 4.
    if (is_rival) return c.type == 0 || c.type == 7;
    if (is_special && c.type != 0 && c.type != 4) return false;

    const bool is_rotary = db[0x2C4] == 7;
    static uint32_t logged_missing_mask = 0;
    auto log_once = [&](uint8_t type, const char* why) {
        if (type < 32 && (logged_missing_mask & (1u << type)) == 0) {
            logged_missing_mask |= (1u << type);
            log_info("category: entry cond type %u skipped (%s), returning true", static_cast<unsigned>(type), why);
        }
    };

    switch (c.type) {
    case 0:
        return true;
    case 1: {
        const bool turbo = db[0x2C5] != 0 || (car_rec && car_rec[0x11] == 1);
        return (turbo ? 1 : 0) == c.value;
    }
    case 2:
        return db[0x2F6] == c.value;
    case 3: {
        const uint8_t eng = db[0x2C4];
        if (c.value == 0) return eng < 3;
        if (c.value == 1) return eng == 5 || eng == 6;
        if (c.value == 2) return eng == 3 || eng == 4;
        if (c.value == 3) return eng == 7;
        return true;
    }
    case 4:
        return maker == c.value;
    case 5: {
        if (!metrics || !metrics->valid) {
            log_once(5, "car weight not supplied");
            return true;
        }
        if (c.value == 0) return metrics->weight_kg < 1000;
        if (c.value == 1) return metrics->weight_kg >= 1000 && metrics->weight_kg < 1500;
        if (c.value == 2) return metrics->weight_kg >= 1500;
        return true;
    }
    case 6:
        return in_set_id(car_id, c.value);
    case 7:
        return is_rival;
    case 8: {
        const int32_t cc = static_cast<int32_t>(rd_u32(db + 0x288));
        if (c.value == 0) return cc < 1000 && !is_rotary;
        if (c.value == 1) return (cc >= 1000 && cc < 3000) || is_rotary;
        if (c.value == 2) return cc >= 3000 && !is_rotary;
        return true;
    }
    case 9:
        if (!metrics || !metrics->valid) {
            log_once(9, "car power not supplied");
            return true;
        }
        return metrics->ps >= (c.value == 0 ? 350 : 500);
    case 10:
        if (!metrics || !metrics->valid) {
            log_once(10, "car torque not supplied");
            return true;
        }
        return metrics->torque_kgm >= (c.value == 0 ? 45 : 50);
    case 11:
        return maker >= 9 && maker <= 16;
    default:
        log_once(c.type, "unknown condition type");
        return true;
    }
}

}  // namespace

uint32_t CategoryTable::name_msg(int table, int index) {
    if (table == 0) return 0x2A4u + static_cast<uint32_t>(index);
    if (table == 1) return 0x286u + static_cast<uint32_t>(index);
    if (table == 2) return 0x27Cu + static_cast<uint32_t>(index);
    return 0;
}

uint32_t CategoryTable::desc_msg(int table, int index, uint16_t kind) {
    if (table == 0) return kind == 1 ? 0xEECu : kind == 2 ? 0xEEDu : 0xEEEu;
    if (table == 1) return 0xEEFu + static_cast<uint32_t>(index);
    if (table == 2) return 0xF0Du + static_cast<uint32_t>(index);
    return 0;
}

bool CategoryTable::load(const IFileSource& game, std::string& err) {
    loaded_ = false;
    BuildToc toc;
    std::vector<uint8_t> raw;
    if (!toc.load(game, err) || !toc.read_entry(game, kToc, raw, err)) return false;
    if (raw.size() < static_cast<size_t>(kTotal) * kRecordBytes) {
        err = "category table TOC 3102 truncated";
        return false;
    }
    if (!cardb::elf_read(game, 0x3D7DF4u, reinterpret_cast<uint8_t*>(thresholds_.data()),
                         thresholds_.size() * sizeof(int32_t), err)) {
        return false;
    }
    events_.resize(kTotal);
    for (int i = 0; i < kTotal; ++i) {
        const uint8_t* p = raw.data() + static_cast<size_t>(i) * kRecordBytes;
        CategoryEvent ev;
        ev.ignore_calendar = rd_u32(p + 0x00);
        ev.calendar_mask = rd_u32(p + 0x04);
        ev.req_clv = rd_u32(p + 0x08);
        ev.cond_and = rd_u32(p + 0x0C);
        ev.cond[0] = {p[0x10], p[0x11]};
        ev.cond[1] = {p[0x12], p[0x13]};
        ev.course = p[0x14];
        ev.start_pt = rd_u16(p + 0x18);
        ev.goal_pt = rd_u16(p + 0x1A);
        ev.rival_offset = rd_u16(p + 0x1C);
        ev.kind = rd_u16(p + 0x1E);
        ev.ca_limit_frames = rd_u32(p + 0x20);
        for (int k = 0; k < 5; ++k) ev.targets[static_cast<size_t>(k)] = rd_u32(p + 0x24 + 4 * k);
        for (int k = 0; k < 5; ++k) ev.prizes[static_cast<size_t>(k)] = rd_u32(p + 0x38 + 4 * k);
        ev.c_exp = rd_u32(p + 0x4C);
        ev.item_id = rd_s16(p + 0x50);
        ev.item_type = rd_s16(p + 0x52);
        ev.table = p[0x54];
        events_[static_cast<size_t>(i)] = ev;
    }
    loaded_ = true;
    return true;
}

const CategoryEvent& CategoryTable::event(int table, int index) const {
    const int base = table_base(table);
    return events_[static_cast<size_t>(std::clamp(base + index, 0, kTotal - 1))];
}

bool CategoryTable::event_open(const saveio::SaveData& save, int table, int index) const {
    if (!loaded_ || table < 0 || table >= kTableCount) return false;
    if (index < 0 || index >= table_size(table)) return false;
    if (table == 0) return true;  // NORMAL always open
    if (!save.usable()) return false;
    const uint32_t open_bits = save.u32(kSysOpenOff[table]);
    if (((open_bits >> index) & 1u) == 0) return false;
    const CategoryEvent& ev = event(table, index);
    if (ev.ignore_calendar == 1) return true;
    const int d = std::max(0, static_cast<int>(save.days()) - 1);
    const uint32_t m = ev.calendar_mask;
    if (((m >> (d % 7)) & 1u) == 0) return false;
    if (((m >> (7 + ((d / 7) & 3))) & 1u) == 0) return false;
    if (((m >> (11 + ((d / 28) % 12))) & 1u) == 0) return false;
    const int w = save.weather();
    if (w >= 0 && w < 4 && ((m >> (23 + w)) & 1u) == 0) return false;
    return true;
}

std::vector<int> CategoryTable::course_events(const saveio::SaveData& save, int course, int table) const {
    std::vector<int> out;
    if (!loaded_ || table < 0 || table >= kTableCount) return out;
    const int n = table_size(table);
    for (int i = 0; i < n; ++i) {
        if (event(table, i).course == course && event_open(save, table, i)) out.push_back(i);
    }
    return out;
}

uint32_t CategoryTable::type_mask(const saveio::SaveData& save, int course) const {
    // Bit 1 (GYMKHANA) is always set; bit 4 (PADDOCK) is never set.
    uint32_t mask = 2u;
    if (!course_events(save, course, 0).empty()) mask |= 1u << 0;
    if (!course_events(save, course, 1).empty()) mask |= 1u << 2;
    if (!course_events(save, course, 2).empty()) mask |= 1u << 3;
    return mask;
}

bool CategoryTable::cleared(const saveio::SaveData& save, int table, int index) {
    if (!save.usable() || table < 0 || table >= kTableCount || index < 0 || index >= 32) return false;
    return ((save.u32(kSysClearedOff[table]) >> index) & 1u) != 0;
}

int CategoryTable::class_level(int32_t points) const {
    int lv = 0;
    for (int32_t t : thresholds_) {
        if (points >= t) ++lv;
        else break;
    }
    return std::min(lv, 20);
}

int32_t CategoryTable::next_threshold(int32_t points) const {
    const int lv = class_level(points);
    if (lv >= 20) return -1;
    return thresholds_[static_cast<size_t>(lv)];
}

bool category_entry_ok(const saveio::SaveData& save, const CategoryEvent& rec,
                       const uint8_t* car_rec, const std::vector<uint8_t>& car_db,
                       const CategoryCarMetrics* metrics) {
    if (!car_rec) return false;
    const uint16_t car_id = rd_u16(car_rec + 0x08);
    const size_t off = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (off + cardb::kCarDbRecBytes > car_db.size()) return true;
    const uint8_t* db = car_db.data() + off;
    const bool c0 = eval_single_cond(rec.cond[0], car_rec, db, car_id, metrics);
    const bool c1 = eval_single_cond(rec.cond[1], car_rec, db, car_id, metrics);
    (void)save;
    return rec.cond_and == 1 ? (c0 && c1) : (c0 || c1);
}

CategoryCheck CategoryTable::check(const saveio::SaveData& save, const CategoryEvent& rec,
                                   const uint8_t* car_rec, const std::vector<uint8_t>& car_db,
                                   const CategoryCarMetrics* metrics) const {
    CategoryCheck out;
    if (!category_entry_ok(save, rec, car_rec, car_db, metrics)) {
        out.ok = false;
        out.state = 7;
        bool is_rival = car_rec && car_rec[0xC4] == 3;
        bool is_special = false;
        if (car_rec) {
            const uint16_t car_id = rd_u16(car_rec + 0x08);
            const size_t off = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
            if (off + cardb::kCarDbRecBytes <= car_db.size()) is_special = car_db[off + 0x2F5] == 0x11;
        }
        out.msg_id = is_rival ? 0xEE6u : is_special ? 0xEE5u : 0xEE9u;
        return out;
    }
    if (rec.item_type == 3 && save.usable() && save.s32(0x3878) == save.s16(0xE44)) {
        out.ok = false;
        out.state = 8;
        out.msg_id = 0xEEBu;
        return out;
    }
    const int32_t pts = save.usable() ? save.s32(kSysCExpOff) : 0;
    if (static_cast<uint32_t>(class_level(pts)) < rec.req_clv) {
        out.ok = false;
        out.state = 9;
        out.msg_id = 0xEEAu;
        out.param = rec.req_clv;
        return out;
    }
    return out;
}

int category_rank(const CategoryEvent& rec, bool won, bool retired, int32_t points, int64_t time_frames) {
    if (retired) return 6;
    if (!won) return 5;
    if (rec.kind == 1 || rec.kind == 8) {  // CA / GYMKHANA CA
        if (time_frames > static_cast<int64_t>(rec.ca_limit_frames)) return 5;
        for (int i = 0; i < 5; ++i) {
            if (points >= static_cast<int32_t>(rec.targets[static_cast<size_t>(i)])) return i;
        }
        return 5;
    }
    if (rec.kind == 2 || rec.kind == 5 || rec.kind == 7) {  // TA / TAC / GYMKHANA TA
        for (int i = 0; i < 5; ++i) {
            if (time_frames <= static_cast<int64_t>(rec.targets[static_cast<size_t>(i)])) return i;
        }
        return 5;
    }
    // FL / LF won
    return 0;
}

CategoryAward category_apply_award(saveio::SaveData& save, const CategoryTable& table,
                                   int cat_table, int index, int rnk, int32_t sponsor_bonus,
                                   const DealerData& prices, std::vector<garage::WonItem>& won) {
    CategoryAward res;
    if (!save.usable() || !table.loaded() || cat_table < 0 || cat_table >= CategoryTable::kTableCount) return res;
    if (index < 0 || index >= CategoryTable::table_size(cat_table)) return res;

    const CategoryEvent& rec = table.event(cat_table, index);
    day_impl::Sys s(save.sys);

    // Statistics counters (none for retire).
    if (rnk >= 0 && rnk <= 5) {
        const size_t bucket = rnk == 0 ? 0u : (rnk <= 4 ? 4u : 8u);
        const size_t base = kHistoryOff + static_cast<size_t>(cat_table) * 0xCu + bucket;
        add_s32(s, base + 0xCu, 1);
        add_s32(s, base + 0xBB0u, 1);
        add_s32(s, base + 0xB74u, 1);
    }

    // C-EXP: only for 1ST, every time, capped at 9999.
    const int lv_before = table.class_level(s.s32(kSysCExpOff));
    if (rnk == 0) {
        const int32_t cur = s.s32(kSysCExpOff);
        const int32_t nxt = std::min(kCExpCap, cur + static_cast<int32_t>(rec.c_exp));
        res.c_exp_added = nxt - cur;
        s.w32(kSysCExpOff, static_cast<uint32_t>(nxt));
    }
    const int lv_after = table.class_level(s.s32(kSysCExpOff));
    res.new_level = lv_after;
    if (lv_after > lv_before) {
        res.level_up = true;
    }

    // Fans (category_race.md 7.2).
    const size_t lf = kLevelFlagsOff + 4u * static_cast<size_t>(day_impl::current_level(s));
    const bool level_failed = (s.u32(lf) & 3u) != 0;
    if (rnk == 0) {
        const int32_t gain = level_failed ? 1 : kFanDelta[cat_table];
        add_s32(s, 0xC30, gain);
        add_s32(s, 0xD6C, gain);
    } else {
        const int32_t loss = kFanDelta[cat_table];
        s.w32(0xD6C, static_cast<uint32_t>(std::max(0, s.s32(0xD6C) - loss)));
    }

    // CP prize and sponsor bonus (bonus only for 1ST).
    const bool was_cleared = CategoryTable::cleared(save, cat_table, index);
    int32_t cp_prize = 0;
    if (rnk >= 0 && rnk <= 4) cp_prize = static_cast<int32_t>(rec.prizes[static_cast<size_t>(rnk)]);
    else if (rnk == 5) cp_prize = 1;
    const int32_t bonus = (rnk == 0) ? sponsor_bonus : 0;

    if (rnk == 0 && !was_cleared) {
        res.first_clear = true;
        s.set_bit(kSysClearedOff[cat_table], index);
        if (rec.item_type == 0) {
            res.cp_prize = cp_prize;
        } else {
            // Item types 1..3 replace the first-win CP prize.
            res.cp_prize = 0;
            if (rec.item_type == 1) {
                garage::grant_prize(save, rec.item_id, static_cast<int32_t>(index), won);
            } else if (rec.item_type == 2) {
                garage::grant_part(save, rec.item_id, won);
            } else if (rec.item_type == 3) {
                garage::grant_car(save, prices, rec.item_id, won);
            }
        }
    } else {
        res.cp_prize = cp_prize;
    }

    res.sponsor_bonus = bonus;
    res.total_cp = res.cp_prize + res.sponsor_bonus;
    if (res.total_cp > 0) {
        s.w32(0xD70, static_cast<uint32_t>(std::min(kCpCap, s.s32(0xD70) + res.total_cp)));
        add_s32(s, 0xC24, res.total_cp);
        add_s32(s, 0xC28, res.total_cp);
        // Original adds the award to +0xC78 twice (category_race.md 7.2).
        add_s32(s, 0xC78, res.total_cp);
        add_s32(s, 0xC78, res.total_cp);
    }

    // The page of the new C-Lv comes after that of the item. The original queues an event of type 1 for it, which FUN_00252190 takes out again.
    if (res.level_up) won.push_back({garage::WonItem::Kind::kLevel, res.new_level});

    return res;
}

}  // namespace game
