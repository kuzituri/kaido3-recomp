#include "game/day_advance.h"
#include "game/day_internal.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>

namespace game {
namespace day_impl {

// ---------------------------------------------------------------------------------------------------- events
void events_clear(Sys& s) {
    List(s, kEvents, 0x80, 0x84, 0x88).reset(32);
    for (size_t o : {0x7Cu, 0x84u, 0x86u, 0x82u}) s.w16(kEvents + o, 0xFFFFu);
    s.w16(kEvents + 0x80u, 0);
    s.w16(kEvents + 0x88u, 0);
}

// FUN_0022CDE0
void event_push(Sys& s, uint8_t kind, uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t w4, uint32_t w5) {
    List q(s, kEvents, 0x80, 0x84, 0x88);
    const size_t o = kEvents + 0x8C + static_cast<size_t>(q.insert(q.size())) * 0x1Cu;
    s.w8(o, kind);
    s.w32(o + 4, w0);
    s.w32(o + 8, w1);
    s.w32(o + 12, w2);
    s.w32(o + 16, w3);
    s.w32(o + 20, w4);
    s.w32(o + 24, w5);
}

namespace {

// ---------------------------------------------------------------------------------------------------- weather
// FUN_00328010
uint8_t weather_for_day(int32_t day, Rand& rng, const DayTables& t) {
    const size_t off = static_cast<size_t>(((day - 1) / 28) % 12) * 3u;
    if (rng() % t.weather_divisors[off] == 0) return 3;
    if (rng() % t.weather_divisors[off + 1] == 0) return 2;
    return rng() % t.weather_divisors[off + 2] != 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------- day -> night
// FUN_0022E9C0
void night_rivals(Sys& s, Rand& rng) {
    uint32_t courses = course_mask(s);
    for (size_t i = 0; i < 11; ++i) s.w32(0xCE4u + 4u * i, 0);
    const uint8_t w = s.u8(0xCD8);
    if (w == 2 || w == 3) courses &= 0xFFFFF8FFu;
    const int lv = current_level(s);
    int n = 0;
    if (lv == 5) n = static_cast<int>(rng() % 6u) + 6;
    else if (lv == 4) n = static_cast<int>(rng() & 3u) + 5;
    else if (lv == 3) n = static_cast<int>(rng() % 6u) + 3;
    else if (lv == 2) n = static_cast<int>(rng() % 6u);
    else n = static_cast<int>(rng() % 3u);

    for (;;) {
        const auto pool = bits_below(courses, 21);
        if (pool.empty()) return;
        --n;
        if (n < 0) return;
        const int c = pool[rng() % pool.size()];
        courses &= ~(1u << c);
        int k = 0;
        if (lv >= 4) k = 2;
        else if (lv == 3) k = static_cast<int>(rng() & 1u) + 1;
        else if (lv == 2) k = static_cast<int>(rng() % 3u);
        else k = static_cast<int>(rng() & 1u);
        uint32_t spots = 0x7Fu & ~(c == 8 ? 0x40u : 0u);
        while (spots != 0) {
            --k;
            if (k < 0) break;
            const auto left = bits_below(spots, 7);
            const int idx = left[rng() % left.size()];
            s.set_bit(0xCE4u + 4u * static_cast<size_t>(c), idx + 1);
            spots &= ~(1u << idx);
        }
    }
}

// ---------------------------------------------------------------------------------------------------- counters
void count_days(Sys& s) {
    for (int i : bits_below(s.u32(0x49C4), 0x15)) {
        const size_t o = 0xD18u + 4u * static_cast<size_t>(i);
        s.w32(o, s.u32(o) + 1u);
    }
    List cars(s, 0xD74, 0, 0xE40 - 0xD74, 0xE44 - 0xD74);
    const int n = s.u16(0xE44);
    for (int pos = 0; pos < n; ++pos) {
        const size_t rec = 0xE48u + static_cast<size_t>(cars.data(pos)) * 0xD8u;
        s.w32(rec + 0xD0u, s.u32(rec + 0xD0u) + 1u);
    }
    if (s.s32(0x387C) == -1) s.w32(0x3950, s.u32(0x3950) + 1u);
    s.w32(0x5254, 0);
}

// ---------------------------------------------------------------------------------------------------- story rival
// FUN_0032B790
bool story_next_car(Sys& s, int lv, const DayTables& t, Rand& rng) {
    if (lv < 2) return false;
    const uint32_t left = s.u32(kStory + 0x10) & (0x1Fu << ((lv - 2) * 5));
    const auto ids = bits_below(left, 0x14);
    if (ids.empty()) return false;
    const int k = ids[rng() % ids.size()];
    const uint8_t grade = s.u8(kStory);
    if (grade <= 2) {
        static constexpr uint16_t kBase[3] = {0x1BFu, 0x1D3u, 0x1E7u};
        s.w16(kStory + 0x0E, static_cast<uint32_t>(kBase[grade] + k));
    }
    CarRec rec = record_for_course_entry(t, s.u16(kStory + 0x0E));
    s.w32(kStory + 0x10, s.u32(kStory + 0x10) & ~(1u << k));
    rare_tune(rec, s, t, rng);
    copy_record(s, kStory + 0x18, rec);
    s.w8(kStory + 6, 6);
    return true;
}

// FUN_0032B5C0
void story_move(Sys& s, const DayTables& t, Rand& rng) {
    const uint32_t courses = course_mask(s);
    s.w8(kStory + 7, 6);
    s.w8(kStory + 4, rng() % 3u);
    if (s.u8(kStory + 1) == 6) s.w8(kStory + 4, 2);
    const auto ids = bits_below(courses, 0x15);
    s.w8(kStory + 2, static_cast<uint32_t>(ids[rng() % ids.size()]));
    const int cat = t.story_part_cats[rng() & 0xFu];
    const PartGroup& g = t.part_groups[static_cast<size_t>(cat)];
    DecodedPart p{cat, 0, static_cast<int>(rng() % g.n2), 0, 0};
    p.c = static_cast<int>(rng() % g.n3);
    p.d = g.n4;
    int pid = static_cast<int>(part_encode(t, p));
    for (;;) {
        --pid;
        if (pid < 0 || s.bit(0x45EC, pid)) break;
    }
    s.w16(kStory + 0x0C, static_cast<uint32_t>(pid));
}

// FUN_0032B9D0
bool story_tick(Sys& s, Rand& rng) {
    for (size_t o : {5u, 6u, 7u}) {
        const int v = static_cast<int>(s.s8(kStory + o)) - 1;
        s.w8(kStory + o, static_cast<uint32_t>(std::max(v, 0)));
    }
    s.w8(kStory + 0x0B, rng() % 0x14u);
    s.w32(kStory + 0x14, s.u32(kStory + 0x14) & 0xFFFFFFE3u);
    if (s.u8(kStory + 5) == 0) {
        s.w8(kStory + 5, 7);
        return true;
    }
    return false;
}

// FUN_0022E4B0
void story_first_meeting(Sys& s, const DayTables& t, Rand& rng, const PerfFn& perf) {
    s.w8(kStory + 5, static_cast<uint32_t>(0x0E - ((s.s32(0xD10) - 1) % 7)));   // FUN_0032BAB0
    s.w8(kStory + 0x0B, rng() % 0x14u);
    s.w8(kStory + 3, 0);
    s.w32(kStory + 0x14, 0);
    story_next_car(s, current_level(s), t, rng);
    s.w8(kStory + 6, 0);
    s.w8(kStory + 7, 0);
    send_mail(s, t, static_cast<uint32_t>(s.u8(kStory) + 0x73u), perf);
}

std::pair<int, int> story_gossip_set(const Sys& s) {
    if (!(s.s16(0xC42) < 3 && s.s16(0xC44) < 3 && s.s16(0xC46) < 3)) return {0x14, 0x17};
    const uint32_t f0 = s.u32(0xBC0);
    const uint32_t f1 = s.u32(0xBC4);
    const struct { bool hit; int first; } kTests[] = {
        {(f0 & 0x8000u) != 0, 0x17},  {(f1 & 0x8000u) != 0, 0x1A},  {(f0 & 0x4000u) != 0, 0x1D},
        {(f1 & 0x4000u) != 0, 0x20},  {(f0 & 0x200u) != 0, 0x23},   {(f1 & 0x200u) != 0, 0x26},
        {s.s16(0xC40) >= 5, 0x29},    {s.s16(0xBC8) >= 0x32, 0x2C}, {s.s16(0xBCA) >= 0x1E, 0x2F},
        {s.s32(0xBCC + 24) >= 2, 0x32}, {s.s32(0xBCC + 12) >= 3, 0x35}, {s.s32(0xBCC) >= 10, 0x38},
        {s.s32(0xC34) >= 0x32, 0x3B}, {s.s32(0xC0C) != 0, 0x3E},    {s.s32(0xC30) >= 0x28, 0x41},
        {s.s32(0xC3C) >= 10, 0x44},   {s.s32(0xC1C) >= 3, 0x47},    {s.s32(0xC38) >= 5, 0x4A},
        {s.s32(0xC2C) >= 10000, 0x4D}};
    for (const auto& test : kTests) {
        if (test.hit) return {test.first, test.first + 3};
    }
    if (s.s16(0xBC8) == 0 && s.s16(0xBCA) == 0) return {0x50, 0x53};
    if (s.s32(0xC28) >= 10000) return {0x53, 0x56};
    if (s.s32(0xC10) != 0) return {0x56, 0x59};
    return {0x59, 0x63};
}

// FUN_00231D50
void story_gossip(Sys& s, const DayTables& t, Rand& rng, const PerfFn& perf) {
    const uint8_t grade = s.u8(kStory);
    const std::pair<int, int> ranges[3] = {{0, 10}, story_gossip_set(s), {10, 20}};
    std::vector<MailArg> args;
    args.reserve(3);
    for (size_t i = 0; i < 3; ++i) {
        std::vector<int> pool;
        const uint8_t last = s.u8(kStory + 8u + i);
        for (int k = ranges[i].first; k < ranges[i].second; ++k) {
            if (k != static_cast<int>(last)) pool.push_back(k);
        }
        const int line = pool[rng() % pool.size()];
        s.w8(kStory + 8u + i, static_cast<uint32_t>(line));
        const uint8_t* types = t.story_args[grade].data() + static_cast<size_t>(line) * 3u;   // FUN_0031F7B0
        args.push_back(mail_args(s, t, types, static_cast<uint32_t>(line), perf));
    }
    mail_add(s, kInbox2, make_mail(s, t, static_cast<uint32_t>(grade + 0x7Cu), args));
}

float ratio_of(int32_t a, int32_t b) {
    float v = 0.0f;
    int32_t n = 0;
    if (a != 0) {
        v = fdiv(f32(static_cast<double>(a)), f32(static_cast<double>(a)));
        n = a;
    }
    if (b != 0 && n + b != 0) {
        const float p0 = f32(static_cast<double>(v) * static_cast<double>(f32(static_cast<double>(n))));
        const float p1 = f32(0.0 * static_cast<double>(f32(static_cast<double>(b))));
        v = fdiv(f32(static_cast<double>(p0) + static_cast<double>(p1)), f32(static_cast<double>(n + b)));
    }
    return v;
}

bool at_least(float v, double c) {
    const float cf = static_cast<float>(c);
    const float eps = static_cast<float>(1e-6);
    return std::fabs(f32(static_cast<double>(v) - static_cast<double>(cf))) <= eps || v > cf;
}

// FUN_0022D7C0
void story_rival(Sys& s, const DayTables& t, Rand& rng, const PerfFn& perf) {
    uint8_t state = s.u8(kStory + 1);
    const bool bit012 = s.bit(0xCD4, 0) || s.bit(0xCD4, 1) || s.bit(0xCD4, 2);
    if (bit012 && state >= 2 && state <= 5) {
        const uint32_t msg = static_cast<uint32_t>(s.u8(kStory) + 0x76u);
        mail_close(s, msg);
        s.w8(kStory + 1, 6);
        story_next_car(s, current_level(s), t, rng);
        story_move(s, t, rng);
        send_mail(s, t, static_cast<uint32_t>(s.u8(kStory) + 0x76u), perf);
        return;
    }
    if (state == 0) {
        if (current_level(s) < 2) return;
        const float ratio = ratio_of(s.s16(0x24), s.s16(0x26));
        s.w8(kStory + 1, 1);
        const float eps = static_cast<float>(1e-6);
        uint8_t grade = 2;
        if (std::fabs(f32(static_cast<double>(ratio) - 1.0)) <= eps) grade = 0;
        else if (at_least(ratio, 0.8)) grade = 1;
        s.w8(kStory, grade);
        return;
    }
    if (state == 1) {
        if (s.s16(0x60) < 1 && s.s32(0xB90) < 1) return;
        story_first_meeting(s, t, rng, perf);
        s.w8(kStory + 1, 2);
        return;
    }
    if (state >= 6) return;
    if (state == 2) {
        const uint32_t flags = s.u32(kStory + 0x14);
        const bool move = ((flags & 4u) != 0 && rng() % 3u == 0) ||
                          ((flags & 8u) != 0 && rng() % 5u == 0) ||
                          ((flags & 0x10u) != 0);
        bool worry = true;
        if ((s.u32(0x58) & 0x200u) == 0) {
            if ((flags & 1u) == 0 && s.s32(0xD6C) >= 500) {
                s.w32(kStory + 0x14, flags | 1u);
            } else if ((flags & 2u) == 0 && s.s16(0x24) < s.s16(0x26)) {
                s.w32(kStory + 0x14, flags | 2u);
            } else if (s.s32(0xB90 + 12) == 0 && s.s32(0xB90 + 24) == 0) {
                worry = (s.u32(0x58) & 0xC000u) != 0;
            }
        }
        bool found = false;
        if (move && s.u8(kStory + 6) == 0 && story_next_car(s, current_level(s), t, rng)) {
            send_mail(s, t, static_cast<uint32_t>(s.u8(kStory) + 0x79u), perf);
            s.w8(kStory + 1, 3);
            found = true;
        }
        if (!found && worry) state = 3;
    }
    if (state == 3) {
        if (s.u8(kStory + 7) == 0) {
            s.w8(kStory + 1, 4);
            story_move(s, t, rng);
            if (s.u8(kStory + 4) == 2) send_mail(s, t, static_cast<uint32_t>(s.u8(kStory) + 0x76u), perf);
        } else {
            s.w8(kStory + 1, 2);
        }
    } else if (state == 4) {
        if (s.u8(kStory + 7) == 0) {
            mail_close(s, static_cast<uint32_t>(s.u8(kStory) + 0x76u));
            s.w8(kStory + 1, 2);
        }
    } else if (state == 5) {
        if (s.u8(kStory + 7) == 0) s.w8(kStory + 1, 2);
    }
    if (story_tick(s, rng)) story_gossip(s, t, rng, perf);
}

// ---------------------------------------------------------------------------------------------------- dealer cars
// FUN_002378F0
void dealer_cars(Sys& s, const DayTables& t) {
    const int lv = current_level(s);
    constexpr size_t kBase = 0x4270;
    List lst(s, kBase, 0x10, 0x14, 0x18);
    lst.reset(4);
    s.w16(kBase + 4u * 3u, 0xFFFFu);
    s.w16(kBase + 0x10u, 0);
    for (size_t o : {0x0Cu, 0x12u, 0x14u, 0x16u}) s.w16(kBase + o, 0xFFFFu);
    s.w16(kBase + 0x18u, 0);
    for (int i = 0; i < 4; ++i) {
        const CarRec rec = record_for_course_entry(t, static_cast<size_t>((lv - 1) * 4 + 0x1FB + i));
        const size_t o = kBase + 0x1Cu + static_cast<size_t>(lst.insert(lst.size())) * 0xD8u;
        copy_record(s, o, rec);
    }
}

// ---------------------------------------------------------------------------------------------------- lineups
bool calendar_match(const Sys& s, uint32_t when) {
    const int32_t d = s.s32(0xD10) - 1;
    if (((when >> ((d % 7) & 31)) & 1u) == 0) return false;
    if ((when & (0x80u << (((d / 7) % 4) & 31))) == 0) return false;
    if ((when & (0x800u << (((d / 28) % 12) & 31))) == 0) return false;
    const uint8_t w = s.u8(0xCD8);
    return w > 3 || (when & (0x800000u << w)) != 0;
}

// FUN_002318D0
bool rival_available(const Sys& s, int kind, size_t i, const DayTables& t) {
    if (kind == 0) return true;
    if (!s.bit(kind == 2 ? 0xD048u : 0xD044u, static_cast<int32_t>(i))) return false;
    const uint8_t* r = t.rival(kind, i);
    const int32_t first = buf_s32(r);
    const uint32_t when = buf_u32(r + 4);
    return first != 0 || calendar_match(s, when);
}

// FUN_0022E6B0
void lineup(Sys& s, int course, int slot, const DayTables& t, Rand& rng) {
    const size_t o = 0x52D0u + static_cast<size_t>(course) * 0x54u + static_cast<size_t>(slot) * 0x1Cu;
    std::memset(s.b.data() + o, 0xFF, 28);                         // FUN_0032DB30
    int n = 5;
    bool rivals_here = false;
    if (slot != 0) {
        const size_t count = slot == 2 ? 10u : 0x1Eu;
        for (size_t i = 0; i < count; ++i) {
            if (rival_available(s, slot, i, t) && t.rival(slot, i)[0x14] == static_cast<uint8_t>(course)) {
                rivals_here = true;
                break;
            }
        }
        if (course == static_cast<int>(s.u8(kStory + 3)) && s.u8(kStory + 1) != 8) {
            n = 4;
            s.w32(o + 0x18u, static_cast<uint32_t>(static_cast<int32_t>(s.s16(kStory + 0x0E))));
        }
    }
    auto of_kind = [&](uint32_t flag) {
        std::vector<uint32_t> out;
        for (uint32_t i = 0; i < 0x165u; ++i) {
            const uint8_t* r = t.course(i);
            if (r[0x48] == static_cast<uint8_t>(course) && (buf_u32(r + 0x38) & flag) != 0) {
                out.push_back(i);
            }
        }
        return out;
    };
    std::vector<uint32_t> lists[4];
    if (rivals_here) {
        if (slot == 2) lists[1] = of_kind(0x100u);
        else lists[2] = of_kind(0x80u);
    }
    lists[3] = of_kind(0x40u);
    for (auto& pool : lists) {
        while (!pool.empty() && n > 0) {
            --n;
            const size_t idx = rng() % pool.size();
            s.w32(o + 4u * static_cast<size_t>(n), pool[idx]);
            pool.erase(pool.begin() + static_cast<ptrdiff_t>(idx));
        }
    }
}

// ---------------------------------------------------------------------------------------------------- events
// FUN_00230350
bool event_today(const Sys& s, const uint8_t* rec) {
    const size_t car = current_car(s);
    const uint32_t when = buf_u32(rec + 0x34);
    const uint8_t hour = s.u8(0xD14);
    if (hour == 1 && (when & 0x10000000u) == 0) return false;
    if (hour == 0 && (when & 0x08000000u) == 0) return false;
    if (!calendar_match(s, when)) return false;
    if (s.s32(0xD6C) < buf_s16(rec + 0x3C)) return false;
    for (size_t i = 0; i < 5; ++i) {
        const int16_t c = buf_s16(rec + 0x3E + 2u * i);
        if (c == -1 || c == static_cast<int16_t>(s.u16(car + 8u))) return true;
    }
    return false;
}

// FUN_0022CF70 bit 0
void story_events(Sys& s) {
    const uint8_t state = s.u8(kStory + 1);
    const uint8_t kind = s.u8(kStory + 4);
    const uint32_t car = static_cast<uint32_t>(static_cast<int32_t>(s.s16(kStory + 0x0E)));
    if (state == 5 || state == 7) {
        if (kind == 2) event_push(s, 3, 1, s.u8(kStory + 2), 1, 1, 1, car);
        else if (kind == 0 || kind == 1) event_push(s, 3, 1, s.u8(kStory + 2), 1, 0, 1, car);
    } else if ((state == 4 || state == 6) && kind != 2) {
        event_push(s, 2, 1, kind == 1 ? 0u : 2u, 1, car, 0, 0);
    }
}

// FUN_0022CF70 bit 1
void course_events(Sys& s, const DayTables& t) {
    for (uint32_t i = 0; i < 0x165u; ++i) {
        const uint8_t* rec = t.course(i);
        const uint32_t when = buf_u32(rec + 0x38);
        const size_t state = 0x49CCu + 6u * i;
        if (!((when & 0xEu) != 0 && s.bit(0x49C4, rec[0x48]) && event_today(s, rec) &&
              s.u8(state + 4u) != 0 && s.s16(state + 2u) == 0 && rec[0x17D] != 1)) {
            continue;
        }
        for (size_t k = 0; k < 3; ++k) {
            const uint32_t flag = t.course_event_types[2u * k];
            const uint32_t value = t.course_event_types[2u * k + 1u];
            if ((flag & when) != 0) event_push(s, 2, 1, value, 1, i, 0, 0);
        }
    }
}

// FUN_0022CF70 bit 3 (FUN_00230600)
void dealer_news(Sys& s, const DayTables& t) {
    std::vector<std::pair<const uint8_t*, uint32_t>> found;
    const struct { int kind; size_t count; size_t bitset; } kGroups[2] = {{1, 0x1Eu, 0xD054u}, {2, 10u, 0xD058u}};
    for (const auto& grp : kGroups) {
        for (size_t i = 0; i < grp.count; ++i) {
            if (s.bit(grp.bitset, static_cast<int32_t>(i))) continue;
            const uint8_t* r = t.rival(grp.kind, i);
            if (!s.bit(0x49C4, r[0x14]) || !rival_available(s, grp.kind, i, t)) continue;
            if (buf_s32(r) == 0) found.emplace_back(r, static_cast<uint32_t>(i));
        }
    }
    for (const auto& [r, i] : found) event_push(s, 7, 1, r[0x54], 1, i, 0, 0);
}

// FUN_0022CF70: every 15th day sponsors pay (sys+0xD70 in 1000 CP)
void sponsor_income(Sys& s, const DayTables& t) {
    if ((std::min(s.s32(0xD10), 999) % 15) != 0) return;
    int32_t total = 0;
    for (int32_t i = 0; i < 0x28; ++i) {
        if (s.bit(0xCE54, i)) total += buf_s32(t.sponsor(static_cast<size_t>(i)) + 4);   // FUN_0031F910
    }
    if (total != 0) {
        s.w32(0xD70, static_cast<uint32_t>(std::min<int64_t>(static_cast<int64_t>(s.s32(0xD70)) + total, 999999999)));
        event_push(s, 10, 1, 0x0B, 1, static_cast<uint32_t>(total), 0, 0);
    }
}

// ---------------------------------------------------------------------------------------------------- nickname
int steps_f(float v, const float limits[4], bool strict) {
    for (int i = 0; i < 4; ++i) {
        if (strict ? (v > limits[i]) : (v >= limits[i])) return 4 - i;
    }
    return 0;
}

// FUN_0023A9B0
void new_nickname(Sys& s, const DayTables& t, Rand& rng) {
    s.w8(0x19, s.u8(0x17));
    s.w8(0x1A, s.u8(0x18));
    int32_t firsts = 0;
    int32_t total = 0;
    for (size_t k = 0; k < 3; ++k) {
        firsts += s.s32(0xBCCu + 12u * k);
        for (size_t j = 0; j < 3; ++j) total += s.s32(0xBCCu + 12u * k + 4u * j);
    }
    const uint32_t flags = s.u32(0xC88u + 4u * static_cast<size_t>(current_level(s)));
    auto pick = [&](uint32_t base, uint32_t n = 3u) {
        s.w8(0x17, base + (rng() % n));
        s.w8(0x18, base + (rng() % n));
    };
    if ((flags & 1u) != 0) { pick(0x33u, 2u); return; }
    if ((flags & 2u) != 0) { pick(0x35u, 2u); return; }
    const int16_t wins = s.s16(0xBC8);
    const int16_t losses = s.s16(0xBCA);
    if (s.s32(0xC34) == 0 && wins + losses > 13) { pick(0x15u); return; }
    if (total == firsts && total > 14) { pick(0x18u); return; }
    if (!(s.f32_at(0xBFC) < 250.0f)) { pick(0x1Bu); return; }
    if (!(s.s32(0xC18) < 12000)) { pick(0x1Eu); return; }
    if (!(s.f32_at(0xC00) < 150.0f)) { pick(0x21u); return; }
    if (s.s32(0xC14) == 0 && losses == 0 && wins > 13) { pick(0x24u); return; }
    if (!(s.s32(0xC20) < 8)) { pick(0x27u); return; }
    if (!(total < 30)) { pick(0x2Au); return; }
    if (s.s32(0xC08) != 0) { pick(0x2Du); return; }
    if (!(s.s32(0xC34) < 250)) { pick(0x30u); return; }

    int kind9 = 0, kind14 = 0, runs = 0;
    for (size_t i = 0; i < 0x165u; ++i) {
        const int16_t a = s.s16(0x49CCu + 6u * i);
        const int16_t b = s.s16(0x49CEu + 6u * i);
        runs += a + b;
        const uint8_t k = t.course(i)[0x17D];
        if (k == 14 || k == 15) kind14 += b != 0 ? 1 : 0;
        else if (k == 9) kind9 += b != 0 ? 1 : 0;
    }
    int x = kind9 == 8 ? 4 : (kind9 >= 5 ? 3 : (kind9 >= 3 ? 2 : (kind9 > 0 ? 1 : 0)));
    x += kind14 == 25 ? 4 : (kind14 >= 20 ? 3 : (kind14 >= 15 ? 2 : (kind14 > 9 ? 1 : 0)));
    const float lw = fdiv(f32(static_cast<double>(losses)), 7.0f);
    x += !(lw >= 2.0f) ? 4 : (!(lw >= 4.0f) ? 3 : (!(lw >= 6.0f) ? 2 : (lw < 8.0f ? 1 : 0)));
    const float wr = ratio_of(wins, losses);
    const float eps = static_cast<float>(1e-6);
    if (!(std::fabs(f32(static_cast<double>(wr) - 1.0)) > eps)) {
        x += 4;
    } else {
        x += at_least(wr, 0.9) ? 3 : (at_least(wr, 0.8) ? 2 : (at_least(wr, 0.7) ? 1 : 0));
    }
    const float fr = ratio_of(firsts, total - firsts);
    x += at_least(fr, 0.9) ? 4 : (at_least(fr, 0.8) ? 3 : (at_least(fr, 0.7) ? 2 : (at_least(fr, 0.6) ? 1 : 0)));

    static constexpr float kLim1[4] = {100.0f, 80.0f, 70.0f, 60.0f};
    static constexpr float kLim2[4] = {230.0f, 200.0f, 180.0f, 170.0f};
    static constexpr float kLim3[4] = {3700.0f, 3500.0f, 3000.0f, 2500.0f};
    static constexpr float kLim4[4] = {0.7f, 0.6f, 0.4f, 0.2f};
    int y = runs > 250 ? 4 : (runs > 150 ? 3 : (runs > 100 ? 2 : (runs > 50 ? 1 : 0)));
    y += steps_f(s.f32_at(0xC64), kLim1, false);
    y += steps_f(s.f32_at(0xC80), kLim2, false);
    y += steps_f(s.f32_at(0xC54), kLim3, true);
    y += steps_f(s.f32_at(0xC5C), kLim4, true);
    s.w8(0x17, static_cast<uint32_t>(0x14 - x));
    s.w8(0x18, static_cast<uint32_t>(0x14 - y));
}

// FUN_00352E60
void clear_week(Sys& s) {
    std::memset(s.b.data() + 0xBC0, 0, 12);
    std::memset(s.b.data() + 0xBCC, 0, 0x30);
    std::memset(s.b.data() + 0xBFC, 0, 0x44);
    std::memset(s.b.data() + 0xC40, 0, 8);
}

// FUN_00352EF0
void clear_today(Sys& s) {
    std::memset(s.b.data() + 0x58, 0, 0xB38);
    std::memset(s.b.data() + 0xB90, 0, 0x30);
}

// FUN_00239940 morning half
void morning(Sys& s, Rand& rng, const DayTables& t, const DayClock& clock, const PerfFn& perf) {
    count_days(s);
    events_clear(s);
    apply_unlocks_impl(s, t, clock, perf);
    story_rival(s, t, rng, perf);
    used_car_market(s, t, rng);
    dealer_cars(s, t);
    for (int course = 0; course < 11; ++course) {
        for (int slot = 0; slot < 3; ++slot) lineup(s, course, slot, t, rng);
    }
    story_events(s);
    course_events(s, t);
    dealer_news(s, t);
    sponsor_income(s, t);
    s.w32(0x575C + 0xE4, 0);                                       // FUN_0032B550
    if ((((s.s32(0xD10) - 1) % 7) & 0xFF) == 0) {
        new_nickname(s, t, rng);
        clear_week(s);
    }
    clear_today(s);
}

DayClock pc_clock() {
    DayClock c{};
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    c.sec = static_cast<uint8_t>(tm.tm_sec);
    c.min = static_cast<uint8_t>(tm.tm_min);
    c.hour = static_cast<uint8_t>(tm.tm_hour);
    c.day = static_cast<uint8_t>(tm.tm_mday);
    c.month = static_cast<uint8_t>(tm.tm_mon + 1);
    c.year = static_cast<uint8_t>(tm.tm_year % 100);
    return c;
}

}  // namespace
}  // namespace day_impl

// FUN_00239940
void advance_day(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t,
                 const DayClock& clock, const PerfFn& perf) {
    day_impl::Sys s(sys);
    day_impl::Rand r(rng);
    if (s.u8(0xD14) == 0) {
        s.w8(0xD14, 1);
    } else {
        s.w8(0xD14, 0);
        s.w32(0xD10, s.u32(0xD10) + 1u);
    }
    const uint8_t doll = s.u8(0xCE0);
    if (doll == 4) s.w8(0xCD8, day_impl::weather_for_day(s.s32(0xD10), r, t));
    else if (doll < 4) s.w8(0xCD8, doll);
    if (s.u8(0xD14) == 1) day_impl::night_rivals(s, r);
    else day_impl::morning(s, r, t, clock, perf);
}

const DayTables* day_tables(const IFileSource& game) {
    static DayTables tables;
    static bool loaded = false;
    if (!loaded) {
        std::string err;
        if (!load_day_tables(game, tables, err)) return nullptr;
        loaded = true;
    }
    return &tables;
}

DayClock pc_clock() { return day_impl::pc_clock(); }

void advance_day(saveio::SaveData& save, uint32_t& rng, const IFileSource& game) {
    const DayTables* t = save.usable() ? day_tables(game) : nullptr;
    if (t) advance_day(save.sys, rng, *t, pc_clock(), {});
}

std::vector<PopupRequest> home_events(std::vector<uint8_t>& sys, const DayTables& t) {
    day_impl::Sys s(sys);
    return day_impl::home_events_impl(s, t);
}

void apply_unlocks(std::vector<uint8_t>& sys, const DayTables& t,
                   const DayClock& clock, const PerfFn& perf) {
    day_impl::Sys s(sys);
    day_impl::apply_unlocks_impl(s, t, clock, perf);
}

void refresh_market(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t) {
    day_impl::Sys s(sys);
    day_impl::Rand r(rng);
    day_impl::used_car_market(s, t, r);
}

void refresh_tuning_stock(std::vector<uint8_t>& sys, const DayTables& t) {
    day_impl::Sys s(sys);
    day_impl::dealer_cars(s, t);
}

void make_lineups(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t) {
    day_impl::Sys s(sys);
    day_impl::Rand r(rng);
    for (int course = 0; course < 11; ++course) {
        for (int slot = 0; slot < 3; ++slot) day_impl::lineup(s, course, slot, t, r);
    }
}

void move_wandering_rivals(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t) {
    day_impl::Sys s(sys);
    day_impl::Rand r(rng);
    (void)t;
    day_impl::night_rivals(s, r);
}

}  // namespace game
