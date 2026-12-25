#pragma once
// Private helpers shared by day_advance.cpp, day_market.cpp, day_rules.cpp and day_mail.cpp.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

#include "game/day_advance.h"
#include "game/day_tables.h"

namespace game::day_impl {

constexpr size_t kEvents = 0xD0B8;
constexpr size_t kInbox = 0x8EA8;
constexpr size_t kInbox2 = 0xAE74;
constexpr size_t kMarket = 0x3C28;
constexpr size_t kStory = 0x566C;

// ---------------------------------------------------------------------------------------------------- RNG (FUN_00141480)
struct Rand {
    uint32_t& state;
    explicit Rand(uint32_t& s) : state(s) {}
    uint32_t operator()() {
        state = state * 0x41C64E6Du + 0x3039u;
        return (state >> 16) & 0x7FFFu;
    }
};

// ---------------------------------------------------------------------------------------------------- EE single float
// double -> EE single (rounded toward zero; no denormals, no infinities).
inline float f32(double x) {
    if (x == 0.0) return 0.0f;
    float f = static_cast<float>(x);
    if (!std::isfinite(f)) {
        const uint32_t u = x < 0.0 ? 0xFF7FFFFFu : 0x7F7FFFFFu;
        std::memcpy(&f, &u, 4);
        return f;
    }
    uint32_t b = 0;
    std::memcpy(&b, &f, 4);
    if ((b & 0x7F800000u) == 0x7F800000u || std::fabs(static_cast<double>(f)) > std::fabs(x)) {
        b -= 1u;
    }
    if ((b & 0x7F800000u) == 0u) {
        b &= 0x80000000u;
    }
    std::memcpy(&f, &b, 4);
    return f;
}

inline float fdiv(float a, float b) {
    if (b == 0.0f) return a >= 0.0f ? f32(3.5e38) : f32(-3.5e38);
    return f32(static_cast<double>(a) / static_cast<double>(b));
}

// ---------------------------------------------------------------------------------------------------- raw LE view
struct Sys {
    std::vector<uint8_t>& b;
    explicit Sys(std::vector<uint8_t>& buf) : b(buf) {}

    uint8_t u8(size_t o) const { return b[o]; }
    int8_t s8(size_t o) const { return static_cast<int8_t>(b[o]); }
    uint16_t u16(size_t o) const { return static_cast<uint16_t>(b[o] | (b[o + 1] << 8)); }
    int16_t s16(size_t o) const { return static_cast<int16_t>(u16(o)); }
    uint32_t u32(size_t o) const {
        return static_cast<uint32_t>(b[o]) | (static_cast<uint32_t>(b[o + 1]) << 8) |
               (static_cast<uint32_t>(b[o + 2]) << 16) | (static_cast<uint32_t>(b[o + 3]) << 24);
    }
    int32_t s32(size_t o) const { return static_cast<int32_t>(u32(o)); }
    float f32_at(size_t o) const {
        float v = 0.0f;
        std::memcpy(&v, b.data() + o, 4);
        return v;
    }

