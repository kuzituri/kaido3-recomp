#include "game/day_internal.h"

#include <algorithm>

namespace game::day_impl {
namespace {

bool action_done(const Sys& s, uint32_t t, int32_t v) {
    if (t >= 1 && t <= 0x14) return s.u8(group_entry(static_cast<int>(t - 1), v)) != 0;
    if (t == 0x15) return s.u8(0x49D0u + static_cast<size_t>(v) * 6u) != 0;
    if (t == 0x19) return s.bit(0x3BBC, v & 0xFFFF);
    if (t == 0x1B) return s.bit(0x49C4, v & 0xFF);
    switch (t) {
        case 0x16: return s.bit(0xCE44, v);
        case 0x17: return s.bit(0x6AB8, v);
        case 0x18: return s.bit(0x8E98, v);
        case 0x1A: return s.bit(0x45EC, v);
        case 0x1C: return s.bit(0xD044, v);
        case 0x1D: return s.bit(0xD048, v);
        default: return false;
    }
}

// FUN_00236150
bool unlock_condition(Sys& s, uint32_t ty, int32_t v, const DayTables& t) {
    if (ty == 0) return true;
    if (ty >= 1 && ty <= 0x14) return s.u8(group_entry(static_cast<int>(ty - 1), v)) > 1;
    if (ty >= 0x15 && ty <= 0x28) return s.u8(group_entry(static_cast<int>(ty - 0x15), v)) == 3;
    if (ty >= 0x29 && ty <= 0x3B) return s.s32(0xD18u + static_cast<size_t>(ty - 0x29) * 4u) >= v;
    if (ty == 0x3C) return std::min(s.s32(0xD10), 999) >= v;
    if (ty == 0x3D) return s.bit(0xD04C, v);
    if (ty == 0x3E) return s.bit(0xD054, v);
    if (ty == 0x3F) return s.bit(0xD058, v);
    if (ty == 0x45) return s.bit(0xCE4C, v);
    if (ty == 0x41) return s.s16(0x49CEu + static_cast<size_t>(v) * 6u) != 0;
    if (ty == 0x42) {
        for (size_t i = 0; i < 0x211; ++i) {
            if (buf_s32(t.course(i) + 0x178) == v && s.s16(0x49CEu + i * 6u) == 0) return false;
        }
        return true;
    }
    if (ty == 0x43) return s.s16(0x49CCu + static_cast<size_t>(v) * 6u) != 0;
    if (ty == 0x44) {
        List m(s, kInbox, 0x1FC, 0x200, 0x204);
        const uint16_t n = s.u16(kInbox + 0x204);
        for (int pos = 0; pos < n; ++pos) {
            const size_t o = kInbox + 0x208 + static_cast<size_t>(m.data(pos)) * 0x3Cu;
            if (s.s32(o + 8) == v && s.u8(o) == 2) return true;
        }
        return false;
    }
    if (ty == 0x46) return s.bit(0xCE5C + 0x1E0, v);
    if (ty == 0x47) {
        int k = 1;
        while (k < 0x15) {
            if (s.s32(0xD0B4) < t.rank_thresholds[static_cast<size_t>(k - 1)]) break;
            ++k;
        }
        return k - 1 >= v;
    }
    if (ty == 0x48) return s.s32(0xD6C) >= v;
    if (ty == 0x49) {
        uint32_t cnt = 0;
        for (int32_t i = 0; i < 0x28; ++i) cnt += s.bit(0xCE5C + 0x1E0, i) ? 1u : 0u;
        return cnt >= static_cast<uint32_t>(v);
    }
    if (ty == 0x4A) return (s.s32(0x5838) / 0x15) >= v;
    if (ty == 0x4B) {
        const size_t off = 0xC88u + static_cast<size_t>(v) * 4u;
        return s.bit(off, 0) || s.bit(off, 1);
    }
    return ty > 0x4F;  // 0x40, 0x4C..0x4F: never
}

// FUN_002330B0
void log_gift(Sys& s, int32_t v, const DayClock& clock) {
    const int32_t n = s.s32(0x6AB4);
    s.w32(0x6AB4, static_cast<uint32_t>(n + 1));
    const size_t o = 0x5844u + static_cast<size_t>(n) * 0x10u;
    s.b[o + 0] = clock.sec;
    s.b[o + 1] = clock.min;
    s.b[o + 2] = clock.hour;
    s.b[o + 3] = clock.day;
    s.b[o + 4] = clock.month;
    s.b[o + 5] = clock.year;
    s.w32(o + 8, 0);
    s.w32(o + 0x0C, static_cast<uint32_t>(v));
    s.set_bit(0x6AB8, v);
}

// FUN_002396A0
void gain_car(Sys& s, uint16_t car_id, const DayTables& t) {
    s.set_bit(0x3BBC, static_cast<int32_t>(car_id));
    const uint8_t* db = t.car(car_id);
    if (buf_u32(db + 0x2E0) == 2 && s.u16(0xE44) != 0) {
        List cars(s, 0xD74, 0, 0xE40 - 0xD74, 0xE44 - 0xD74);
        const int n = s.u16(0xE44);
        for (int i = 0; i < n; ++i) {
            if (s.u16(0xE50 + static_cast<size_t>(cars.data(i)) * 0xD8u) == car_id) return;
        }
    }
    const bool special = buf_u32(db + 0x2E4) != 0;   // FUN_00327000
    s.set_bit(special ? 0x3C04 : 0x3BE0, static_cast<int32_t>(car_id));
}

// FUN_00235AC0
void apply_action(Sys& s, uint32_t ty, int32_t v, const DayTables& t, const DayClock& clock, const PerfFn& perf) {
    if (ty >= 1 && ty <= 0x14) {
        const size_t o = group_entry(static_cast<int>(ty - 1), v);
        s.w8(o, 1);                                   // FUN_00340880
        s.w32(o + 4, s.u32(0xD10));
    } else if (ty == 0x15) {
        const size_t o = 0x49D0u + static_cast<size_t>(v) * 6u;
        if (s.u8(o) == 0) s.w8(o, 1);
    } else if (ty == 0x16) {
        s.set_bit(0xCE44, v);
        if (v >= 0 && v < 0x14) s.set_bit(0xCE4C, v);
    } else if (ty == 0x17) {
        log_gift(s, v, clock);
    } else if (ty == 0x18) {
        send_mail(s, t, static_cast<uint32_t>(v), perf);
    } else if (ty == 0x19) {
        gain_car(s, static_cast<uint16_t>(v & 0xFFFF), t);
    } else if (ty == 0x1A) {
        s.set_bit(0x45EC, v);
    } else if (ty == 0x1C) {
        s.set_bit(0xD044, v);
    } else if (ty == 0x1D) {
        s.set_bit(0xD048, v);
    } else if (ty == 0x1B) {
        const int32_t c = v & 0xFF;
        if (!s.bit(0x49C4, c)) {
            s.w32(0xD18u + static_cast<size_t>(c) * 4u, 1);
            s.set_bit(0x49C4, c);
        }
    }
}

// FUN_002351E0
bool home_condition(const Sys& s, uint32_t ty, int32_t v) {
    if (ty == 1) return current_level(s) == v;
    if (ty == 2) return ((std::min(s.s32(0xD10), 999) - 1) % 28) + 1 == v;
    if (ty == 3) return s.bit(0xCE40, v);
    if (ty == 4) return s.s16(0x49CEu + static_cast<size_t>(v) * 6u) != 0;
    if (ty == 5) return static_cast<uint64_t>(static_cast<int64_t>(s.s16(0xE44))) >=
                        static_cast<uint64_t>(static_cast<int64_t>(v));
    if (ty == 6) return v == static_cast<int32_t>(s.u8(0xD14));
    if (ty == 7) return s.bit(0x8E98, v);
    if (ty == 8) return s.bit(0x49C4, v & 0xFF);
    if (ty >= 9 && ty <= 0x13) return s.u8(group_entry(static_cast<int>(ty - 8), v)) != 0;
    return false;
}

PopupRequest popup_args(int32_t i) {
    if (i <= 3) return {i, 0};
    if (i <= 5) return {4, i - 4};
    if (i <= 0x10) return {5, i - 6};
    if (i == 0x11) return {6, 0};
    if (i <= 0x14) return {7, i - 0x12};
    if (i <= 0x1C) return {8, i - 0x15};
    if (i == 0x1D) return {9, 0};
    if (i == 0x1E) return {10, 0};
    return {i, 0};
}

}  // namespace

bool formula_eval(uint32_t addr, const std::array<int32_t, 10>& a) {
    auto T = [&](size_t i) { return a[i] != 0; };
    switch (addr) {
        case 0x23C160: return true;
        case 0x23C170: return T(0) && T(1);
        case 0x23C190: return T(0) && !T(1);
        case 0x23C1B0: return T(0) && !T(1) && T(2);
        case 0x23C1E0: return !T(0) && !T(1) && T(2);
        case 0x23C210: return !(T(0) || T(1) || T(2)) && T(3);
        case 0x23C250: return (T(0) || T(1)) && !T(2) && !T(3) && T(4);
        case 0x23C2A0: return !T(0) && T(1);
        case 0x23C2C0: return !T(0) && (T(1) || T(2));
        case 0x23C2F0: return !T(0) && (T(1) || T(2) || T(3));
        case 0x23C330: return true;
        case 0x23C340: return T(0) && T(1);
        case 0x23C360: return T(0);
        case 0x23C370: return T(0) || T(1);
        case 0x23C390: return T(0) || T(1) || T(2);
        case 0x23C3C0: return T(0) && T(1) && T(2) && T(3);
        case 0x23C3F0: return T(0) && T(1) && T(2);
        case 0x23C420: return T(0) && T(1) && T(2) && T(3) && T(4) && T(5);
        case 0x23C470: return T(0) && T(1) && T(2) && T(3) && T(4);
        case 0x23C4B0: return T(0) && T(1) && T(2) && T(3) && T(4) && T(5) && T(6) && T(7) && T(8);
        case 0x23C520: return T(0) || T(1) || T(2) || T(3);
        case 0x23C550: return (T(0) || T(1)) && T(2);
        case 0x23C580: return T(0) || T(1) || T(2) || (T(3) && (T(4) || T(5)));
        case 0x23C5D0: return (T(0) && T(1) && T(2)) || (T(3) && (T(4) || T(5) || T(6)));
        case 0x23C630: return (T(0) && T(1)) || (T(2) && T(3));
        case 0x23C660: return (T(0) && T(1) && T(2)) || (T(3) && T(4) && T(5));
        case 0x23C6B0: return T(0) || T(1) || T(2) || (T(3) && (T(4) || T(5) || T(6)));
        case 0x23C710: return (T(1) || T(2)) && T(0);
        case 0x23C740: return T(0) && T(1) && T(2) && T(3) && T(4) && T(5) && T(6) && T(7);
        case 0x23C7A0: return T(0);
        default: return false;
    }
}

// FUN_002374D0
void apply_unlocks_impl(Sys& s, const DayTables& t, const DayClock& clock, const PerfFn& perf) {
    for (;;) {
        bool fired = false;
        for (const DayRule& rule : t.unlock_rules) {
            bool all_done = true;
            for (const auto& [at, av] : rule.actions) {
                if (!action_done(s, at, av)) {
                    all_done = false;
                    break;
                }
            }
            if (all_done) continue;
            std::array<int32_t, 10> a = t.unlock_defaults;
            bool skip = false;
            for (size_t i = 0; i < rule.conds.size(); ++i) {
                const auto [ct, cv] = rule.conds[i];
                if (ct >= 0x50u) {
                    skip = true;
                    break;
                }
                if (!unlock_condition(s, ct, cv, t)) a[i] = 0;
            }
            if (skip || !formula_eval(t.unlock_formulas[rule.formula], a)) continue;
            for (const auto& [at, av] : rule.actions) {
                if (at < 0x1Eu && !action_done(s, at, av)) {
                    apply_action(s, at, av, t, clock, perf);
                }
            }
            fired = true;
        }
        if (!fired) return;
    }
}

// FUN_00236DB0
std::vector<std::pair<uint32_t, int32_t>> eval_home_rules(const Sys& s, const DayTables& t,
                                                          const std::vector<uint32_t>& wanted) {
    std::vector<std::pair<uint32_t, int32_t>> out;
    const size_t limit = std::min<size_t>(t.home_rules.size(), 0x8Au);
    for (size_t r = 0; r < limit; ++r) {
        const DayRule& rule = t.home_rules[r];
        std::array<int32_t, 10> a = t.home_defaults;
        bool ok = true;
        for (size_t i = 0; i < rule.conds.size(); ++i) {
            const auto [ct, cv] = rule.conds[i];
            if (ct >= 0x14u) {
                ok = false;
                break;
            }
            if (!home_condition(s, ct, cv)) a[i] = 0;
        }
        if (!ok || !formula_eval(t.home_formulas[rule.formula], a)) continue;
        for (const auto& act : rule.actions) {
            if (std::find(wanted.begin(), wanted.end(), act.first) != wanted.end()) {
                out.push_back(act);
            }
        }
    }
    return out;
}

// FUN_002370C0
std::vector<PopupRequest> home_events_impl(Sys& s, const DayTables& t) {
    const auto found = eval_home_rules(s, t, {3u});
    std::vector<PopupRequest> out;
    out.reserve(found.size());
    for (const auto& [at, i] : found) {
        (void)at;
        s.set_bit(0xCE40, i);
        const PopupRequest req = popup_args(i);
        event_push(s, 10, 1, static_cast<uint32_t>(req.index), 1, static_cast<uint32_t>(req.param), 0, 0);
        out.push_back(req);
    }
    return out;
}

}  // namespace game::day_impl
