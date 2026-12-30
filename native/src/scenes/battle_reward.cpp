#include "scenes/battle_reward.h"

#include <algorithm>
#include <array>
#include <cstring>

#include "game/day_internal.h"
#include "game/part_change.h"
#include "platform/log.h"
#include "scenes/parking_state.h"

namespace garage {
namespace {

using game::day_impl::Sys;

constexpr int32_t kCpCap = 999999999;
constexpr size_t kHistory = 0x1C, kLevelFlags = 0xC88, kPrizes = 0xCE5C;
constexpr size_t kEventNodes = game::day_impl::kEvents + 0x8C;

// Fans won (FUN_00327F00) and lost (FUN_00327E50), and the odds of the message after a win, by mark.
constexpr int kFansWon[16] = {1, 1, 2, 3, 5, 3, 10, 40, 20, 2, 30, 30, 30, 30, 15, 10};
constexpr int kFansLost[16] = {2, 2, 4, 6, 6, 6, 25, 50, 5, 10, 100, 100, 100, 100, 15, 10};
constexpr int kOddsStronger[16] = {10, 10, 15, 35, 20, 20, 1, 1, 16, 50, 100, 100, 120, 255, 75, 75};
constexpr int kOddsWeaker[16] = {40, 40, 45, 100, 70, 55, 1, 1, 50, 255, 400, 400, 1000, 300, 300, 1000};

int32_t le32s(const uint8_t* p) { return static_cast<int32_t>(static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24)); }

void add(Sys& s, size_t o, int32_t v) { s.w32(o, static_cast<uint32_t>(s.s32(o) + v)); }
void add16(Sys& s, size_t o) { s.w16(o, static_cast<uint32_t>(s.u16(o) + 1u)); }
void mark_bit(Sys& s, size_t o, int mark) { s.w32(o, s.u32(o) | (1u << (mark & 31))); }

size_t level_flags(const Sys& s) { return kLevelFlags + 4u * static_cast<size_t>(game::day_impl::current_level(s)); }

// FUN_00352B60 / FUN_003528C0: totals, this week, today, by rival and by level; `first` = no earlier win (loss).
void record_history(Sys& s, int rival, int mark, bool win, bool first) {
    const size_t k = win ? 0 : 2, b = win ? 0 : 4, h = kHistory;
    add16(s, h + 0x08 + k);
    if (first) mark_bit(s, h + b, mark);
    if (mark == 15) s.w16(h + 0xC50 + k, static_cast<uint32_t>(rival));
    if (mark == 14) s.w16(h + 0xC54 + k, static_cast<uint32_t>(rival));
    add16(s, h + 0xBAC + k);
    if (first) mark_bit(s, h + 0xBA4 + b, mark);
    if (win && mark == 3) add16(s, h + 0xC24);
    if (!win && mark == 12) add16(s, h + 0xC2A);
    if (!win && mark == 11) add16(s, h + 0xC26);
    if (!win && mark == 10) add16(s, h + 0xC28);
    add16(s, h + 0x44 + k);
    if (first) mark_bit(s, h + 0x3C + b, mark);
    const size_t met = h + 0x5E0 + 4 * static_cast<size_t>(rival) + (win ? 2 : 0);
    s.w16(met, static_cast<uint32_t>(std::min(s.s16(met) + 1, 999)));
    const uint32_t n = s.u32(h + 0x5DC);
    bool known = false;
    for (uint32_t i = 0; i < n && !known; ++i) known = s.s32(h + 0x48 + 4u * i) == rival;
    if (!known && n < (0x5DC - 0x48) / 4) {
        s.w32(h + 0x48 + 4u * n, static_cast<uint32_t>(rival));
        s.w32(h + 0x5DC, n + 1);
    }
    add16(s, h + 0xC34 + k);
    if (first) mark_bit(s, h + 0xC2C + b, mark);
}

// FUN_00239E70: the level is failed (bit 0: a rival lost to too often, bit 1: too few wins); a fifth of the fans leave.
void fail_level(Sys& s, int bit, int rival) {
    if (game::day_impl::current_level(s) >= 4 || s.s32(4) != 0) return;
    const size_t flags = level_flags(s);
    if ((s.u32(flags) & 3u) == 0) {
        s.w8(0xCD0, s.u8(0x17));
        s.w8(0xCD1, s.u8(0x18));
    }
    s.w32(0xC10, 1);
    s.set_bit(flags, bit);
    const int32_t fans = s.s32(0xD6C);
    s.w32(0xD6C, static_cast<uint32_t>(std::max(0, fans - static_cast<int32_t>(static_cast<float>(fans) * 0.2f))));
    if (bit == 0) s.set_bit(0xCA0, rival);
}

void check_win_rate(Sys& s) {
    const int won = s.s16(0xC50), lost = s.s16(0xC52);
    if ((s.u32(level_flags(s)) & 2u) == 0 && won + lost > 9 && static_cast<float>(won) / static_cast<float>(won + lost) < 0.2f) fail_level(s, 1, 0);
}

// FUN_0023A1B0: the slasher of the level is beaten.
void clear_level(Sys& s) {
    for (size_t o = 0xC48; o < 0xC54; o += 4) s.w32(o, 0);
    const bool failed = (s.u32(level_flags(s)) & 3u) != 0;
    if (failed) {
        s.w8(0x17, s.u8(0xCD0));
        s.w8(0x18, s.u8(0xCD1));
    }
    s.w32(0x5680, s.u32(0x5680) | 0x10u);
    for (size_t o = 0xCA0; o < 0xCD0; o += 4) s.w32(o, 0);
    static constexpr int32_t kBonus[2][4] = {{0, 1500, 2500, 3500}, {0, 3900, 6500, 9100}};
    const int lv = game::day_impl::current_level(s);
    if (lv >= 1 && lv <= 3) s.w32(0xD70, static_cast<uint32_t>(std::min(kCpCap, s.s32(0xD70) + kBonus[failed ? 1 : 0][lv])));
}

void remove_challenge(Sys& s, int rival) {
    game::day_impl::List q(s, game::day_impl::kEvents, 0x80, 0x84, 0x88);
    for (int i = 0; i < q.size(); ++i) {
        const size_t o = kEventNodes + 0x1Cu * static_cast<size_t>(q.data(i));
        if (s.u8(o) != 3 || s.s32(o + 8) != rival) continue;
        q.remove(i);
        return;
    }
}

int32_t price_of(const RivalStake& st, const game::DealerData& d) {
    if (st.type == 1) return st.value < d.part_price.size() ? static_cast<int32_t>(d.part_price[st.value]) : 0;
    if (st.type == 2 || st.type == 3) {
        const auto rec = game::new_car_record(static_cast<int>(st.value), 0, d.car_db);
        return le32s(rec.data() + 0xD4);
    }
    return st.type == 4 || st.type == 5 ? static_cast<int32_t>(st.value) : 0;
}

void take_from_parking(Sys& s, int rival) {
    for (size_t i = 0; i < static_cast<size_t>(kParkingAreas * kParkingSlots); ++i)
        if (s.s32(0x5258 + 4 * i) == rival) s.w32(0x5258 + 4 * i, 0xFFFFFFFFu);
}

void win_stake(saveio::SaveData& save, const game::DealerData& prices, const RivalStake& st, int32_t cp, std::vector<WonItem>& won) {
    Sys s(save.sys);
    if (st.type == 2 || st.type == 3) {
        grant_car(save, prices, static_cast<int>(st.value), won);
    } else if (st.type == 1) {
        grant_part(save, static_cast<int>(st.value), won);
    } else {
        add(s, 0xC28, cp);
        add(s, 0xC78, cp);
        s.w32(0xD70, static_cast<uint32_t>(std::min(kCpCap, s.s32(0xD70) + cp)));
    }
}

}  // namespace

