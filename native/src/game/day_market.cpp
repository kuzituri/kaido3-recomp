#include "game/day_internal.h"

#include <algorithm>

namespace game::day_impl {
namespace {

using PartBits = std::array<uint32_t, 25>;

constexpr int kPartCats[] = {1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 22, 23, 24,
                             29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39};

// FUN_0035D910: 0x500470 (parts never offered on the used-car market)
constexpr uint32_t kStockWords[20] = {
    0x40000001u, 0x10000000u, 0x04000000u, 0x01000000u, 0x00400000u, 0x00100000u, 0x00040000u, 0x00010000u,
    0x00004000u, 0x00001000u, 0x00000400u, 0x00010400u, 0x00004000u, 0x00001000u, 0x10410400u, 0x04000000u,
    0x40041041u, 0x00410410u, 0x00000000u, 0x00000820u};

// FUN_0035D910: 0x500550 (id ranges per category)
constexpr std::pair<uint16_t, uint16_t> kCatBounds[40] = {
    {0x000, 0x168}, {0x000, 0x078}, {0x078, 0x0F0}, {0x0F0, 0x168}, {0x168, 0x16A}, {0x16A, 0x170},
    {0x170, 0x18E}, {0x18E, 0x1AC}, {0x1AC, 0x1CA}, {0x1CA, 0x1FA}, {0x1CA, 0x1E2}, {0x1E2, 0x1FA},
    {0x1FA, 0x200}, {0x200, 0x206}, {0x206, 0x20C}, {0x20C, 0x212}, {0x212, 0x21E}, {0x212, 0x216},
    {0x216, 0x21A}, {0x21A, 0x21E}, {0x21E, 0x224}, {0x224, 0x22A}, {0x22A, 0x230}, {0x230, 0x236},
    {0x236, 0x24E}, {0x236, 0x23C}, {0x23C, 0x242}, {0x242, 0x248}, {0x248, 0x24E}, {0x24E, 0x250},
    {0x250, 0x253}, {0x253, 0x256}, {0x256, 0x25A}, {0x25A, 0x25C}, {0x25C, 0x25E}, {0x25E, 0x260},
    {0x260, 0x265}, {0x265, 0x269}, {0x269, 0x26B}, {0x26B, 0x30E}};

bool test_bit(const PartBits& m, uint32_t id) {
    return id < 800u && ((m[id >> 5] >> (id & 31u)) & 1u) != 0;
}

PartBits owned_parts_bits(const Sys& s) {
    PartBits m{};
    std::memcpy(m.data(), s.b.data() + 0x45EC, 100);
    return m;
}

uint32_t flag_cat_mask(int cat) {
    if (cat >= 0x1D && cat <= 0x26) return 1u << (cat - 0x1D);
    return 0;
}

bool car_bit(const DayTables& t, const CarRec& rec, size_t offset, uint32_t mask) {
    const uint8_t* db = t.car(buf_u16(rec.data() + 8));
    return (buf_u32(db + offset) & mask) != 0;
}

// FUN_0032CB90
bool has_turbo(const DayTables& t, const CarRec& rec) {
    return rec[0x11] == 1 || t.car(buf_u16(rec.data() + 8))[0x2C5] != 0;
}

// FUN_00186710 (offsets relative to rec+0x0A)
void fit_part(CarRec& rec, const DayTables& t, uint32_t pid) {
    const DecodedPart p = part_decode(t, pid);
    auto w = [&](size_t o, int v) { rec[0x0A + o] = static_cast<uint8_t>(v & 0xFF); };

    if (p.cat == 10 || p.cat == 11 || p.cat == 9 || p.cat == 3 || p.cat == 2 || p.cat == 1 || p.cat == 0) {
        w(0, p.b);
        w(0x0F, p.b);
    }
    if (p.cat >= 0 && p.cat <= 3) {
        if (p.cat == 0 && p.a > 2) return;
        size_t o = 0;
        if (p.cat == 0) o = static_cast<size_t>(p.a * 2 + 1);
        else if (p.cat == 1) o = 1;
        else if (p.cat == 2) o = 3;
        else o = 5;
        w(o, p.d);
        w(o + 1, p.c);
    } else if (p.cat >= 6 && p.cat <= 8) {
        const size_t o = static_cast<size_t>(9 + 2 * (p.cat - 6));
        w(o, p.d);
        w(o + 1, p.c);
    } else if (p.cat >= 9 && p.cat <= 11) {
        w(0x0F, p.b);
        w(0x10, p.a);
        w(0x11, p.d);
        if (p.cat != 9) w(0x10, p.cat == 10 ? 0 : 1);
    } else if (p.cat >= 0x10 && p.cat <= 0x13) {
        w(0x18, p.b);
        w(0x19, p.d);
        if (p.cat != 0x10) w(0x18, p.cat - 0x11);
    } else {
        int o = -1;
        switch (p.cat) {
            case 4: o = 7; break;
            case 5: o = 8; break;
            case 12: o = 0x14; break;
            case 13: o = 0x15; break;
            case 14: o = 0x16; break;
            case 15: o = 0x17; break;
            case 0x14: o = 0x1A; break;
            case 0x15: o = 0x1B; break;
            case 0x16: o = 0x1D; break;
            case 0x17: o = 0x1E; break;
            case 0x1D: o = 0x27; break;
            case 0x1E: o = 0x28; break;
            case 0x1F: o = 0x29; break;
            case 0x20: o = 0x2A; break;
            case 0x21: o = 0x2B; break;
            case 0x22: o = 0x2D; break;
            case 0x23: o = 0x2E; break;
            case 0x24: o = 0x2F; break;
            case 0x25: o = 0x33; break;
            case 0x26: o = 0x35; break;
            default: break;
        }
        if (o >= 0) w(static_cast<size_t>(o), p.d);
    }
}

// FUN_001864F0
void fit_axle_part(CarRec& rec, const DayTables& t, uint32_t pid, int axle) {
    const DecodedPart p = part_decode(t, pid);
    const size_t o = 0x0Au + static_cast<size_t>(axle) * 4u;
    if (p.cat == 0x27) {
        rec[o + 0x21] = static_cast<uint8_t>(p.d & 0xFF);
    } else if (p.cat >= 0x18 && p.cat <= 0x1C) {
        rec[o + 0x1F] = static_cast<uint8_t>(p.b & 0xFF);
        rec[o + 0x20] = static_cast<uint8_t>(p.d & 0xFF);
        if (p.cat != 0x18) rec[o + 0x1F] = static_cast<uint8_t>(p.cat - 0x19);
    }
}

void market_upgrades(CarRec& rec, const PartBits& local, int parts, const DayTables& t, Rand& rng) {
    int done = 0;
    while (done < parts) {
        const int cat = static_cast<int>(rng() % 0x28u);
        const uint32_t fm = flag_cat_mask(cat);
        if (fm != 0) {
            if (!car_bit(t, rec, 0x2F0, fm)) continue;
        } else if (cat == 0x11 || cat == 0x12 || cat == 0x13) {
            if (t.car(buf_u16(rec.data() + 8))[0x2F6] == 0) continue;
        } else if (cat >= 5 && cat <= 8) {
            if (!has_turbo(t, rec)) continue;
        } else if (cat == 0 || cat == 9 || cat == 0x10 || cat == 0x18) {
            continue;
        }
        const bool both = (cat >= 0x19 && cat <= 0x1C) || cat == 0x27;
        const bool drive = !both && (cat == 1 || cat == 2 || cat == 3 || cat == 10 || cat == 11);
        const auto [a, b] = kCatBounds[cat];
        std::vector<uint32_t> ids;
        for (uint32_t id = a; id < b; ++id) {
            if (!test_bit(local, id)) continue;
            if (drive && !test_bit(t.drive_parts[rec[0x0A] & 3u], id)) continue;
            ids.push_back(id);
        }
        if (ids.empty()) continue;
        const uint32_t pid = ids[rng() % ids.size()];
        if (both) {
            fit_axle_part(rec, t, pid, 0);
            fit_axle_part(rec, t, pid, 1);
        } else {
            fit_part(rec, t, pid);
        }
        ++done;
    }
}

// FUN_00324D10 (compare FUN_00324F20)
void sort_market(Sys& s) {
    List m(s, kMarket, 0x1C, 0x20, 0x24);
    const int n = m.size();
    std::vector<size_t> at(static_cast<size_t>(n));
    std::vector<int16_t> v(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        at[static_cast<size_t>(i)] = kMarket + static_cast<size_t>(m.node(i)) * 4u + 2u;
        v[static_cast<size_t>(i)] = s.s16(at[static_cast<size_t>(i)]);
    }
    std::stable_sort(v.begin(), v.end(), [&](int16_t a, int16_t b) {
        return s.s8(kMarket + 0x28 + static_cast<size_t>(a) * 0xDCu + 0xD9) <
               s.s8(kMarket + 0x28 + static_cast<size_t>(b) * 0xDCu + 0xD9);
    });
    for (size_t i = 0; i < at.size(); ++i) {
        s.w16(at[i], static_cast<uint32_t>(v[i]));
    }
}

}  // namespace

// FUN_0035CE90 / FUN_0035CDD0
DecodedPart part_decode(const DayTables& t, uint32_t pid) {
    int cat = 0;
    for (int c : kPartCats) {
        if (pid >= t.part_groups[static_cast<size_t>(c)].base) cat = c;
    }
    if (pid >= 0x30Eu) cat = 0;
    if (cat == 0) return {};
    const PartGroup& g = t.part_groups[static_cast<size_t>(cat)];
    const uint32_t off = static_cast<uint16_t>(pid - g.base);
    DecodedPart out;
    out.cat = cat;
    out.a = g.n1 == 1 ? 0 : static_cast<int>((off / (g.n2 * g.n4 * g.n3)) % g.n1);
    out.b = g.n2 == 1 ? 0 : static_cast<int>((off / (g.n4 * g.n3)) % g.n2);
    out.c = g.n3 == 1 ? 0 : static_cast<int>((off / g.n4) % g.n3);
    out.d = g.n4 == 1 ? 0 : static_cast<int>(off % g.n4);
    return out;
}

uint16_t part_encode(const DayTables& t, const DecodedPart& p) {
    const PartGroup& g = t.part_groups[static_cast<size_t>(p.cat)];
    const int s1 = g.n1 == 1 ? 0 : g.n2 * g.n4 * g.n3;
    const int s2 = g.n2 == 1 ? 0 : g.n4 * g.n3;
    const int s3 = g.n3 == 1 ? 0 : g.n4;
    return static_cast<uint16_t>(g.base + p.d + p.a * s1 + p.b * s2 + p.c * s3);
}

// FUN_0032CBD0
void rare_tune(CarRec& rec, const Sys& s, const DayTables& t, Rand& rng) {
    const PartBits owned = owned_parts_bits(s);
    for (int cat = 0; cat < 0x28; ++cat) {
        if (cat == 0 || cat == 10 || cat == 11 || (cat >= 0x11 && cat <= 0x13) || (cat >= 0x19 && cat <= 0x1C)) {
            continue;
        }
        const PartGroup& g = t.part_groups[static_cast<size_t>(cat)];
        DecodedPart p = part_decode(t, g.base);
        p.cat = cat;
        p.a = static_cast<int>(rng() % g.n1);
        p.b = static_cast<int>(rng() % g.n2);
        p.c = static_cast<int>(rng() % g.n3);
        p.d = (static_cast<int>(g.n4) - 1) & 0xFF;
        const bool axles = (cat == 0x27 || cat == 0x18);
        if (!axles) {
            const uint32_t fm = flag_cat_mask(cat);
            if (fm != 0) {
                if (!car_bit(t, rec, 0x2F0, fm)) continue;
            } else if (cat >= 5 && cat <= 8) {
                if (!has_turbo(t, rec)) continue;
                if (cat != 5) p.d = rec[0x12];
            } else if (cat == 4) {
                if (has_turbo(t, rec)) continue;
            } else if (cat == 0x10) {
                if (t.car(buf_u16(rec.data() + 8))[0x2F6] == 0) continue;
            } else if (cat == 9 || cat == 3 || cat == 2 || cat == 1) {
                p.b = rec[0x0A];
            }
        }
        uint16_t pid = part_encode(t, p);
        while (pid != 0xFFFFu && !test_bit(owned, pid)) {
            pid = static_cast<uint16_t>(pid - 1u);
        }
        if (pid == 0xFFFFu || pid < g.base) continue;
        if (axles) {
            fit_axle_part(rec, t, pid, 0);
            fit_axle_part(rec, t, pid, 1);
        } else {
            fit_part(rec, t, pid);
        }
    }
}

// FUN_00237C70
void used_car_market(Sys& s, const DayTables& t, Rand& rng) {
    PartBits local = owned_parts_bits(s);
    for (size_t i = 0; i < 20; ++i) local[i] &= ~kStockWords[i];
    const auto forced = eval_home_rules(s, t, {1u, 2u});
    const int lv = current_level(s);
    int parts = 0x19;
    if (lv == 5) parts = 4;
    else if (lv == 4 || lv == 3) parts = 3;
    else if (lv == 2 || lv == 1) parts = 2;

    size_t pool_at = 0x3BE0;
    for (int slot = 0; slot < 7; ++slot) {
        CarRec rec = new_record();
        rec[0xD9] = static_cast<uint8_t>(slot);
        uint32_t days = (rng() & 3u) + 3u;
        if (slot > 5) {
            pool_at = 0x3C04;
            days = 2;
        }
        std::vector<uint16_t> pool;
        for (int i = 0; i < 0x108; ++i) {
            if (s.bit(pool_at, i)) pool.push_back(static_cast<uint16_t>(i));
        }
        const uint32_t r = rng();
        uint16_t car_id = pool.empty() ? 0xFFFFu : pool[r % pool.size()];
        set_car(rec, car_id, t);
        if (buf_u32(t.car(car_id) + 0x2E0) == 2) continue;

        uint8_t kind = 0;
        for (const auto& [ft, fv] : forced) {
            if (ft == 2) {
                const uint32_t uv = static_cast<uint32_t>(fv);
                const int16_t at = static_cast<int16_t>(uv & 0xFFFFu);
                const int16_t entry = static_cast<int16_t>((uv >> 16) & 0xFFFFu);
                if (slot == at) {
                    const uint8_t* fc = t.fixed_cars.data() + static_cast<size_t>(entry) * 4u;
                    car_id = buf_u16(fc);
                    days = buf_u16(fc + 2);
                    set_car(rec, car_id, t);
                    kind = 4;
                }
            } else if (ft == 1 && slot == fv && rng() % 10u == 0) {
                kind = 2;
                days = rng() % 3u + 1u;
            }
        }
        const size_t timer = 0x4254u + static_cast<size_t>(slot) * 4u;
        if (kind == 0) {
            s.w32(timer, s.u32(timer) - 1u);
            if (s.s32(timer) >= 1) continue;
        }
        if (slot < 6) {
            const float f = f32(static_cast<double>(rng() % 100u + 1u));
            float miles = 0.0f;
            if (kind == 2 || kind == 0 || kind == 4 || kind == 6) {
                const int idx = static_cast<int>(f32(static_cast<double>(f) / 5.0));
                const auto& tbl = kind == 2 ? t.market_miles_kind2 : t.market_miles_norm;
                const int32_t base = tbl[static_cast<size_t>(idx) * 2u];
                const int32_t range = tbl[static_cast<size_t>(idx) * 2u + 1u];
                const uint32_t rm = rng();
                miles = f32(static_cast<double>(base + static_cast<int32_t>(rm % static_cast<uint32_t>(range))));
            }
            // FUN_0032CA30: wear %
            const float lo = t.wear_table[rec[0x27]];
            const float hi = t.wear_table[rec[0x28]];
            const float old_wear = buf_f32(rec.data() + 0xC8);
            const float span = f32(static_cast<double>(f32(1.0 - static_cast<double>(lo))) + static_cast<double>(hi));
            float wear = f32(static_cast<double>(f32(static_cast<double>(old_wear) + 0.0)) +
                             static_cast<double>(f32(static_cast<double>(f) * static_cast<double>(span))));
            if (wear < 0.0f) wear = 0.0f;
            else if (wear > 100.0f) wear = 100.0f;
            buf_wf32(rec.data() + 0xC8, wear);
            const float old_miles = buf_f32(rec.data() + 0xCC);
            buf_wf32(rec.data() + 0xCC, f32(static_cast<double>(old_miles) + static_cast<double>(miles)));
        }
        if (rng() % 300u == 0) {
            rare_tune(rec, s, t, rng);
            kind = static_cast<uint8_t>(kind + 1u);
            if (kind != 5) days = 1;
        } else {
            market_upgrades(rec, local, parts, t, rng);
        }
        for (size_t o : {0x13u, 0x15u, 0x17u}) {
            rec[o] = std::min(rec[o], rec[0x12]);
            if (rec[o] == 0) rec[o + 1] = 0;
        }
        s.w32(timer, days);
        rec[0xD8] = kind;
        List m(s, kMarket, 0x1C, 0x20, 0x24);
        bool replaced = false;
        for (int pos = 0; pos < m.size(); ++pos) {          // FUN_00324F80
            const size_t o = kMarket + 0x28 + static_cast<size_t>(m.data(pos)) * 0xDCu;
            if (s.s8(o + 0xD9) == slot) {
                copy_record(s, o, rec, true);               // FUN_00238BA0
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            const size_t o = kMarket + 0x28 + static_cast<size_t>(m.insert(m.size())) * 0xDCu;
            copy_record(s, o, rec, true);                   // FUN_00238970
        }
        if (kind != 0 && kind != 4 && kind != 6) {
            event_push(s, 6, 1, kind, 1, static_cast<uint32_t>(slot), 0, 0);
        }
    }
    sort_market(s);
}

}  // namespace game::day_impl