    void w8(size_t o, uint32_t v) { b[o] = static_cast<uint8_t>(v & 0xFFu); }
    void w16(size_t o, uint32_t v) {
        b[o] = static_cast<uint8_t>(v & 0xFFu);
        b[o + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    }
    void w32(size_t o, uint32_t v) {
        b[o] = static_cast<uint8_t>(v & 0xFFu);
        b[o + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
        b[o + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
        b[o + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    }
    void wf32(size_t o, float v) { std::memcpy(b.data() + o, &v, 4); }

    bool bit(size_t o, int32_t i) const {
        if (i < 0) return false;
        const size_t u = static_cast<size_t>(i);
        return ((u32(o + (u >> 5) * 4u) >> (u & 31u)) & 1u) != 0;
    }
    void set_bit(size_t o, int32_t i) {
        if (i < 0) return;
        const size_t u = static_cast<size_t>(i);
        const size_t a = o + (u >> 5) * 4u;
        w32(a, u32(a) | (1u << (u & 31u)));
    }
};

// ---------------------------------------------------------------------------------------------------- linked list
struct List {
    Sys& s;
    size_t base;
    size_t free_at;
    size_t used_at;
    size_t count_at;

    List(Sys& sys, size_t b, size_t free_off, size_t used_off, size_t count_off)
        : s(sys), base(b), free_at(b + free_off), used_at(b + used_off), count_at(b + count_off) {}

    int size() const { return s.s16(count_at); }

    int node(int pos) const {
        int n = s.s16(used_at);
        for (int i = 0; i < pos; ++i) n = s.s16(base + static_cast<size_t>(n) * 4u);
        return n;
    }

    int data(int pos) const { return s.s16(base + static_cast<size_t>(node(pos)) * 4u + 2u); }

    size_t link(int pos) const {
        return pos == 0 ? used_at : base + static_cast<size_t>(node(pos - 1)) * 4u;
    }

    int insert(int pos) {
        const size_t lk = link(pos);
        const int n = s.s16(free_at);
        const size_t no = base + static_cast<size_t>(n) * 4u;
        s.w16(free_at, s.u16(no));
        s.w16(no, s.u16(lk));
        s.w16(lk, static_cast<uint32_t>(n));
        s.w16(count_at, static_cast<uint32_t>(s.u16(count_at) + 1u));
        return s.s16(no + 2u);
    }

    void remove(int pos) {
        const size_t lk = link(pos);
        const int n = s.s16(lk);
        const size_t no = base + static_cast<size_t>(n) * 4u;
        s.w16(lk, s.u16(no));
        s.w16(no, s.u16(free_at));
        s.w16(free_at, static_cast<uint32_t>(n));
        s.w16(count_at, static_cast<uint32_t>(s.u16(count_at) - 1u));
    }

    void reset(int n) {
        for (int i = 0; i < n; ++i) {
            const size_t no = base + static_cast<size_t>(i) * 4u;
            s.w16(no, static_cast<uint32_t>(i + 1 < n ? i + 1 : n));
            s.w16(no + 2u, static_cast<uint32_t>(i));
        }
    }
};

// ---------------------------------------------------------------------------------------------------- small helpers
inline uint16_t buf_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }
inline int16_t buf_s16(const uint8_t* p) { return static_cast<int16_t>(buf_u16(p)); }
inline uint32_t buf_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}
inline int32_t buf_s32(const uint8_t* p) { return static_cast<int32_t>(buf_u32(p)); }
inline void buf_w16(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}
inline void buf_w32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}
inline void buf_wf32(uint8_t* p, float v) { std::memcpy(p, &v, 4); }
inline float buf_f32(const uint8_t* p) {
    float v = 0.0f;
    std::memcpy(&v, p, 4);
    return v;
}

inline std::vector<int> bits_below(uint32_t mask, int n) {
    std::vector<int> out;
    for (int i = 0; i < n; ++i) {
        if ((mask >> i) & 1u) out.push_back(i);
    }
    return out;
}

inline uint32_t course_mask(const Sys& s) { return s.u32(0x49C4) & 0x7FFu; }

inline int course_level(int c) {
    if (c == 2 || c == 3 || c == 4 || c == 12 || c == 13) return 2;
    if (c == 5 || c == 6 || c == 7 || c == 14 || c == 15) return 3;
    if (c == 8 || c == 9 || c == 16) return 4;
    if (c == 10 || c == 17 || c == 18) return 5;
    return 1;
}

inline int current_level(const Sys& s) {
    const uint32_t m = course_mask(s);
    int last = 0xFF;
    for (int i = 0; i < 21; ++i) {
        if ((m >> i) & 1u) last = i;
    }
    return course_level(last);
}

inline size_t group_entry(int k, int32_t i) {
    static constexpr size_t kGroups[20] = {
        0u,      0x890u,  0xA28u,  0xBE0u,  0xDB8u,  0xF88u,  0x1178u, 0x1370u, 0x15A0u, 0x1978u,
        0x17B8u, 0x1B40u, 0x1D40u, 0x1E28u, 0x1F20u, 0x2008u, 0x20E8u, 0x2170u, 0x2310u, 0x2250u};
    return 0x6AE0u + kGroups[k] + static_cast<size_t>(i) * 8u;
}

// ---------------------------------------------------------------------------------------------------- car records
using CarRec = std::array<uint8_t, 0xDC>;

inline int drive_slot(uint8_t k) {
    static constexpr int kMap[8] = {0, 0, 0, 2, 2, 1, 1, 3};
    return kMap[k & 7u];
}

// FUN_0032C770
inline CarRec new_record() {
    CarRec r{};
    for (size_t o : {0x3Eu, 0x52u, 0x53u, 0x54u, 0x55u}) r[o] = 2;
    r[0x56] = 3;
    r[0x57] = 7;
    r[0x64] = 5;
    r[0x65] = 5;
    r[0x69] = 10;
    std::memset(r.data() + 0x6C, 0xFF, 16);
    for (size_t k = 0; k < 2; ++k) {
        for (size_t i = 0; i < 5; ++i) {
            const size_t o = 0x7C + 0x20 * k + 6 * i;
            buf_w16(r.data() + o, 0x168u);
            r[o + 2] = 0;
            r[o + 3] = 0;
            buf_w16(r.data() + o + 4, 0xFFFFu);
        }
    }
    std::memset(r.data() + 0xBD, 10, 6);
    return r;
}

inline void copy_record(Sys& s, size_t dst, const CarRec& rec, bool with_listing = false) {
    std::memcpy(s.b.data() + dst, rec.data(), 0xC3);
    s.b[dst + 0xC4] = rec[0xC4];
    std::memcpy(s.b.data() + dst + 0xC8, rec.data() + 0xC8, 0x10);
    if (with_listing) {
        s.b[dst + 0xD8] = rec[0xD8];
        s.b[dst + 0xD9] = rec[0xD9];
    }
}

// FUN_0032CAC0
inline void set_car(CarRec& rec, uint16_t car_id, const DayTables& t) {
    const uint8_t* db = t.car(car_id);
    buf_w16(rec.data() + 8, car_id);
    rec[0x0A] = rec[0x19] = static_cast<uint8_t>(drive_slot(db[0x2C4]));
    if (rec[0xC4] != 3) rec[0xC4] = db[0x2E0];
    std::memcpy(rec.data() + 0xD4, db + 0x2DC, 4);
}

// FUN_003273F0
inline CarRec record_from_course(const DayTables& t, const uint8_t* crec) {
    const uint8_t* src = crec + 0x4C;
    auto w = [&](size_t i) { return buf_u16(src + 2u * i); };
    auto sw = [&](size_t i) { return buf_s16(src + 2u * i); };
    auto b = [&](size_t i) { return static_cast<uint8_t>(w(i) & 0xFFu); };
    CarRec r = new_record();
    buf_w16(r.data(), w(0x93));
    buf_w16(r.data() + 2, w(0x93));
    buf_w16(r.data() + 4, 0);
    buf_w16(r.data() + 8, w(0x92));
    const uint8_t* db = t.car(w(0x92));
    r[0x0A] = r[0x19] = static_cast<uint8_t>(drive_slot(db[0x2C4]));
    static constexpr std::pair<uint8_t, uint8_t> kMap1[] = {
        {0x0B, 0x21}, {0x0C, 0x20}, {0x0D, 0x23}, {0x0E, 0x22}, {0x0F, 0x25}, {0x10, 0x24},
        {0x12, 0x26}, {0x13, 0x28}, {0x14, 0x27}, {0x15, 0x2A}, {0x16, 0x29}, {0x17, 0x2C},
        {0x18, 0x2B}, {0x1A, 0x2D}, {0x1B, 0x2E}, {0x1E, 0x30}, {0x1F, 0x31}, {0x20, 0x32},
        {0x21, 0x33}, {0x22, 0x34}, {0x23, 0x35}, {0x24, 0x36}, {0x25, 0x38}, {0x26, 0x37},
        {0x27, 0x39}, {0x28, 0x3A}, {0x29, 0x3B}, {0x2A, 0x3C}, {0x2D, 0x3D}, {0x2E, 0x3E},
        {0x2B, 0x3F}, {0x2C, 0x40}, {0x2F, 0x41}, {0x30, 0x42}, {0x31, 0x43}, {0x32, 0x44},
        {0x33, 0x45}, {0x34, 0x46},
    };
    for (const auto& p : kMap1) r[p.first] = b(p.second);
    r[0x1C] = static_cast<uint8_t>(sw(0x2F) % 3);
    r[0x1D] = static_cast<uint8_t>(sw(0x2F) / 3);
    if (sw(0x47) > 0) {
        r[0x35] = 1;
        r[0x36] = static_cast<uint8_t>(b(0x47) - 1u);
    }
    static constexpr std::pair<uint8_t, uint8_t> kMap2[] = {
        {0x37, 0x48}, {0x38, 0x49}, {0x39, 0x4A}, {0x3A, 0x4B}, {0x3B, 0x4C}, {0x3C, 0x4D},
        {0x3D, 0x4E}, {0x3E, 0x4F}, {0x3F, 0x50},
        {0x52, 7},    {0x54, 9},    {0x53, 8},    {0x55, 10},   {0x56, 0x1E}, {0x57, 0x1F}, {0x58, 0x0B},
        {0x59, 0x0C}, {0x5A, 0x0D}, {0x5B, 0x0E}, {0x5C, 0x0F}, {0x5D, 0x10}, {0x5E, 0x11},
        {0x5F, 0x12}, {0x60, 0x13}, {0x61, 0x14}, {0x62, 0x15}, {0x63, 0x16}, {0x64, 0x17},
        {0x65, 0x18}, {0x66, 0x1B}, {0x67, 0x1C}, {0x69, 0x19}, {0x6A, 0x1D},
    };
    for (const auto& p : kMap2) r[p.first] = b(p.second);
    if (r[0x12] != 0 && db[0x2C5] == 0) r[0x11] = 1;
    static constexpr uint8_t kGears[7] = {6, 0, 1, 2, 3, 4, 5};
    for (size_t i = 0; i < 7; ++i) buf_w16(r.data() + 0x40 + 2u * i, w(kGears[i]));
    for (size_t i = 0; i < 0x10; ++i) r[0x6C + i] = b(0x52 + i);
    for (size_t k = 0; k < 2; ++k) {
        const size_t base_a = k == 0 ? 0x70u : 0x7Au;
        const size_t base_b = k == 0 ? 0x66u : 0x6Bu;
        for (size_t i = 0; i < 5; ++i) {
            const size_t o = 0x7C + 0x20 * k + 6 * i;
            buf_w16(r.data() + o, w(base_a + 2 * i));
            buf_w16(r.data() + o + 2, w(base_a + 2 * i + 1));
            buf_w16(r.data() + o + 4, w(base_b + i));
        }
    }
    r[0xBC] = b(0x90);
    for (size_t i = 0; i < 6; ++i) r[0xBD + i] = b(0x84 + 2 * i);
    return r;
}

inline CarRec record_for_course_entry(const DayTables& t, size_t i) {
    return record_from_course(t, t.course(i));
}

// ---------------------------------------------------------------------------------------------------- events
void events_clear(Sys& s);
void event_push(Sys& s, uint8_t kind, uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t w4, uint32_t w5);

// ---------------------------------------------------------------------------------------------------- mail (day_mail.cpp)
size_t current_car(const Sys& s);
int64_t mail_find(Sys& s, size_t box, uint32_t msg);
void mail_close(Sys& s, uint32_t msg);
using MailBuf = std::array<uint8_t, 0x3C>;
using MailArg = std::array<uint8_t, 16>;
void mail_add(Sys& s, size_t box, const MailBuf& mail);
MailBuf make_mail(const Sys& s, const DayTables& t, uint32_t msg, const std::vector<MailArg>& args);
MailArg mail_args(const Sys& s, const DayTables& t, const uint8_t* types, uint32_t line, const PerfFn& perf);
void send_mail(Sys& s, const DayTables& t, uint32_t msg, const PerfFn& perf);

// ---------------------------------------------------------------------------------------------------- parts & market (day_market.cpp)
struct DecodedPart {
    int cat = 0;
    int a = 0;
    int b = 0;
    int c = 0;
    int d = 0;
};
DecodedPart part_decode(const DayTables& t, uint32_t pid);
uint16_t part_encode(const DayTables& t, const DecodedPart& p);
void rare_tune(CarRec& rec, const Sys& s, const DayTables& t, Rand& rng);
void used_car_market(Sys& s, const DayTables& t, Rand& rng);

// ---------------------------------------------------------------------------------------------------- rules (day_rules.cpp)
bool formula_eval(uint32_t addr, const std::array<int32_t, 10>& a);
std::vector<std::pair<uint32_t, int32_t>> eval_home_rules(const Sys& s, const DayTables& t, const std::vector<uint32_t>& wanted);
void apply_unlocks_impl(Sys& s, const DayTables& t, const DayClock& clock, const PerfFn& perf);
std::vector<PopupRequest> home_events_impl(Sys& s, const DayTables& t);

}  // namespace game::day_impl