bool current_level_failed(const saveio::SaveData& save) {
    if (!save.usable()) return false;
    auto& buf = const_cast<std::vector<uint8_t>&>(save.sys);
    const Sys s(buf);
    return (s.u32(level_flags(s)) & 3u) != 0;
}

void take_from_parking(saveio::SaveData& save, int rival) {
    if (!save.usable()) return;
    Sys s(save.sys);
    take_from_parking(s, rival);
}

bool grant_prize(saveio::SaveData& save, int prize_id, int32_t source_id, std::vector<WonItem>& won) {
    if (!save.usable() || prize_id < 0 || prize_id >= 40) return false;
    Sys s(save.sys);
    // FUN_003531E0
    add(s, 0xC3C, 1);
    const size_t o = kPrizes + 12u * static_cast<size_t>(prize_id);
    s.set_bit(kPrizes + 0x1E0, prize_id);
    s.w8(o, 0);
    s.w32(o + 4, static_cast<uint32_t>(source_id));
    s.w32(o + 8, s.u32(0xD10));
    won.push_back({WonItem::Kind::kPrize, prize_id});
    log_info("battle: prize %d won", prize_id);
    return true;
}

void grant_part(saveio::SaveData& save, int part_id, std::vector<WonItem>& won) {
    if (!save.usable()) return;
    Sys s(save.sys);
    add(s, 0xC38, 1);
    game::store_add(save, part_id);
    won.push_back({WonItem::Kind::kPart, part_id});
    log_info("battle: part %d won", part_id);
}

