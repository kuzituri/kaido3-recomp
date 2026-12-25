#include "game/parts_shop.h"

#include <algorithm>
#include <cstring>

#include "formats/car_db.h"
#include "game/part_change.h"

namespace game {
namespace {

constexpr int kCatRanges[40][2] = {
    {0x000, 0x168}, {0x000, 0x078}, {0x078, 0x0F0}, {0x0F0, 0x168}, {0x168, 0x16A}, {0x16A, 0x170},
    {0x170, 0x18E}, {0x18E, 0x1AC}, {0x1AC, 0x1CA}, {0x1CA, 0x1FA}, {0x1CA, 0x1E2}, {0x1E2, 0x1FA},
    {0x1FA, 0x200}, {0x200, 0x206}, {0x206, 0x20C}, {0x20C, 0x212}, {0x212, 0x21E}, {0x212, 0x216},
    {0x216, 0x21A}, {0x21A, 0x21E}, {0x21E, 0x224}, {0x224, 0x22A}, {0x22A, 0x230}, {0x230, 0x236},
    {0x236, 0x24E}, {0x236, 0x23C}, {0x23C, 0x242}, {0x242, 0x248}, {0x248, 0x24E}, {0x24E, 0x250},
    {0x250, 0x253}, {0x253, 0x256}, {0x256, 0x25A}, {0x25A, 0x25C}, {0x25C, 0x25E}, {0x25E, 0x260},
    {0x260, 0x265}, {0x265, 0x269}, {0x269, 0x26B}, {0x26B, 0x30E},
};

void add_money(saveio::SaveData& save, int32_t delta_k) {
    if (!save.usable() || delta_k <= 0) return;
    const int64_t next = static_cast<int64_t>(save.cp_k()) + static_cast<int64_t>(delta_k);
    save.set_s32(0xD70, static_cast<int32_t>(std::clamp<int64_t>(next, 0, kShopMoneyMaxK)));
}

void sub_money(saveio::SaveData& save, int32_t delta_k) {
    if (!save.usable() || delta_k <= 0) return;
    const int64_t next = static_cast<int64_t>(save.cp_k()) - static_cast<int64_t>(delta_k);
    save.set_s32(0xD70, static_cast<int32_t>(std::clamp<int64_t>(next, 0, kShopMoneyMaxK)));
}

void write_car_record(saveio::SaveData& save, const uint8_t* rec) {
    if (!save.usable() || !rec) return;
    for (size_t i = 0; i < kCarRecSize; ++i) {
        save.set_car_byte(i, rec[i]);
    }
}

void clear_tyre_or_wheel_side(uint8_t* rec, int bc, bool rear) {
    if (!rec) return;
    if (bc == PartList::kTyre) {
        rec[rear ? 0x2D : 0x29] = 0;
        rec[rear ? 0x2E : 0x2A] = 0;
    } else if (bc == PartList::kWheel) {
        rec[rear ? 0x2F : 0x2B] = 0;
        rec[rear ? 0x30 : 0x2C] = 0;
    }
}

bool same_muffler_group(int a, int b) {
    if (a >= 0x1CA && a <= 0x1E1 && b >= 0x1CA && b <= 0x1E1) return true;
    if (a >= 0x1E2 && a <= 0x1F9 && b >= 0x1E2 && b <= 0x1F9) return true;
    return false;
}

bool same_lsd_group(int a, int b) {
    if (a >= 0x212 && a <= 0x215 && b >= 0x212 && b <= 0x215) return true;
    if (a >= 0x216 && a <= 0x219 && b >= 0x216 && b <= 0x219) return true;
    if (a >= 0x21A && a <= 0x21D && b >= 0x21A && b <= 0x21D) return true;
    return false;
}

}  // namespace

bool shop_bit_set(const saveio::SaveData& save, int id) {
    if (!save.usable() || id < 0 || id >= PartList::kParts || id >= 800) return false;
    const size_t byte_off = kShopBitsOffset + static_cast<size_t>(id) / 8u;
    if (byte_off >= save.sys.size()) return false;
    return ((save.u8(byte_off) >> (id & 7)) & 1u) != 0;
}

int32_t part_price_k(const DealerData& data, int id) {
    if (id < 0 || static_cast<size_t>(id) >= data.part_price.size()) return 0;
    return static_cast<int32_t>(data.part_price[static_cast<size_t>(id)]);
}

int32_t part_sell_price_k(const DealerData& data, int id) {
    const int32_t p = part_price_k(data, id);
    if (p <= 0) return 0;
    return static_cast<int32_t>(static_cast<double>(p) * 0.6);
}

std::pair<int, int> shop_cat_range(int cat) {
    if (cat < 0 || cat >= 40) return {0, 0};
    return {kCatRanges[cat][0], kCatRanges[cat][1]};
}

int shop_base_cat(int cat) {
    if (cat >= 9 && cat <= 0x0B) return PartList::kMuffler;
    if (cat >= 0x10 && cat <= 0x13) return PartList::kLsd;
    if (cat >= 0x18 && cat <= 0x1C) return PartList::kTyre;
    return cat;
}

int shop_stock_id(const PartList& parts, const uint8_t* rec, int cat) {
    (void)parts;
    const int e = rec ? static_cast<int>(rec[0x0A]) : 0;
    if (cat == 1) return 0x1E * e;
    if (cat == 2) return 0x78 + 0x1E * e;
    if (cat == 3) return 0xF0 + 0x1E * e;
    if (cat == 9 || cat == 0x0A) return 0x1CA + 6 * e;
    if (cat == 0x0B) return 0x1E2 + 6 * e;
    if (cat >= 0x10 && cat <= 0x13) {
        if (cat == 0x12) return 0x216;
        if (cat == 0x13) return 0x21A;
        return 0x212;
    }
    if (cat >= 0x18 && cat <= 0x1C) return 0x236;
    return shop_cat_range(cat).first;
}

bool is_settings_cat(int cat) {
    return cat == 0x0D || cat == 0x0E || (cat >= 0x10 && cat <= 0x14) || cat == 0x24;
}

bool is_bolt_on_turbo(const uint8_t* db_rec, const uint8_t* rec) {
    return db_rec != nullptr && db_rec[0x2C5] == 0 && rec != nullptr && rec[0x11] == 1;
}

int shop_row_count(int g) {
    switch (g) {
    case 0: return 3;
    case 1: return 5;
    case 2: return 3;
    case 3: return 5;
    case 4: return 2;
    case 5: return 4;
    case 6: return 0;
    case 7: return 10;
    default: return 0;
    }
}

int shop_row_to_cat(int g, int row) {
    if (row < 0) return 0;
    switch (g) {
    case 0: return row < 3 ? (1 + row) : 0;
    case 1: return row < 4 ? (5 + row) : 0;
    case 2:
        if (row == 0) return 9;
        if (row == 1) return 0x0C;
        if (row == 2) return 0x0D;
        return 0;
    case 3:
        if (row == 0) return 0x0E;
        if (row == 1) return 0x0F;
        if (row == 2) return 0x10;
        if (row == 3) return 0x14;
        if (row == 4) return 0x15;
        return 0;
    case 4: return row < 2 ? (0x16 + row) : 0;
    case 5: return row < 4 ? (0x19 + row) : 0;
    case 6: return PartList::kWheel;
    case 7: return row < 10 ? (0x1D + row) : 0;
    default: return 0;
    }
}

bool shop_row_enabled(const DealerData& data, const uint8_t* db_rec, const uint8_t* rec, int g, int row) {
    if (!data.valid) return false;
    if (g == 1 && row == 4) {
        return is_bolt_on_turbo(db_rec, rec);
    }
    if (g == 7) {
        const int cat = shop_row_to_cat(g, row);
        if (cat == 0 || !can_fit_cat(db_rec, rec, cat)) return false;
        if (row == 6 || row == 9) {
            const int id = installed_id(data.parts, rec, cat);
            return id >= 0 && data.parts.part(id).level == 0;
        }
        return true;
    }
    const int cat = shop_row_to_cat(g, row);
    if (cat == 0) return false;
    return can_fit_cat(db_rec, rec, cat);
}

bool shop_maker_fitted(const PartList& parts, const uint8_t* rec, int cat, int maker) {
    if (!rec) return false;
    const int id = installed_id(parts, rec, cat);
    if (id < 0) return false;
    const Part p = parts.part(id);
    return p.level != 0 && p.maker == maker;
}

std::vector<int> shop_candidates(const DealerData& data, const saveio::SaveData& save, const uint8_t* rec,
                                 int g, int row, int maker_or_brand) {
    std::vector<int> out;
    if (!data.valid || !save.usable() || !rec) return out;
    const int cat = shop_row_to_cat(g, row);
    if (cat == 0) return out;
    if (g == 6 && maker_or_brand == 11) {
        if (shop_bit_set(save, 0x26B)) out.push_back(0x26B);
        return out;
    }
    const auto [first, last] = shop_cat_range(cat);
    const int eng_kind = static_cast<int>(rec[0x0A]);
    for (int id = first; id < last; ++id) {
        if (!shop_bit_set(save, id)) continue;
        const Part p = data.parts.part(id);
        if (g == 0) {
            if (p.type != eng_kind || p.maker != maker_or_brand) continue;
        } else if (g == 1 && row >= 1 && row <= 3) {
            if (p.maker != maker_or_brand) continue;
        } else if (g == 2 && row == 0) {
            if (p.type != eng_kind) continue;
        } else if (g == 6) {
            if (p.level <= 0 || data.parts.wheel_maker(p.level) != maker_or_brand) continue;
        }
        out.push_back(id);
    }
    // State 0x16 (fixed single dress-up item): count forced to 1.
    if (g == 7 && (row == 0 || row == 4 || row == 5 || row == 6 || row == 9) && out.size() > 1) {
        out.resize(1);
    }
    return out;
}

BuyDecision shop_decide_purchase(const DealerData& data, const saveio::SaveData& save, const uint8_t* db_rec,
                                 const uint8_t* rec, int g, int row, int new_id) {
    if (!data.valid || !save.usable() || !rec || new_id < 0 || new_id >= PartList::kParts) {
        return BuyDecision::kCannotFit;
    }
    const Part np = data.parts.part(new_id);
    const int cat = shop_base_cat(np.cat);
    bool compare = false;
    int old_lv = -1;
    int new_lv = 0;

    if (g < 5 || g > 7) {
        const int old_id = installed_id(data.parts, rec, cat);
        if (old_id >= 0) {
            if (g == 2 && row == 0) {
                compare = same_muffler_group(old_id, new_id);
            } else if (g == 3 && row == 2) {
                compare = same_lsd_group(old_id, new_id);
            } else {
                compare = true;
            }
            if (compare) {
                old_lv = data.parts.part(old_id).level;
                new_lv = np.level;
            }
        }
    }

    const int32_t price = part_price_k(data, new_id);
    if (save.cp_k() < price) return BuyDecision::kMoneyShort;

    if (store_count(save, new_id) >= kShopStoreMax && !can_fit_cat(db_rec, rec, cat)) {
        return BuyDecision::kCannotFit;
    }

    if (g == 1 && row != 0 && np.level > static_cast<int>(rec[0x12])) {
        return BuyDecision::kNeedsTurboKit;
    }

    if (compare && new_lv == old_lv) return BuyDecision::kSameLevel;
    if (compare && new_lv < old_lv) return BuyDecision::kLowerLevel;
    return BuyDecision::kBuy;
}

std::vector<SellEntry> shop_sell_fitted(const DealerData& data, const uint8_t* rec) {
    std::vector<SellEntry> out;
    if (!data.valid || !rec) return out;
    // Tracked ids minus always-owned minus cats 4, 0x23, 0x26, intersected with installed ids (FUN_0021B150).
    static constexpr int kSingleCats[] = {
        1, 2, 3, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 20, 21, 22, 23,
        29, 30, 31, 32, 33, 34, 36, 37,
    };
    for (int cat : kSingleCats) {
        const int id = installed_id(data.parts, rec, cat);
        if (!is_tracked(id)) continue;
        SellEntry e;
        e.id = id;
        e.cat = shop_base_cat(data.parts.part(id).cat);
        e.count = 1;
        e.side = 0;
        e.sell_k = part_sell_price_k(data, id);
        out.push_back(e);
    }
    for (int cat : {PartList::kTyre, PartList::kWheel}) {
        const int id_f = installed_id(data.parts, rec, cat, 1);
        const int id_r = installed_id(data.parts, rec, cat, 2);
        const bool ok_f = is_tracked(id_f);
        const bool ok_r = is_tracked(id_r);
        if (ok_f && ok_r && id_f == id_r) {
            SellEntry e;
            e.id = id_f;
            e.cat = cat;
            e.count = 2;
            e.side = 0;
            e.sell_k = part_sell_price_k(data, id_f);
            out.push_back(e);
        } else {
            if (ok_f) {
                SellEntry e;
                e.id = id_f;
                e.cat = cat;
                e.count = 1;
                e.side = 1;
                e.sell_k = part_sell_price_k(data, id_f);
                out.push_back(e);
            }
            if (ok_r) {
                SellEntry e;
                e.id = id_r;
                e.cat = cat;
                e.count = 1;
                e.side = 2;
                e.sell_k = part_sell_price_k(data, id_r);
                out.push_back(e);
            }
        }
    }
    return out;
}

std::vector<SellEntry> shop_sell_store(const DealerData& data, const saveio::SaveData& save) {
    std::vector<SellEntry> out;
    if (!data.valid || !save.usable()) return out;
    for (int id = 0; id < PartList::kParts; ++id) {
        if (!is_tracked(id)) continue;
        const size_t u = static_cast<size_t>(id);
        if (((save.u32(kOwnedBitsOffset + u / 32u * 4u) >> (u % 32u)) & 1u) == 0) continue;
        const int cnt = store_count(save, id);
        if (cnt <= 0) continue;
        SellEntry e;
        e.id = id;
        e.cat = shop_base_cat(data.parts.part(id).cat);
        e.count = cnt;
        e.side = 0;
        e.sell_k = part_sell_price_k(data, id);
        out.push_back(e);
    }
    return out;
}

const uint8_t* shop_db_rec(const DealerData& data, const uint8_t* rec) {
    if (!rec) return nullptr;
    const uint32_t car_id = static_cast<uint32_t>(rec[0x08] | (rec[0x09] << 8));
    const size_t off = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (off + cardb::kCarDbRecBytes > data.car_db.size()) return nullptr;
    return data.car_db.data() + off;
}

void shop_turbo_reset_dependents(const DealerData& data, saveio::SaveData& save, uint8_t* rec) {
    if (!data.valid || !rec) return;
    // FUN_002B6C10: for cats 6, 7, 8 with level != 0, store +1 and install stock.
    static constexpr int kStocks[3] = {0x170, 0x18E, 0x1AC};
    for (int i = 0; i < 3; ++i) {
        const int cat = 6 + i;
        const int id = installed_id(data.parts, rec, cat);
        if (id >= 0 && data.parts.part(id).level != 0) {
            store_add(save, id, 1);
            data.parts.fit(rec, data.parts.part(kStocks[i]));
        }
    }
}

void shop_buy_to_store(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int g, int row, int new_id) {
    if (!data.valid || !save.usable() || new_id < 0 || new_id >= PartList::kParts) return;
    if (g == 7 && (row == 6 || row == 9) && rec != nullptr) {
        data.parts.fit(rec, data.parts.part(new_id));
        write_car_record(save, rec);
    } else {
        store_add(save, new_id, 1);
    }
    sub_money(save, part_price_k(data, new_id));
}

void shop_buy_and_equip(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int g, int row, int new_id,
                        const int option[3], int side) {
    if (!data.valid || !save.usable() || !rec || new_id < 0 || new_id >= PartList::kParts) return;
    const Part np = data.parts.part(new_id);
    const int bc = shop_base_cat(np.cat);
    const int32_t price = part_price_k(data, new_id);

    if (g == 5 || g == 6) {
        // C (FUN_002B6F60): side equip with optional wheel offset; no settings reset.
        const auto equip_side = [&](bool rear) {
            const int s = rear ? 2 : 1;
            const int old_id = installed_id(data.parts, rec, bc, s);
            const int stk = shop_stock_id(data.parts, rec, bc);
            if (old_id >= 0 && old_id != stk && store_count(save, old_id) < kShopStoreMax) {
                store_add(save, old_id, 1);
            }
            if (g == 6) {
                const int off = option ? std::clamp(option[0], 0, 2) : 0;
                rec[rear ? 0x30 : 0x2C] = static_cast<uint8_t>(off);
                rec[rear ? 0x2F : 0x2B] = static_cast<uint8_t>(np.level);
            } else {
                rec[rear ? 0x2D : 0x29] = static_cast<uint8_t>(np.type);
                rec[rear ? 0x2E : 0x2A] = static_cast<uint8_t>(np.level);
            }
        };
        if (side == 0) {
            equip_side(false);
            equip_side(true);
            write_car_record(save, rec);
            sub_money(save, price * 2);
        } else {
            equip_side(side == 2);
            write_car_record(save, rec);
            sub_money(save, price);
        }
        return;
    }

    // Turbo kit row: reset dependents to store before equipping.
    if (g == 1 && row == 0) {
        shop_turbo_reset_dependents(data, save, rec);
    }

    // B (FUN_002B7090): store old non-stock part, write options, install id, write record.
    const int old_id = installed_id(data.parts, rec, bc);
    const int stk = shop_stock_id(data.parts, rec, bc);
    if (old_id >= 0 && old_id != stk && store_count(save, old_id) < kShopStoreMax) {
        store_add(save, old_id, 1);
    }
    data.parts.fit(rec, np);
    if (option != nullptr) {
        if (g == 7 && row == 4) {
            rec[0x36] = static_cast<uint8_t>(option[0]);
        } else if (g == 7 && row == 8) {
            rec[0x3E] = static_cast<uint8_t>(option[0]);
        } else if (g == 7 && row == 7) {
            rec[0x3B] = static_cast<uint8_t>(option[0]); // stay
            rec[0x3A] = static_cast<uint8_t>(option[1]); // install point
            rec[0x3C] = static_cast<uint8_t>(option[2]); // end plate
        } else if (g == 3 && row == 4) {
            rec[0x26] = static_cast<uint8_t>(option[0]);
        } else if (g == 2 && row == 0) {
            rec[0x1A] = static_cast<uint8_t>(np.cat != 0x0A ? 1 : 0);
            rec[0x1C] = static_cast<uint8_t>(option[0] % 3);
            rec[0x1D] = static_cast<uint8_t>(option[0] / 3);
        }
    }
    write_car_record(save, rec);
    sub_money(save, price);
}

void shop_install_bolt_on_turbo(const DealerData& data, saveio::SaveData& save, uint8_t* rec) {
    if (!data.valid || !save.usable() || !rec) return;
    rec[0x11] = 1;
    write_car_record(save, rec);
    sub_money(save, part_price_k(data, kBoltOnTurboId));
}

void shop_remove_bolt_on_turbo(const DealerData& data, saveio::SaveData& save, uint8_t* rec) {
    if (!data.valid || !save.usable() || !rec) return;
    static constexpr int kStocks[4] = {0x16A, 0x170, 0x18E, 0x1AC};
    for (int i = 0; i < 4; ++i) {
        const int cat = 5 + i;
        const int id = installed_id(data.parts, rec, cat);
        if (id >= 0 && data.parts.part(id).level != 0) {
            store_add(save, id, 1);
            data.parts.fit(rec, data.parts.part(kStocks[i]));
        }
    }
    rec[0x11] = 0;
    write_car_record(save, rec);
    sub_money(save, kTurboRemoveCostK);
}

void shop_sell_from_store(const DealerData& data, saveio::SaveData& save, int id, int qty) {
    if (!data.valid || !save.usable() || qty <= 0 || id < 0 || id >= PartList::kParts) return;
    const int32_t price = part_sell_price_k(data, id);
    for (int i = 0; i < qty; ++i) {
        store_remove(save, id, 1);
        add_money(save, price);
    }
}

void shop_sell_fitted(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int id, int side) {
    if (!data.valid || !save.usable() || !rec || id < 0 || id >= PartList::kParts) return;
    const Part p = data.parts.part(id);
    const int bc = shop_base_cat(p.cat);
    const int32_t price = part_sell_price_k(data, id);

    if (bc == PartList::kTurboKit) {
        shop_turbo_reset_dependents(data, save, rec);
        data.parts.fit(rec, data.parts.part(0x16A));
        add_money(save, price);
    } else if (bc == PartList::kTyre || bc == PartList::kWheel) {
        if (side == 0) {
            // Behaviour of the original (subu at 0x2AA3C8 then addu at 0x2AA3FC):
            // selling both tyres/wheels subtracts price (floor 0) then adds price, netting 0.
            clear_tyre_or_wheel_side(rec, bc, false);
            sub_money(save, price);
            clear_tyre_or_wheel_side(rec, bc, true);
            add_money(save, price);
        } else {
            clear_tyre_or_wheel_side(rec, bc, side == 2);
            add_money(save, price);
        }
    } else {
        if (is_settings_cat(bc)) {
            reset_settings(rec, bc, p.level, 0, true);
        }
        const int stk = shop_stock_id(data.parts, rec, bc);
        data.parts.fit(rec, data.parts.part(stk));
        add_money(save, price);
    }
    write_car_record(save, rec);
}

}  // namespace game
