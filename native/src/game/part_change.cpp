#include "game/part_change.h"

#include <algorithm>

namespace game {
namespace {

// Always-listed stock (level 0) part ids (rom_setting.md 3.1, FUN_0035D910).
constexpr int kAlwaysIds[] = {
    0x000, 0x01E, 0x03C, 0x05A, 0x078, 0x096, 0x0B4, 0x0D2, 0x0F0, 0x10E, 0x12C, 0x14A,
    0x16A, 0x170, 0x18E, 0x1AC, 0x1CA, 0x1D0, 0x1D6, 0x1DC, 0x1FA, 0x200, 0x206, 0x20C,
    0x212, 0x21E, 0x224, 0x22A, 0x230, 0x236, 0x265, 0x26B,
};

// Tracked part bitset 0x5004E0 words 0..19, all above are in it (rom_setting.md 4.2, FUN_0035D910).
constexpr uint32_t kTrackedWords[20] = {
    0xFEFBEFBFu, 0xFFBEFBEFu, 0xFFEFBEFBu, 0xBFFBEFBEu, 0xEFFEFBEFu,
    0xFBFFBEFBu, 0xBEFFEFBEu, 0xEFBFFBEFu, 0xFBEFFEFBu, 0xBEFBFFBEu,
    0xEFBEFFEFu, 0xEFBFFBEFu, 0xFBEFFEFBu, 0xBEFBFFBEu, 0xFFFFFFEFu,
    0xFFEFBEFBu, 0xFBBFFFFFu, 0xEFFFFFFFu, 0xABB6BEFBu, 0xFFFFFDFE,
};

// Excluded from candidate lists (FUN_0029A0B0): ECU stock and dress-up "none" entries.
constexpr int kExcludedIds[] = {
    0x168, 0x24E, 0x250, 0x253, 0x256, 0x25A, 0x25C, 0x25E, 0x260, 0x269,
};

bool is_excluded(int id) {
    for (int e : kExcludedIds) {
        if (e == id) return true;
    }
    return false;
}

bool in_category(const Part& p, int cat) {
    if (cat == PartList::kMuffler) return p.cat >= 9 && p.cat <= 11;
    if (cat == PartList::kLsd) return p.cat >= 16 && p.cat <= 19;
    if (cat == PartList::kTyre) return p.cat >= 24 && p.cat <= 28;
    return p.cat == cat;
}

bool needs_engine_match(int cat) {
    return cat == 1 || cat == 2 || cat == 3 || cat == 9;
}

void reset_options(uint8_t* rec, int cat) {
    if (!rec) return;
    if (cat >= 9 && cat <= 11) {
        rec[0x1C] = 0;
        rec[0x1D] = 0;
    } else if (cat == 0x15) {
        rec[0x26] = 0;
    } else if (cat == 0x21) {
        rec[0x36] = 0;
    } else if (cat == 0x24) {
        rec[0x3A] = 0;
        rec[0x3B] = 0;
        rec[0x3C] = 0;
    } else if (cat == 0x25) {
        rec[0x3E] = 0;
    }
}

void clear_tyre_side(uint8_t* rec, bool rear) {
    rec[rear ? 0x2D : 0x29] = 0;
    rec[rear ? 0x2E : 0x2A] = 0;
}

void clear_wheel_side(uint8_t* rec, bool rear) {
    rec[rear ? 0x2F : 0x2B] = 0;
    rec[rear ? 0x30 : 0x2C] = 0;
}

}  // namespace

bool is_always_id(int id) {
    for (int a : kAlwaysIds) {
        if (a == id) return true;
    }
    return false;
}

bool is_tracked(int id) {
    if (id < 0 || id >= PartList::kParts || is_always_id(id)) return false;
    if (id >= 20 * 32) return true;   // wheels
    return ((kTrackedWords[id / 32] >> (id % 32)) & 1u) != 0;
}

void store_add(saveio::SaveData& s, int id, int n) {
    if (!s.usable() || n <= 0 || !is_tracked(id)) return;
    const size_t u = static_cast<size_t>(id);
    const int cnt = std::min(99, static_cast<int>(s.u8(kOwnedCountsOffset + u)) + n);
    s.set_u8(kOwnedCountsOffset + u, static_cast<uint8_t>(cnt));
    const size_t bo = kOwnedBitsOffset + u / 8;
    s.set_u8(bo, static_cast<uint8_t>(s.u8(bo) | (1u << (u % 8))));
}

void store_remove(saveio::SaveData& s, int id, int n) {
    if (!s.usable() || n <= 0 || !is_tracked(id)) return;
    const size_t u = static_cast<size_t>(id);
    const int cnt = std::max(0, static_cast<int>(s.u8(kOwnedCountsOffset + u)) - n);
    s.set_u8(kOwnedCountsOffset + u, static_cast<uint8_t>(cnt));
    if (cnt == 0) {
        const size_t bo = kOwnedBitsOffset + u / 8;
        s.set_u8(bo, static_cast<uint8_t>(s.u8(bo) & ~(1u << (u % 8))));
    }
}

int store_count(const saveio::SaveData& s, int id) {
    if (!s.usable() || id < 0 || id >= PartList::kParts) return 0;
    return static_cast<int>(s.u8(kOwnedCountsOffset + static_cast<size_t>(id)));
}

int installed_id(const PartList& parts, const uint8_t* r, int cat, int side) {
    if (!r) return -1;
    if (cat >= 1 && cat <= 3) return parts.id_of(cat, 0, r[0x0A], r[0x0C + 2 * (cat - 1)], r[0x0B + 2 * (cat - 1)]);
    if (cat >= 6 && cat <= 8) return parts.id_of(cat, 0, 0, r[0x14 + 2 * (cat - 6)], r[0x13 + 2 * (cat - 6)]);
    if (cat >= 9 && cat <= 11) return parts.id_of(PartList::kMuffler, r[0x1A], r[0x19], 0, r[0x1B]);
    if (cat >= 16 && cat <= 19) return parts.id_of(PartList::kLsd, 0, r[0x22], 0, r[0x23]);
    if (cat >= 24 && cat <= 28) {
        const bool rear = side == 2;
        return parts.id_of(PartList::kTyre, 0, r[rear ? 0x2D : 0x29], 0, r[rear ? 0x2E : 0x2A]);
    }
    if (cat == PartList::kWheel) {
        const bool rear = side == 2;
        return parts.id_of(PartList::kWheel, 0, 0, 0, r[rear ? 0x2F : 0x2B]);
    }
    static constexpr struct { int cat; uint8_t at; } kPlain[] = {
        {5, 0x12}, {12, 0x1E}, {13, 0x1F}, {14, 0x20}, {15, 0x21},
        {20, 0x24}, {21, 0x25}, {22, 0x27}, {23, 0x28},
        {29, 0x31}, {30, 0x32}, {31, 0x33}, {32, 0x34}, {33, 0x35},
        {34, 0x37}, {35, 0x38}, {36, 0x39}, {37, 0x3D}, {38, 0x3F},
    };
    for (const auto& q : kPlain) {
        if (q.cat == cat) return parts.id_of(cat, 0, 0, 0, r[q.at]);
    }
    return -1;
}

std::vector<int> candidates(const PartList& parts, const saveio::SaveData& s, const uint8_t* rec, int cat) {
    std::vector<int> out;
    const uint8_t eng_kind = rec ? rec[0x0A] : 0;
    for (int id = 0; id < PartList::kParts; ++id) {
        if (is_excluded(id)) continue;
        const Part p = parts.part(id);
        if (!in_category(p, cat)) continue;
        if (needs_engine_match(cat) && p.type != eng_kind) continue;
        const bool in_stock = s.usable() && ((s.u32(kOwnedBitsOffset + static_cast<size_t>(id) / 32 * 4) >> (id % 32)) & 1u) != 0;
        const bool on_car = rec != nullptr && parts.installed(rec, p);
        if (!in_stock && !is_always_id(id) && !on_car) continue;
        out.push_back(id);
    }
    return out;
}

std::vector<int> candidates_side(const PartList& parts, const saveio::SaveData& s, const uint8_t* rec, int cat, int side) {
    std::vector<int> out;
    const int on_f = installed_id(parts, rec, cat, 1);
    const int on_r = installed_id(parts, rec, cat, 2);
    for (int id = 0; id < PartList::kParts; ++id) {
        if (is_excluded(id)) continue;
        const Part p = parts.part(id);
        if (!in_category(p, cat)) continue;
        const bool always = is_always_id(id);
        const int cnt = store_count(s, id) + (id == on_f ? 1 : 0) + (id == on_r ? 1 : 0);
        if (side == 0) {
            if (!always && cnt < 2) continue;
        } else if (side == 1) {
            if (!always && store_count(s, id) == 0 && id != on_f) continue;
        } else {
            if (!always && store_count(s, id) == 0 && id != on_r) continue;
        }
        out.push_back(id);
    }
    return out;
}

bool is_installed_side(const PartList& parts, const uint8_t* rec, int cat, int id, int side) {
    if (!rec || id < 0) return false;
    if (cat == PartList::kTyre || cat == PartList::kWheel) {
        const int on_f = installed_id(parts, rec, cat, 1);
        const int on_r = installed_id(parts, rec, cat, 2);
        if (side == 1) return id == on_f;
        if (side == 2) return id == on_r;
        return id == on_f || id == on_r;
    }
    return id == installed_id(parts, rec, cat);
}

bool has_turbo(const uint8_t* db_rec, const uint8_t* rec) {
    const bool factory = db_rec != nullptr && db_rec[0x2C5] != 0;
    const bool bolt_on = rec != nullptr && rec[0x11] == 1;
    return factory || bolt_on;
}

bool can_fit_cat(const uint8_t* db_rec, const uint8_t*, int cat) {
    if (!db_rec) return true;
    if (cat >= 0x1D && cat <= 0x26) {
        const uint32_t mask = static_cast<uint32_t>(db_rec[0x2F0]) |
                              (static_cast<uint32_t>(db_rec[0x2F1]) << 8) |
                              (static_cast<uint32_t>(db_rec[0x2F2]) << 16) |
                              (static_cast<uint32_t>(db_rec[0x2F3]) << 24);
        if (cat == 0x1D) return (mask & 0x1C01u) == 0x1C01u;
        return ((mask >> (cat - 0x1D)) & 1u) != 0;
    }
    if (cat == 0x12 || cat == 0x13) {
        return db_rec[0x2F6] == 4;   // 4WD only
    }
    return true;
}

int removable_parts_count(const PartList& parts, const uint8_t* rec) {
    if (!rec) return 0;
    static constexpr int kSingleCats[] = {
        1, 2, 3, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 20, 21, 22, 23,
        29, 30, 31, 32, 33, 34, 35, 36, 37, 38,
    };
    int n = 0;
    for (int cat : kSingleCats) {
        const int id = installed_id(parts, rec, cat);
        if (id >= 0 && parts.part(id).level != 0) ++n;
    }
    for (int side : {1, 2}) {
        const int tid = installed_id(parts, rec, PartList::kTyre, side);
        if (tid >= 0 && parts.part(tid).level != 0) ++n;
        const int wid = installed_id(parts, rec, PartList::kWheel, side);
        if (wid >= 0 && parts.part(wid).level != 0) ++n;
    }
    return n;
}

int step_remove_count(const PartList& parts, const uint8_t* rec, int cat, int side) {
    if (!rec) return 0;
    if (cat == PartList::kTyre || cat == PartList::kWheel) {
        int n = 0;
        if (side == 0 || side == 1) {
            const int id = installed_id(parts, rec, cat, 1);
            if (id >= 0 && parts.part(id).level != 0) ++n;
        }
        if (side == 0 || side == 2) {
            const int id = installed_id(parts, rec, cat, 2);
            if (id >= 0 && parts.part(id).level != 0) ++n;
        }
        return n;
    }
    int n = 0;
    const int id = installed_id(parts, rec, cat);
    if (id >= 0 && parts.part(id).level != 0) ++n;
    if (cat == PartList::kTurboKit) {
        for (int sub = 6; sub <= 8; ++sub) {
            const int sid = installed_id(parts, rec, sub);
            if (sid >= 0 && parts.part(sid).level != 0) ++n;
        }
    }
    return n;
}

void reset_settings(uint8_t* rec, int cat, int old_level, int new_level, bool always) {
    if (!rec) return;
    if (!always && new_level >= old_level) return;
    if (cat == 0x0D) {
        rec[0x6B] = 0;
    } else if (cat == 0x24) {
        rec[0x6A] = 0;
    } else if (cat == 0x14) {
        for (int i = 0x58; i <= 0x63; ++i) rec[i] = 0;
    } else if (cat >= 0x10 && cat <= 0x13) {
        for (int i = 0x52; i <= 0x55; ++i) rec[i] = 2;
    } else if (cat == 0x0E) {
        for (int i = 0x40; i <= 0x51; ++i) rec[i] = 0;
    }
}

void fit_part(const PartList& parts, saveio::SaveData& save, uint8_t* rec, const Fit& f) {
    if (!rec || f.part < 0 || f.part >= PartList::kParts) return;
    const Part p = parts.part(f.part);
    if (p.cat == 0) return;

    if (p.cat >= PartList::kTyre && p.cat <= 28) {
        const auto apply_side = [&](bool rear) {
            const int old_id = installed_id(parts, rec, PartList::kTyre, rear ? 2 : 1);
            if (old_id != p.id) {
                store_add(save, old_id);
                store_remove(save, p.id);
            }
            rec[rear ? 0x2D : 0x29] = static_cast<uint8_t>(p.type);
            rec[rear ? 0x2E : 0x2A] = static_cast<uint8_t>(p.level);
        };
        if (f.side == 0 || f.side == 1) apply_side(false);
        if (f.side == 0 || f.side == 2) apply_side(true);
        return;
    }

    if (p.cat == PartList::kWheel) {
        const uint8_t off = static_cast<uint8_t>(std::clamp(f.option[0], 0, 2));
        const auto apply_side = [&](bool rear) {
            const int old_id = installed_id(parts, rec, PartList::kWheel, rear ? 2 : 1);
            if (old_id != p.id) {
                store_add(save, old_id);
                store_remove(save, p.id);
            }
            rec[rear ? 0x2F : 0x2B] = static_cast<uint8_t>(p.level);
            rec[rear ? 0x30 : 0x2C] = off;
        };
        if (f.side == 0 || f.side == 1) apply_side(false);
        if (f.side == 0 || f.side == 2) apply_side(true);
        return;
    }

    const int old_id = installed_id(parts, rec, p.cat);
    const int old_lv = old_id >= 0 ? parts.part(old_id).level : 0;
    if (old_id != p.id) {
        if (old_id >= 0) store_add(save, old_id);
        store_remove(save, p.id);
        parts.fit(rec, p);
    }

    if (p.cat == PartList::kTurboKit) {
        for (int sub = 6; sub <= 8; ++sub) {
            take_off(parts, save, rec, sub, 0);
        }
    }

    if (p.cat >= 9 && p.cat <= 11) {
        rec[0x1C] = static_cast<uint8_t>(f.option[0] % 3);
        rec[0x1D] = static_cast<uint8_t>(f.option[0] / 3);
    } else if (p.cat == 0x24) {
        rec[0x3B] = static_cast<uint8_t>(f.option[0]);
        rec[0x3A] = static_cast<uint8_t>(f.option[1]);
        rec[0x3C] = static_cast<uint8_t>(f.option[2]);
    } else if (p.cat == 0x25) {
        rec[0x3E] = p.level == 0 ? 0 : static_cast<uint8_t>(f.option[0]);
    } else if (p.cat == 0x21) {
        rec[0x36] = static_cast<uint8_t>(f.option[0]);
    } else if (p.cat == 0x15) {
        rec[0x26] = p.level == 0 ? 0 : static_cast<uint8_t>(f.option[0]);
    }

    reset_settings(rec, p.cat, old_lv, p.level, false);
}

void take_off(const PartList& parts, saveio::SaveData& save, uint8_t* rec, int cat, int side) {
    if (!rec) return;

    if (cat >= PartList::kTyre && cat <= 28) {
        const auto remove_side = [&](bool rear) {
            const int old_id = installed_id(parts, rec, PartList::kTyre, rear ? 2 : 1);
            if (old_id >= 0 && parts.part(old_id).level != 0) store_add(save, old_id);
            clear_tyre_side(rec, rear);
        };
        if (side == 0 || side == 1) remove_side(false);
        if (side == 0 || side == 2) remove_side(true);
        return;
    }

    if (cat == PartList::kWheel) {
        const auto remove_side = [&](bool rear) {
            const int old_id = installed_id(parts, rec, PartList::kWheel, rear ? 2 : 1);
            if (old_id >= 0 && parts.part(old_id).level != 0) store_add(save, old_id);
            clear_wheel_side(rec, rear);
        };
        if (side == 0 || side == 1) remove_side(false);
        if (side == 0 || side == 2) remove_side(true);
        return;
    }

    const int old_id = installed_id(parts, rec, cat);
    if (old_id < 0) return;
    const Part old = parts.part(old_id);
    if (old.level != 0) {
        if (cat != 0x23 && cat != 0x26) store_add(save, old_id);
        Part std_p;
        std_p.cat = old.cat;
        std_p.type = needs_engine_match(cat) ? static_cast<int>(rec[0x0A]) : 0;
        std_p.maker = 0;
        std_p.level = 0;
        std_p.id = parts.id_of(std_p.cat, 0, std_p.type, 0, 0);
        parts.fit(rec, std_p);
        reset_options(rec, cat);
        if (cat == PartList::kTurboKit) {
            for (int sub = 6; sub <= 8; ++sub) {
                take_off(parts, save, rec, sub, 0);
            }
        }
    }
    reset_settings(rec, cat, old.level, 0, true);
}

void take_off_all(const PartList& parts, saveio::SaveData& save, uint8_t* rec) {
    if (!rec) return;
    static constexpr int kAllCats[] = {
        1, 2, 3, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 20, 21, 22, 23,
        24, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39,
    };
    for (int cat : kAllCats) {
        take_off(parts, save, rec, cat, 0);
    }
}

void scrap_part(saveio::SaveData& save, int id, int n) {
    store_remove(save, id, n);
}

}  // namespace game