bool grant_car(saveio::SaveData& save, const game::DealerData& prices, int car_id, std::vector<WonItem>& won) {
    if (!save.usable()) return false;
    Sys s(save.sys);
    const uint32_t bought = s.u32(0xC1C), story = s.u32(0x5680);
    const bool ok = game::add_car(save, game::new_car_record(car_id, 0, prices.car_db), false, prices.car_db);
    s.w32(0xC1C, bought);   // these two count the cars that were bought
    s.w32(0x5680, story);
    if (ok) won.push_back({WonItem::Kind::kCar, save.owned_cars() - 1});
    log_info("battle: car %d won%s", car_id, ok ? "" : ", but the garage is full");
    return ok;
}

void apply_battle_result(saveio::SaveData& save, const RivalTable& rivals, const game::DealerData& prices, const BattleOutcome& r,
                         uint32_t& rng, std::vector<WonItem>& won) {
    if (!save.usable() || r.rival_id < 0 || r.rival_id >= RivalTable::kCount) return;
    const uint8_t* raw = rivals.raw_row(r.rival_id);
    const size_t row = 0x49CC + 6 * static_cast<size_t>(r.rival_id);
    if (!raw || save.sys.size() < kEventNodes + 32 * 0x1C) return;
    Sys s(save.sys);
    const auto& rival = rivals.rival(r.rival_id);
    const int mark = raw[0x17D] & 15;

    // FUN_0022C2F0: distance, and the mean of the SP left (kind 0).
    s.wf32(0xC84, s.f32_at(0xC84) + r.distance_km);
    if (const uint8_t* car = save.car_record()) {
        float km = 0.0f;
        std::memcpy(&km, car + 0xCC, 4);
        km += r.distance_km;
        uint8_t raw_km[4];
        std::memcpy(raw_km, &km, 4);
        for (size_t i = 0; i < 4; ++i) save.set_car_byte(0xCC + i, raw_km[i]);
    }
    if (r.battle_kind == 0) {
        const uint32_t n = s.u32(0xC60);
        s.wf32(0xC5C, (s.f32_at(0xC5C) * static_cast<float>(n) + static_cast<float>(r.final_sp) / 12000.0f) / static_cast<float>(n + 1));
        s.w32(0xC60, n + 1);
    }

    const RivalStake stake = rival_stake(save, rivals, r.rival_id);
    const int32_t value = price_of(stake, prices);
    const int wins = s.s16(row + 2), losses = s.s16(row);
    const int leader = mark == 1 ? find_team_leader(rivals, rival.team) : -1;

    if (!r.win) {   // FUN_00234A00
        s.w32(0xD6C, static_cast<uint32_t>(std::max(0, s.s32(0xD6C) - kFansLost[mark])));
        record_history(s, r.rival_id, mark, false, losses == 0);
        if (s.u8(row + 4) < 2) s.w8(row + 4, 2);
        const int lost = std::min(losses + 1, 999);
        s.w16(row, static_cast<uint32_t>(lost));
        check_win_rate(s);
        add(s, 0xC2C, value);   // a part or a car at stake is paid for with its price
        add(s, 0xC7C, value);
        s.w32(0xD70, static_cast<uint32_t>(std::max(0, s.s32(0xD70) - value)));
        if (wins == 0 && game::day_impl::course_level(rival.course) == game::day_impl::current_level(s)) {
            const int limit = mark == 9 ? 10 : (mark <= 5 || mark == 8 || mark >= 14) ? 5 : 0;
            if (limit != 0 && lost == limit) fail_level(s, 0, r.rival_id);
        }
        if (mark == 3 || mark == 4 || mark == 6 || mark == 14 || mark == 15) take_from_parking(s, r.rival_id);
        log_info("battle: lost to %d (mark %d, stake %u/%u): CP %d, fans %d, %.2f km", r.rival_id, mark, stake.type, stake.value, s.s32(0xD70), s.s32(0xD6C), static_cast<double>(r.distance_km));
        return;
    }

    // A member of a team stays until the leader has been beaten; the first win over a leader sends the whole team home.
    const bool stays = leader >= 0 && s.s16(0x49CC + 6 * static_cast<size_t>(leader) + 2) == 0;
    if (mark == 2 && wins == 0)
        for (int id = 0; id < RivalTable::kCount; ++id)
            if (rivals.rival(id).team == rival.team) take_from_parking(s, id);

    // FUN_00233A90
    remove_challenge(s, r.rival_id);
    const int fans = (s.u32(level_flags(s)) & 3u) != 0 ? 1 : kFansWon[mark];
    add(s, 0xC30, fans);
    add(s, 0xD6C, fans);
    bool known = false;
    if (s.u8(row + 4) < 3) {
        game::day_impl::Rand rand(rng);
        if (rand() % static_cast<uint32_t>((r.power_diff > 0.0f ? kOddsStronger : kOddsWeaker)[mark]) == 0) {
            s.w8(row + 4, 3);
            known = true;   // event 8 of the original, taken from its queue by the pages after the race
        }
    }
    record_history(s, r.rival_id, mark, true, wins == 0);
    if (s.u8(row + 4) < 2) s.w8(row + 4, 2);
    s.w16(row + 2, static_cast<uint32_t>(std::min(wins + 1, 999)));
    check_win_rate(s);
    const int32_t cp = mark == 1 ? 0 : value;   // the members of a team race for nothing
    if (wins != 0) {
        add(s, 0xC28, cp);
        add(s, 0xC78, cp);
        s.w32(0xD70, static_cast<uint32_t>(std::min(kCpCap, s.s32(0xD70) + cp)));
    } else {
        win_stake(save, prices, stake, cp, won);
        const int32_t prize = le32s(raw + 8);
        grant_prize(save, prize, r.rival_id, won);
        if (mark == 9 && game::day_impl::course_level(rival.course) == game::day_impl::current_level(s)) clear_level(s);
        if (mark == 10) s.w32(0xCD4, s.u32(0xCD4) | 2u);
        if (mark == 11) s.w32(0xCD4, s.u32(0xCD4) | 1u);
        if (mark == 12) s.w32(0xCD4, s.u32(0xCD4) | 4u);
    }
    if (known) won.push_back({WonItem::Kind::kRival, r.rival_id});
    if (!stays) take_from_parking(s, r.rival_id);
    log_info("battle: won against %d (mark %d, stake %u/%u): CP %d, fans %d, %.2f km", r.rival_id, mark, stake.type, stake.value, s.s32(0xD70), s.s32(0xD6C), static_cast<double>(r.distance_km));
}

}  // namespace garage
