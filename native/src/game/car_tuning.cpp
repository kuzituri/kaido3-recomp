#include "game/car_tuning.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace game {
namespace {

constexpr size_t kEngine = 0x310, kEngineBytes = 0xCC;     // engine blocks: one for each engine level
constexpr size_t kPeak = 0x328, kCurve = 0x32C;            // peak torque (N m), curve of 32 points, one every 400 rpm
constexpr size_t kFrontWheelMass = 0xBD4 + 0x34, kRearWheelMass = 0x1360 + 0x34;
constexpr uint32_t kTables = 0x396AC0, kTableBytes = 0x3C0;   // effect of each part level (floats)
constexpr uint32_t kBlockOfLevel = 0x3DEC30;               // s32[], index = engine level x 10
constexpr double kPi = 3.1415927;

float getf(const uint8_t* p) { float f; std::memcpy(&f, p, 4); return f; }
int32_t geti(const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; }

struct Record {
    std::vector<uint8_t>& d;
    float f(size_t o) const { return getf(&d[o]); }
    int32_t i(size_t o) const { return geti(&d[o]); }
    void set(size_t o, float v) { std::memcpy(&d[o], &v, 4); }
    void seti(size_t o, int32_t v) { std::memcpy(&d[o], &v, 4); }
    void add(size_t o, float v) { if (v != 0.0f) set(o, f(o) + v); }
    void mul(size_t o, float v) { if (v != 1.0f) set(o, f(o) * v); }
};

// Bonus of three parts of the makers that go together. `p` = level, maker pairs after the first byte; `kind` = record+0x0A.
// FUN_0035EAF0 (engine) and FUN_0035E840 (turbo) differ only in the makers.
float set_bonus(int kind, const uint8_t* p, const uint8_t want[4][3], int mixed_a, int mixed_b) {
    if (kind > 3) return 1.0f;
    int n = 0;
    for (int k = 0; k < 3; ++k) n += p[1 + 2 * k] != 0 && p[2 + 2 * k] == want[kind][k];
    if (n == 3) return 1.05f;
    if (kind == 2) {   // any two parts of the two makers
        const auto has = [p](int m) { return p[2] == m || p[4] == m || p[6] == m; };
        return has(mixed_a) && has(mixed_b) ? 1.03f : 1.0f;
    }
    return n == 2 ? 1.03f : 1.0f;
}

// Torque curve with the power band moved by `shift` x 100 rpm (FUN_001871F0, FUN_00186F50); also the peaks of the stats block.
struct Band {
    float torque[32] = {};
    float torque_rpm = 0.0f, ps = 0.0f, ps_rpm = 0.0f;
};
Band power_band(const Record& rec, int shift) {
    Band b;
    const float peak = rec.f(kPeak), redline = rec.f(0x324);
    float base[32] = {};
    int top = 0, n = 0;
    float best = 0.0f;
    for (int i = 0; i < 32; ++i) {
        const float c = rec.f(kCurve + 4 * i);
        if (c < 0.01f) continue;
        ++n;
        base[i] = peak * c;
        if (best < base[i]) { best = base[i]; top = i; }
    }
    b.torque_rpm = std::min(std::max(800.0f, static_cast<float>(shift) * 100.0f + (top + 1) * 400.0f), redline);
    float at[33] = {};
    for (int i = 0; i < n; ++i) {
        const float t = b.torque_rpm - 400.0f;
        at[i] = 400.0f + (i < top ? t * i / top : i > top ? t + (i - top) * (n * 400.0f - t) / (n - top) : t);
    }
    for (int i = 0; i < n; ++i) {
        const float x = (i + 1) * 400.0f;
        float y = base[i];
        for (int k = 0; k + 1 < n; ++k) {
            if (at[k] <= x && x < at[k + 1]) {
                y = (x - at[k]) / (at[k + 1] - at[k]) * (base[k + 1] - base[k]) + base[k];
                break;
            }
        }
        b.torque[i] = y;
        const float ps = static_cast<float>(x * y * 2.0f * kPi / 9.8f / 4500.0f);
        if (b.ps < ps) { b.ps = ps; b.ps_rpm = x; }
    }
    return b;
}

struct Tables {
    uint8_t raw[kTableBytes];
    float at(uint32_t va, int level) const { return getf(&raw[va - kTables + 4 * static_cast<uint32_t>(level)]); }
};

// FUN_00173630. `lv` = the engine level 0..10.
void apply_parts(const Tables& t, const uint8_t* r, int lv, Record& d) {
    const float mass = d.f(0x214);
    const auto level = [r](size_t o) { return std::min<int>(r[o], 5); };
    float front = 0.0f, rear = 0.0f;           // weight added over each axle (kg)
    float low = 1.0f, high = 1.0f;             // the exhaust lifts the curve below or above its peak
    const bool factory_turbo = d.d[0x2C5] != 0;

    static constexpr uint8_t kEngineMakers[4][3] = {{0, 1, 3}, {2, 1, 3}, {3, 4, 1}, {4, 4, 1}};
    static constexpr uint8_t kTurboMakers[4][3] = {{1, 0, 3}, {3, 4, 2}, {2, 1, 0}, {4, 3, 2}};
    d.mul(kPeak, set_bonus(r[0x0A], r + 0x0A, kEngineMakers, 3, 4));
    if (lv > 0) {
        static constexpr float kClass[8] = {0.8f, 1.0f, 1.4f, 1.15f, 1.55f, 1.55f, 1.8f, 1.0f};   // engine size class
        const uint8_t cls = d.d[0x2C4];
        front += (cls < 8 ? kClass[cls] : 2.0f) * t.at(0x396AC0, lv) * (factory_turbo ? 0.5f : 1.0f);
        if (lv > 2) d.add(0x258, lv < 6 ? 100.0f : 150.0f);    // idle speed
        d.set(0x3AC, d.f(0x3AC) - d.f(0x3AC) * 0.5f * (lv / 10.0f));
    }
    if (const int n = level(0x1B)) {           // exhaust
        front += t.at(0x396B10, n) * 15.0f;
        d.mul(kPeak, t.at(0x396AF0, n));
        (r[0x1A] == 1 ? high : low) += n * 0.05f;
    }
    if (!factory_turbo && r[0x11] != 0) {      // turbo kit
        front += mass * 0.03f;
        d.mul(kPeak, d.i(0x2E8) == 0 ? 1.25f : 1.3f);
        d.seti(0x3BC, 1);
        d.set(0x3C4, t.at(0x396B30, lv));
    }
    if (factory_turbo || r[0x11] != 0) {
        const int n = level(0x12);
        const auto part = [&](size_t o) { return std::min(level(o), n); };   // no better than the turbine
        if (n) { front += t.at(0x396B80, n) * 5.0f; d.mul(kPeak, t.at(0x396B60, n)); }
        if (const int k = part(0x13)) { front += t.at(0x396BC0, k) * 5.0f; d.mul(kPeak, t.at(0x396BA0, k)); }
        if (const int k = part(0x15)) { front += t.at(0x396C00, k) * 15.0f; d.mul(kPeak, t.at(0x396BE0, k)); }
        if (const int k = part(0x17)) d.mul(kPeak, t.at(0x396C20, k));
        d.mul(kPeak, set_bonus(r[0x0A], r + 0x12, kTurboMakers, 2, 1));
    }
    if (const int n = level(0x1E)) { front += t.at(0x396C60, n) * 15.0f; d.mul(kPeak, t.at(0x396C40, n)); }
    const float gears = d.i(0x170) / 5.0f;
    if (const int n = level(0x20)) {           // gearbox
        for (int i = 0; i < 9; ++i) {
            d.add(0x1A4 + 4 * i, t.at(0x396C80, n));
            if (i) d.set(0x1EC + 4 * i, std::max(0.2f, d.f(0x1EC + 4 * i) - n * 0.12f));   // shift times
        }
        d.add(0x17C, t.at(0x396CA0, n));
        front += gears * t.at(0x396CC0, n);
        for (int i = 1; i < 9; ++i) d.set(0x1A4 + 4 * i, d.f(0x1A4 + 4 * i) * (1.0f - 0.9f * (n / 5.0f) * ((i >> 3) + 1)));
    }
    if (const int n = level(0x21)) {           // clutch
        for (int i = 0; i < 9; ++i) d.add(0x1C8 + 4 * i, t.at(0x396CE0, n));
        d.add(0x3B0, t.at(0x396D00, n));
        front += gears * t.at(0x396D20, n);
        d.mul(0x3B8, 1.0f - 0.5f * (n / 5.0f));   // flywheel
    }
    if (const int n = level(0x24)) {           // suspension
        front -= t.at(0x396D40, n) * 0.5f;
        rear -= t.at(0x396D40, n) * 0.5f;
        for (size_t o : {0xE0, 0xF0, 0xF4, 0x104}) d.mul(o, n * 0.1f + 1.0f);
    }
    if (const int n = level(0x25)) {           // brakes
        const float k = t.at(0x396D80, n);
        d.mul(0x10C, k);
        d.mul(0x11C, k);
        d.set(0x108, d.f(0x108) / k);
        d.set(0x118, d.f(0x118) / k);
        d.add(0x13C, t.at(0x396DA0, n));
        d.set(0x12C, std::clamp(d.f(0x12C) + t.at(0x396DC0, n), 0.0f, std::max(0.0f, d.f(0x128))));
        d.add(kFrontWheelMass, t.at(0x396D60, n) * 0.5f);
        d.add(kRearWheelMass, t.at(0x396D60, n) * 0.5f);
    }
    if (r[0x2B] != 0) d.add(kFrontWheelMass, static_cast<int8_t>(r[0x2C]) - 3.0f);   // light wheels, one kilogram more per inch
    if (r[0x2F] != 0) d.add(kRearWheelMass, static_cast<int8_t>(r[0x30]) - 3.0f);
    const float wb = d.f(0x218), share = (wb * 0.5f + d.f(0x30)) / wb;
    if (const int n = level(0x27)) {           // roll bars
        d.add(0x25C, t.at(0x396E00, n));
        d.add(0x3B0, t.at(0x396E20, n));
        front += (1.0f - share) * mass * t.at(0x396DE0, n);
        rear += share * mass * t.at(0x396DE0, n);
    }
    if (const int n = level(0x28)) {           // weight reduction
        d.add(0x25C, -t.at(0x396E60, n));
        front -= share * mass * t.at(0x396E40, n);
        rear -= (1.0f - share) * mass * t.at(0x396E40, n);
    }
    constexpr size_t kDrag = 0x23C, kDownF = 0x230, kDownR = 0x234;
    if (const int kind = r[0x39]) {            // rear wing
        rear += (d.i(0x2EC) == 0 ? 0.0f : -3.0f) + (kind == 4 || kind == 3 ? 3.0f : kind == 2 ? 4.0f : kind == 1 ? 2.0f : 0.0f);
        d.mul(kDrag, 0.975f);
        d.add(kDownR, 162.38266f);
    }
    if (r[0x32] != 0) {                        // bonnet
        front += r[0x32] == 1 ? -11.0f : r[0x32] == 2 ? -9.0f : 0.0f;
        d.mul(kDrag, 0.975f);
        d.add(kDownF, 32.47653f);
    }
    rear += r[0x33] == 1 ? -14.0f : r[0x33] == 2 ? -12.0f : 0.0f;   // boot lid
    if (r[0x31] != 0) { front += 1.5f; rear += 1.5f; }
    if (r[0x35] != 0) { front += 1.0f; d.add(kDownF, 75.77857f); }
    if (r[0x38] != 0) {                        // body kit: wider tracks
        d.add(0x21C, d.f(0x224));
        d.add(0x220, d.f(0x228));
        d.mul(kDrag, 0.925f);
        front += mass * 0.02f * (1.0f - share);
        rear += mass * 0.02f * share;
        d.add(kDownF, 108.255104f);
        d.add(kDownR, r[0x39] == 0 ? 108.255104f : 54.127552f);
    }
    if (front + rear != 0.0f) {
        const float now = mass + front + rear;
        d.set(0x214, now);
        d.mul(0x14, now / mass);
    }
    for (int i = 0; i < 9; ++i) if (d.f(0x1C8 + 4 * i) > 1.0f) d.set(0x1C8 + 4 * i, 1.0f);
    if (d.f(0x3B0) > 1.0f) d.set(0x3B0, 1.0f);
    if (d.f(0x25C) > 1.0f) d.set(0x25C, 1.0f);

    int top = 0;
    for (int i = 0; i < 31 && !top; ++i) if (d.f(kCurve + 4 * (i + 1)) == 1.0f) top = i + 1;
    if (low > 1.0f) {
        for (int i = top - 1; i >= 0; --i) {
            const float c = d.f(kCurve + 4 * i), cap = d.f(kCurve + 4 * (i + 1)) * 0.99f;
            if (c < cap) d.set(kCurve + 4 * i, std::min(c * low, cap));
        }
    }
    if (high > 1.0f) {
        for (int i = top + 1; i < 32; ++i) {
            const float c = d.f(kCurve + 4 * i), cap = d.f(kCurve + 4 * (i - 1)) * 0.975f;
            if (c < cap) d.set(kCurve + 4 * i, std::min(c * high, cap));
        }
    }
}

// FUN_00174ED0 without the alignment and the torque split, which the car physics applies itself (CarTune).
void apply_settings(const uint8_t* r, TunedCar& out, Record& d) {
    const auto s8 = [r](size_t o) { return static_cast<float>(static_cast<int8_t>(r[o])); };
    const auto s16 = [r](size_t o) { return static_cast<float>(static_cast<int16_t>(r[o] | (r[o + 1] << 8))); };
    const auto step = [&](size_t o) { const float v = s8(o); return v == 0.0f ? 1.0f : std::pow(1.1486983f, v); };   // 0x3F93088C
    if (r[0x39] != 0) d.add(0x234, s8(0x6A) * 0.04f * 103.0f * 103.0f / 9.8f);
    const auto spring = [&](size_t k, size_t bar, size_t set_k, size_t set_bar) {
        const float sum = d.f(k) + d.f(bar);
        if (s8(set_k) != 0.0f) d.set(k, std::max(0.0f, d.f(k) + sum * s8(set_k) * 0.02f));
        if (s8(set_bar) != 0.0f) d.set(bar, std::max(0.0f, d.f(bar) + sum * s8(set_bar) * 0.02f));
    };
    spring(0xE0, 0xF0, 0x5C, 0x60);
    spring(0xF4, 0x104, 0x5D, 0x61);
    for (size_t o : {0xE4, 0xE8}) d.set(o, std::min(1.0f, d.f(o) * step(0x5E)));
    for (size_t o : {0xF8, 0xFC}) d.set(o, std::min(1.0f, d.f(o) * step(0x5F)));
    const float hf = s8(0x62) * 0.006f, hr = s8(0x63) * 0.006f;
    out.ride_f = -hf;
    out.ride_r = -hr;
    d.add(0x34, (hf + hr) * 0.5f);
    for (size_t o : {0x98, 0x9C}) d.add(o, hf);
    for (size_t o : {0xD8, 0xDC}) d.add(o, hr);
    d.set(0x140, 0.5f);
    d.mul(0x10C, (s8(0x64) - 5.0f) * 0.1f + 1.0f);
    d.mul(0x11C, (s8(0x65) - 5.0f) * 0.1f + 1.0f);
    d.mul(0x138, step(0x66));
    d.set(0x110, s8(0x57) * 0.1f);
    d.set(0x120, s8(0x57) * 0.1f);
    for (size_t i = 0; i < 8; ++i) {           // gear ratios 1..8; the readers take the size of a stored ratio
        const size_t o = 0x184 + 4 * i;
        if (s16(0x42 + 2 * i) != 0.0f) d.set(o, std::fabs(d.f(o)) + s16(0x42 + 2 * i) / 1000.0f);
    }
    d.add(0x174, s16(0x40) / 1000.0f);
    if (r[0x23] != 0) {                        // limited-slip differential: 1 way, 1.5 way, 2 way
        const float coast = r[0x22] == 0 ? 0.0f : r[0x22] == 1 ? 0.5f : 1.0f;
        const int layout = d.i(0x164);
        const auto lsd = [&](size_t o, size_t pre, size_t lock) {
            d.set(o, s8(lock) * 0.25f);
            d.set(o + 4, s8(lock) * 0.25f * coast);
            d.set(o + 8, s8(pre) * 8.0f);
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
    const int shift = static_cast<int8_t>(r[0x6B]);
    if (shift_band && shift != 0) {
        const Band b = power_band(d, shift);
        for (int i = 0; i < 32; ++i) d.set(kCurve + 4 * i, b.torque[i] / d.f(kPeak));
    }
    return true;
}

}  // namespace

bool tune_car(const IFileSource& game, const uint8_t* db, const uint8_t* r, TunedCar& out, std::string& err) {
    return tune(game, db, r, true, out, err);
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
    out.weight_kg = static_cast<int>(d.f(kRearWheelMass) * 2.0f + d.f(kFrontWheelMass) * 2.0f + d.f(0x214));
    out.cc = geti(rec + 0x288);
    out.ps = static_cast<int>(b.ps);
    out.ps_rpm = static_cast<int>(b.ps_rpm);
    out.torque_x10 = static_cast<int>(d.f(kPeak) / 9.8f * 10.0f);
    out.torque_rpm = static_cast<int>(b.torque_rpm);
    return true;
}

}  // namespace game
