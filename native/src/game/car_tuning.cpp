#include "game/car_tuning.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/ps2_ee.h"

namespace game {
namespace {

using ee::F;   // the rounding of the PS2: the physics follows the last bits

constexpr size_t kEngine = 0x310, kEngineBytes = 0xCC;     // engine blocks: one for each engine level
constexpr size_t kPeak = 0x328, kCurve = 0x32C;            // peak torque (N m), curve of 32 points, one every 400 rpm
constexpr size_t kFrontWheelMass = 0xBD4 + 0x34, kRearWheelMass = 0x1360 + 0x34;
constexpr uint32_t kTables = 0x396AC0, kTableBytes = 0x3C0;   // effect of each part level (floats)
constexpr uint32_t kBlockOfLevel = 0x3DEC30;               // s32[], index = engine level x 10

F getf(const uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }
int32_t geti(const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; }

struct Record {
    std::vector<uint8_t>& d;
    F f(size_t o) const { return getf(&d[o]); }
    int32_t i(size_t o) const { return geti(&d[o]); }
    void set(size_t o, F v) { std::memcpy(&d[o], &v.v, 4); }
    void seti(size_t o, int32_t v) { std::memcpy(&d[o], &v, 4); }
    void add(size_t o, F v) { if (v != F(0.0f)) set(o, f(o) + v); }
    void mul(size_t o, F v) { if (v != F(1.0f)) set(o, f(o) * v); }
};

// Three parts of the makers that go together: 2 = all, 1 = in part. `p` = level, maker pairs after the first byte; `kind` = record+0x0A.
// FUN_0035EAF0 (engine) and FUN_0035E840 (turbo) differ only in the makers.
int set_match(int kind, const uint8_t* p, const uint8_t want[4][3], int mixed_a, int mixed_b) {
    if (kind > 3) return 0;
    int n = 0;
    for (int k = 0; k < 3; ++k) n += p[1 + 2 * k] != 0 && p[2 + 2 * k] == want[kind][k];
    if (n == 3) return 2;
    if (kind == 2) {   // any two parts of the two makers
        const auto has = [p](int m) { return p[2] == m || p[4] == m || p[6] == m; };
        return has(mixed_a) && has(mixed_b) ? 1 : 0;
    }
    return n == 2 ? 1 : 0;
}

F set_bonus(int match) { return match == 2 ? F(1.05f) : match == 1 ? F(1.03f) : F(1.0f); }

// Torque curve with the power band moved by `shift` x 100 rpm (FUN_001871F0, FUN_00186F50); also the peaks of the stats block.
struct Band {
    int n = 0;
    F torque[32] = {};
    F ps_at[32] = {};
    F peak_torque = F(0.0f);
    F torque_rpm = F(0.0f), ps = F(0.0f), ps_rpm = F(0.0f);
};
Band power_band(const Record& rec, int shift) {
    Band b;
    const F peak = rec.f(kPeak), redline = rec.f(0x324);
    F base[32] = {};
    int top = 0, n = 0;
    F best = F(0.0f);
    for (int i = 0; i < 32; ++i) {
        const F c = rec.f(kCurve + 4 * i);
        if (c < F(0.01f)) continue;
        ++n;
        base[i] = peak * c;
        if (best < base[i]) { best = base[i]; top = i; }
    }
    b.n = n;
    b.peak_torque = best;
    b.torque_rpm = std::min(std::max(F(800.0f), static_cast<float>(shift) * F(100.0f) + (top + 1) * F(400.0f)), redline);
    F at[33] = {};
    for (int i = 0; i < n; ++i) {
        const F t = b.torque_rpm - F(400.0f);
        at[i] = F(400.0f) + (i < top ? t * i / top : i > top ? t + (i - top) * (n * F(400.0f) - t) / (n - top) : t);
    }
    for (int i = 0; i < n; ++i) {
        const F x = (i + 1) * F(400.0f);
        F y = base[i];
        for (int k = 0; k + 1 < n; ++k) {
            if (at[k] <= x && x < at[k + 1]) {
                y = (x - at[k]) / (at[k + 1] - at[k]) * (base[k + 1] - base[k]) + base[k];
                break;
            }
        }
        b.torque[i] = y;
        const F ps = x * y * F(2.0f) * F(3.1415927f) / F(9.8f) / F(4500.0f);
        b.ps_at[i] = ps;
        if (b.ps < ps) { b.ps = ps; b.ps_rpm = x; }
    }
    return b;
}

struct Tables {
    uint8_t raw[kTableBytes];
    F at(uint32_t va, int level) const { return getf(&raw[va - kTables + 4 * static_cast<uint32_t>(level)]); }
};

// FUN_00173630. `lv` = the engine level 0..10.
void apply_parts(const Tables& t, const uint8_t* r, int lv, Record& d) {
    const F mass = d.f(0x214);
    const auto level = [r](size_t o) { return std::min<int>(r[o], 5); };
    F front = F(0.0f), rear = F(0.0f);           // weight added over each axle (kg)
    F low = F(1.0f), high = F(1.0f);             // the exhaust lifts the curve below or above its peak
    const bool factory_turbo = d.d[0x2C5] != 0;

    d.mul(kPeak, set_bonus(parts_match(r, false)));
    if (lv > 0) {
        static constexpr float kClass[8] = {0.8f, 1.0f, 1.4f, 1.15f, 1.55f, 1.55f, 1.8f, 1.0f};   // engine size class
        const uint8_t cls = d.d[0x2C4];
        front += (cls < 8 ? kClass[cls] : F(2.0f)) * t.at(0x396AC0, lv) * (factory_turbo ? F(0.5f) : F(1.0f));
        if (lv > 2) d.add(0x258, lv < 6 ? F(100.0f) : F(150.0f));    // idle speed
        d.set(0x3AC, d.f(0x3AC) - d.f(0x3AC) * F(0.5f) * (lv / F(10.0f)));
    }
    if (const int n = level(0x1B)) {           // exhaust
        front += t.at(0x396B10, n) * F(15.0f);
        d.mul(kPeak, t.at(0x396AF0, n));
        if (r[0x1A] == 1) high += n * F(0.05f);
        else low += n * F(0.05f);
    }
    if (!factory_turbo && r[0x11] != 0) {      // turbo kit
        front += mass * F(0.03f);
        d.mul(kPeak, d.i(0x2E8) == 0 ? F(1.25f) : F(1.3f));
        d.seti(0x3BC, 1);
        d.set(0x3C4, t.at(0x396B30, lv));
    }
    if (factory_turbo || r[0x11] != 0) {
        const int n = level(0x12);
        const auto part = [&](size_t o) { return std::min(level(o), n); };   // no better than the turbine
        if (n) { front += t.at(0x396B80, n) * F(5.0f); d.mul(kPeak, t.at(0x396B60, n)); }
        if (const int k = part(0x13)) { front += t.at(0x396BC0, k) * F(5.0f); d.mul(kPeak, t.at(0x396BA0, k)); }
        if (const int k = part(0x15)) { front += t.at(0x396C00, k) * F(15.0f); d.mul(kPeak, t.at(0x396BE0, k)); }
        if (const int k = part(0x17)) d.mul(kPeak, t.at(0x396C20, k));
        d.mul(kPeak, set_bonus(parts_match(r, true)));
    }
    if (const int n = level(0x1E)) { front += t.at(0x396C60, n) * F(15.0f); d.mul(kPeak, t.at(0x396C40, n)); }
    const F gears = d.i(0x170) / F(5.0f);
    if (const int n = level(0x20)) {           // gearbox
        for (int i = 0; i < 9; ++i) {
            d.add(0x1A4 + 4 * i, t.at(0x396C80, n));
            if (i) d.set(0x1EC + 4 * i, std::max(F(0.2f), d.f(0x1EC + 4 * i) - n * F(0.120000005f)));   // shift times
        }
        d.add(0x17C, t.at(0x396CA0, n));
        front += gears * t.at(0x396CC0, n);
        for (int i = 1; i < 9; ++i) d.set(0x1A4 + 4 * i, d.f(0x1A4 + 4 * i) - d.f(0x1A4 + 4 * i) * F(0.9f) * (n / F(5.0f)) * ((i >> 3) + 1));
    }
    if (const int n = level(0x21)) {           // clutch
        for (int i = 0; i < 9; ++i) d.add(0x1C8 + 4 * i, t.at(0x396CE0, n));
        d.add(0x3B0, t.at(0x396D00, n));
        front += gears * t.at(0x396D20, n);
        d.set(0x3B8, d.f(0x3B8) - d.f(0x3B8) * F(0.5f) * (n / F(5.0f)));   // flywheel
    }
    if (const int n = level(0x24)) {           // suspension
        front -= t.at(0x396D40, n) * F(0.5f);
        rear -= t.at(0x396D40, n) * F(0.5f);
        for (size_t o : {0xE0, 0xF0, 0xF4, 0x104}) d.mul(o, n * F(0.1f) + F(1.0f));
    }
    if (const int n = level(0x25)) {           // brakes
        const F k = t.at(0x396D80, n);
        d.mul(0x10C, k);
        d.mul(0x11C, k);
        d.set(0x108, d.f(0x108) / k);
        d.set(0x118, d.f(0x118) / k);
        d.add(0x13C, t.at(0x396DA0, n));
        d.set(0x12C, std::clamp(d.f(0x12C) + t.at(0x396DC0, n), F(0.0f), std::max(F(0.0f), d.f(0x128))));
        d.add(kFrontWheelMass, t.at(0x396D60, n) * F(0.5f));
        d.add(kRearWheelMass, t.at(0x396D60, n) * F(0.5f));
    }
    if (r[0x2B] != 0) d.set(kFrontWheelMass, d.f(kFrontWheelMass) - F(3.0f) + static_cast<int8_t>(r[0x2C]));   // light wheels, one kilogram more per inch
    if (r[0x2F] != 0) d.set(kRearWheelMass, d.f(kRearWheelMass) - F(3.0f) + static_cast<int8_t>(r[0x30]));
    const F wb = d.f(0x218), share = (wb * F(0.5f) + d.f(0x30)) / wb;
    if (const int n = level(0x27)) {           // roll bars
        d.add(0x25C, t.at(0x396E00, n));
        d.add(0x3B0, t.at(0x396E20, n));
        front += (F(1.0f) - share) * (mass * t.at(0x396DE0, n));
        rear += share * (mass * t.at(0x396DE0, n));
    }
    if (const int n = level(0x28)) {           // weight reduction
        d.add(0x25C, -t.at(0x396E60, n));
        front -= share * (mass * t.at(0x396E40, n));
        rear -= (F(1.0f) - share) * (mass * t.at(0x396E40, n));
    }
    constexpr size_t kDrag = 0x23C, kDownF = 0x230, kDownR = 0x234;
    if (const int kind = r[0x39]) {            // rear wing
        rear += (d.i(0x2EC) == 0 ? F(0.0f) : -F(3.0f)) + (kind == 4 || kind == 3 ? F(3.0f) : kind == 2 ? F(4.0f) : kind == 1 ? F(2.0f) : F(0.0f));
        d.mul(kDrag, F(0.975f));
        d.add(kDownR, F(162.38266f));
    }
    if (r[0x32] != 0) {                        // bonnet
        front += r[0x32] == 1 ? -F(11.0f) : r[0x32] == 2 ? -F(9.0f) : F(0.0f);
        d.mul(kDrag, F(0.975f));
        d.add(kDownF, F(32.47653f));
    }
    rear += r[0x33] == 1 ? -F(14.0f) : r[0x33] == 2 ? -F(12.0f) : F(0.0f);   // boot lid
    if (r[0x31] != 0) { front += F(1.5f); rear += F(1.5f); }
    if (r[0x35] != 0) { front += F(1.0f); d.add(kDownF, F(75.77857f)); }
    if (r[0x38] != 0) {                        // body kit: wider tracks
        d.add(0x21C, d.f(0x224));
        d.add(0x220, d.f(0x228));
        d.mul(kDrag, F(0.925f));
        front += mass * F(0.02f) * (F(1.0f) - share);
        rear += mass * F(0.02f) * share;
        d.add(kDownF, F(108.255104f));
        d.add(kDownR, r[0x39] == 0 ? F(108.255104f) : F(54.127552f));
    }
    if (front + rear != F(0.0f)) {
        const F now = mass + (front + rear);
        d.set(0x214, now);
        d.mul(0x14, now / mass);
    }
    for (int i = 0; i < 9; ++i) if (d.f(0x1C8 + 4 * i) > F(1.0f)) d.set(0x1C8 + 4 * i, F(1.0f));
    if (d.f(0x3B0) > F(1.0f)) d.set(0x3B0, F(1.0f));
    if (d.f(0x25C) > F(1.0f)) d.set(0x25C, F(1.0f));

    int top = 0;
    for (int i = 0; i < 31 && !top; ++i) if (d.f(kCurve + 4 * (i + 1)) == F(1.0f)) top = i + 1;
    if (low > F(1.0f)) {
        for (int i = top - 1; i >= 0; --i) {
            const F c = d.f(kCurve + 4 * i), cap = d.f(kCurve + 4 * (i + 1)) * F(0.99f);
            if (c < cap) d.set(kCurve + 4 * i, std::min(c * low, cap));
        }
    }
    if (high > F(1.0f)) {
        for (int i = top + 1; i < 32; ++i) {
            const F c = d.f(kCurve + 4 * i), cap = d.f(kCurve + 4 * (i - 1)) * F(0.975f);
            if (c < cap) d.set(kCurve + 4 * i, std::min(c * high, cap));
        }
    }
}

// FUN_00174ED0 without the alignment and the torque split, which the car physics applies itself (CarTune).
void apply_settings(const uint8_t* r, TunedCar& out, Record& d) {
    const auto s8 = [r](size_t o) { return static_cast<float>(static_cast<int8_t>(r[o])); };
    const auto s16 = [r](size_t o) { return static_cast<float>(static_cast<int16_t>(r[o] | (r[o + 1] << 8))); };
    const auto step = [&](size_t o) { const F v = s8(o); return v == F(0.0f) ? F(1.0f) : ee::pow(F(1.1486983f), v); };   // 0x3F93088C
    if (r[0x39] != 0) d.add(0x234, s8(0x6A) * F(0.04f) * F(103.0f) * F(103.0f) / F(9.8f));
    const auto spring = [&](size_t k, size_t bar, size_t set_k, size_t set_bar) {
        const F sum = d.f(k) + d.f(bar);
        if (s8(set_k) != F(0.0f)) d.set(k, std::max(F(0.0f), d.f(k) + sum * s8(set_k) * F(0.02f)));
        if (s8(set_bar) != F(0.0f)) d.set(bar, std::max(F(0.0f), d.f(bar) + sum * s8(set_bar) * F(0.02f)));
    };
    spring(0xE0, 0xF0, 0x5C, 0x60);
    spring(0xF4, 0x104, 0x5D, 0x61);
    for (size_t o : {0xE4, 0xE8}) d.set(o, std::min(F(1.0f), d.f(o) * step(0x5E)));
    for (size_t o : {0xF8, 0xFC}) d.set(o, std::min(F(1.0f), d.f(o) * step(0x5F)));
    const F hf = s8(0x62) * F(0.006f), hr = s8(0x63) * F(0.006f);
    out.ride_f = -hf.v;
    out.ride_r = -hr.v;
    d.add(0x34, (hf + hr) * F(0.5f));
    for (size_t o : {0x98, 0x9C}) d.add(o, hf);
    for (size_t o : {0xD8, 0xDC}) d.add(o, hr);
    d.set(0x140, F(0.5f));
    d.mul(0x10C, (s8(0x64) - F(5.0f)) * F(0.1f) + F(1.0f));
    d.mul(0x11C, (s8(0x65) - F(5.0f)) * F(0.1f) + F(1.0f));
    d.mul(0x138, step(0x66));
    d.set(0x110, s8(0x57) * F(0.1f));
    d.set(0x120, s8(0x57) * F(0.1f));
    for (size_t i = 0; i < 8; ++i) {           // gear ratios 1..8; the readers take the size of a stored ratio
        const size_t o = 0x184 + 4 * i;
        if (s16(0x42 + 2 * i) != F(0.0f)) d.set(o, ee::fabs(d.f(o)) + s16(0x42 + 2 * i) / F(1000.0f));
    }
    d.add(0x174, s16(0x40) / F(1000.0f));
    if (r[0x23] != 0) {                        // limited-slip differential: 1 way, 1.5 way, 2 way
        const F coast = r[0x22] == 0 ? F(0.0f) : r[0x22] == 1 ? F(0.5f) : F(1.0f);
        const int layout = d.i(0x164);
        const auto lsd = [&](size_t o, size_t pre, size_t lock) {
            d.set(o, s8(lock) * F(0.25f));
            d.set(o + 4, s8(lock) * F(0.25f) * coast);
            d.set(o + 8, s8(pre) * F(8.0f));
        };
        if (layout != 1) lsd(0x88, 0x52, 0x54);
        if (layout != 0) lsd(0xC8, 0x53, 0x55);
    }
    d.mul(0x270, step(0x67));
}

bool tune(const IFileSource& game, const uint8_t* db, const uint8_t* r, bool shift_band, TunedCar& out, std::string& err) {
    out = TunedCar{};
    out.rec.assign(db, db + cardb::kCarDbRecBytes);
    if (r == nullptr) return true;
    Tables t;
    uint8_t v[4];
    const int sum = r[0x0B] + r[0x0D] + r[0x0F];
    const uint32_t row = static_cast<uint32_t>(sum / 3.0f * 10.0f);
    if (!cardb::elf_read(game, kTables, t.raw, sizeof t.raw, err) || !cardb::elf_read(game, kBlockOfLevel + 4 * row, v, 4, err)) return false;
    const int lv = geti(v);
    if (lv < 0 || lv > 10) {
        err = "car_tuning: engine level " + std::to_string(lv);
        return false;
    }
    std::memcpy(&out.rec[kEngine], db + kEngine + static_cast<size_t>(lv) * kEngineBytes, kEngineBytes);
    Record d{out.rec};
    apply_parts(t, r, lv, d);
    apply_settings(r, out, d);
    if (shift_band) {   // also with a shift of 0: the interpolation moves the last bits
        const Band b = power_band(d, static_cast<int8_t>(r[0x6B]));
        for (int i = 0; i < 32; ++i) d.set(kCurve + 4 * i, b.torque[i] / d.f(kPeak));
    }
    return true;
}

}  // namespace

int parts_match(const uint8_t* r, bool turbo) {
    static constexpr uint8_t kEngineMakers[4][3] = {{0, 1, 3}, {2, 1, 3}, {3, 4, 1}, {4, 4, 1}};
    static constexpr uint8_t kTurboMakers[4][3] = {{1, 0, 3}, {3, 4, 2}, {2, 1, 0}, {4, 3, 2}};
    return turbo ? set_match(r[0x0A], r + 0x12, kTurboMakers, 2, 1) : set_match(r[0x0A], r + 0x0A, kEngineMakers, 3, 4);
}

bool tune_car(const IFileSource& game, const uint8_t* db, const uint8_t* r, TunedCar& out, std::string& err) {
    return tune(game, db, r, true, out, err);
}

bool power_curve(const IFileSource& game, const uint8_t* db, const uint8_t* record, int shift, PowerCurve& out, std::string& err) {
    out = PowerCurve{};
    TunedCar car;
    if (!tune(game, db, record, false, car, err)) return false;
    const Record d{car.rec};
    const Band b = power_band(d, shift);
    out.n = b.n;
    for (int i = 0; i < 32; ++i) {
        out.torque[i] = b.torque[i].v;
        out.ps[i] = b.ps_at[i].v;
    }
    out.peak_torque = b.peak_torque.v;
    out.peak_ps = b.ps.v;
    out.torque_rpm = b.torque_rpm.v;
    out.redline = d.f(0x324).v;
    return true;
}

int drive_icon(uint32_t car_id, const uint8_t* rec) {
    if (rec[0x2F6] >= 4) return car_id == 0xB6 ? 1 : 0;   // 4WD
    return rec[0x2F6] + 2;
}

bool car_stats(const IFileSource& game, uint32_t car_id, const uint8_t* r, CarStats& out, std::string& err) {
    out = CarStats{};
    BuildToc toc;
    std::vector<uint8_t> db;
    if (!toc.load(game, err) || !toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    const size_t base = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (base + cardb::kCarDbRecBytes > db.size()) {
        err = "car_tuning: car id outside the car DB";
        return false;
    }
    const uint8_t* rec = &db[base];
    TunedCar car;
    if (!tune(game, rec, r, false, car, err)) return false;
    const Record d{car.rec};
    out.maker_msg = rec[0x2F5];
    out.drive_icon = drive_icon(car_id, rec);
    out.turbo = rec[0x2C5] != 0 || (r && r[0x11] != 0);
    out.known = geti(rec + 0x2C8) != 0 && !(r && r[0xC4] == 2);
    const Band b = power_band(d, r ? static_cast<int8_t>(r[0x6B]) : 0);
    out.weight_kg = static_cast<int>((d.f(kRearWheelMass) * 2.0f + d.f(kFrontWheelMass) * 2.0f + d.f(0x214)).v);
    out.cc = geti(rec + 0x288);
    out.ps = static_cast<int>(b.ps.v);
    out.ps_rpm = static_cast<int>(b.ps_rpm.v);
    out.torque_x10 = static_cast<int>((d.f(kPeak) / 9.8f * 10.0f).v);
    out.torque_rpm = static_cast<int>(b.torque_rpm.v);
    return true;
}

}  // namespace game
