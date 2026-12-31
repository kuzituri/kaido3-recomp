#include "formats/replay_file.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "formats/car_db.h"
#include "formats/save_data.h"
#include "formats/save_writer.h"
#include "formats/toc.h"
#include "game/car_physics.h"

namespace replayio {

namespace {

using Bytes = std::vector<uint8_t>;

constexpr size_t kCars = 0x20, kCarBytes = 0x6B0, kResult = 0xD90, kResultCar = 0x94, kCondition = 0xED0;
constexpr size_t kRunCount = 0xFB0, kRuns = 0xFB4, kRunBytes = 0x84, kMaxRuns = 512, kCameras = 0x117C0;
constexpr uint32_t kDbToc = 2870, kWheelToc = 2869;
constexpr size_t kDbCar = 0x1C00, kWheel = 0x2C;
constexpr int kChannels = 6;

void put8(Bytes& d, size_t o, uint32_t v) { d[o] = static_cast<uint8_t>(v); }
void put16(Bytes& d, size_t o, uint32_t v) {
    for (size_t i = 0; i < 2; ++i) d[o + i] = static_cast<uint8_t>(v >> (8 * i));
}
void put32(Bytes& d, size_t o, uint32_t v) {
    for (size_t i = 0; i < 4; ++i) d[o + i] = static_cast<uint8_t>(v >> (8 * i));
}
void putf(Bytes& d, size_t o, float v) {
    uint32_t w;
    std::memcpy(&w, &v, 4);
    put32(d, o, w);
}
uint32_t get16(const Bytes& d, size_t o) { return uint32_t(d[o]) | uint32_t(d[o + 1]) << 8; }
uint32_t get32(const Bytes& d, size_t o) { return get16(d, o) | get16(d, o + 2) << 16; }
float getf(const Bytes& d, size_t o) {
    const uint32_t w = get32(d, o);
    float v;
    std::memcpy(&v, &w, 4);
    return v;
}

// Minutes from bit 1, seconds from bit 16, milliseconds from bit 22.
uint32_t pack_time(int64_t ms) {
    ms = std::clamp<int64_t>(ms, 0, 99 * 60000 + 59999);
    return static_cast<uint32_t>(ms / 60000) << 1 | static_cast<uint32_t>(ms / 1000 % 60) << 16 | static_cast<uint32_t>(ms % 1000) << 22;
}
int64_t unpack_time(uint32_t v) {
    return static_cast<int64_t>((v >> 1) & 0x7FFFu) * 60000 + static_cast<int64_t>((v >> 16) & 0x3Fu) * 1000 + static_cast<int64_t>(v >> 22);
}

// The block of one car: its record, then the parts of its entry in the car data that the race uses.
bool put_car(const IFileSource& game, const Bytes& db, const Bytes& wheels, const Car& car, int course, int weather, bool tour, uint8_t* out, std::string& err) {
    const std::vector<uint8_t>& rec = car.record;
    if (rec.size() < 0xD0) {
        err = "car record too short";
        return false;
    }
    std::memcpy(out, rec.data(), 0xC4);
    // The cars of rivals race on the tyres for the weather (FUN_002C3A50, car_physics.cpp).
    static constexpr uint8_t kTyres[6] = {1, 2, 3, 0, 2, 3};
    if (!tour && (rec[0xC4] == 2 || rec[0xC4] == 3))
        for (size_t o : {0x28, 0x2C})
            if (rec[o + 2] != 0 && weather >= 0 && weather < 6) out[o + 1] = course == 11 ? 0 : kTyres[weather];
    const size_t id = rec[8] | static_cast<size_t>(rec[9]) << 8;
    if ((id + 1) * kDbCar > db.size()) {
        err = "bad car id";
        return false;
    }
    const uint8_t* r = &db[id * kDbCar];
    const int row = static_cast<int>((rec[0xB] + rec[0xD] + rec[0xF]) / 3.0f * 10.0f);
    uint8_t w[4];
    if (!cardb::elf_read(game, 0x3DEC30u + 4u * static_cast<uint32_t>(row), w, 4, err)) return false;
    const size_t level = w[0];
    if (0x310 + (level + 1) * 0xCC > kDbCar) {
        err = "bad engine level";
        return false;
    }
    std::memcpy(out + 0x160, r, 0x278);
    std::memcpy(out + 0xD0, r + 0x280, 0x90);
    std::memcpy(out + 0x3E0, r + 0x310 + level * 0xCC, 0xCC);
    std::memcpy(out + 0x4AC, r + 0xBD4, 0x5C);
    std::memcpy(out + 0x508, r + 0x1360, 0x5C);
    std::memcpy(out + 0x5BC, r + 0x1AEC, 0xDC);
    for (int i = 0; i < 2; ++i) {   // wheels: front, rear
        const size_t n = rec[i ? 0x2F : 0x2B];
        if (n * kWheel > wheels.size()) {
            err = "bad wheel";
            return false;
        }
        std::memcpy(out + (i ? 0x590 : 0x564), n ? &wheels[(n - 1) * kWheel] : r + 0x1BC8, kWheel);
    }
    out[0x6A0] = car.rival ? 2 : 1;
    out[0x6A4] = car.automatic ? 1 : 0;
    out[0x6A8] = static_cast<uint8_t>(game::engine_wear_percent(rec.data()));
    return true;
}

// Runs {value, frames} of six channels in records of 0x84 bytes, in the order in which they were opened.
void put_steps(Bytes& p, const std::vector<Step>& steps) {
    size_t n = 0;
    struct Channel {
        size_t record = kMaxRuns;
        int runs = 0;
        uint32_t value = 0;
    } ch[kChannels];
    const auto open = [&](int c) {
        ch[c].runs = 0;
        ch[c].record = n;
        if (n < kMaxRuns) put32(p, kRuns + kRunBytes * n++, static_cast<uint32_t>(c));
    };
    for (size_t i = 0; i < kMaxRuns; ++i) put32(p, kRuns + kRunBytes * i, 0xFFFFFFFFu);
    for (int c = 0; c < kChannels; ++c) open(c);
    for (const Step& s : steps) {
        const uint32_t now[kChannels] = {s.throttle, s.brake, s.handbrake, s.steer, s.type, s.buttons};
        for (int c = 0; c < kChannels; ++c) {
            Channel& k = ch[c];
            const int room = c == 5 ? 42 : 64;
            const size_t lengths = c == 5 ? 0x58 : 0x44;
            if (k.record < kMaxRuns && k.runs > 0 && k.value == now[c]) {
                uint8_t& len = p[kRuns + kRunBytes * k.record + lengths + static_cast<size_t>(k.runs - 1)];
                if (len < 255) {
                    ++len;
                    continue;
                }
            }
            if (k.runs == room) open(c);
            if (k.record >= kMaxRuns) continue;
            const size_t at = kRuns + kRunBytes * k.record;
            if (c == 5) put16(p, at + 4 + 2 * static_cast<size_t>(k.runs), now[c]);
            else put8(p, at + 4 + static_cast<size_t>(k.runs), now[c]);
            p[at + lengths + static_cast<size_t>(k.runs++)] = 1;
            k.value = now[c];
        }
    }
    put32(p, kRunCount, static_cast<uint32_t>(n));
}

std::string slot_name(int slot, Set set = Set::kConquest, const Preview& race = {}) {
    static constexpr const char* kName[6] = {"RCQ", "RTA", "RCA", "T", "C", "REC"};   // 0x3C78E0
    std::string s = std::string("BISLPM-66022-") + kName[static_cast<size_t>(set)];
    if (set == Set::kGhostTa || set == Set::kGhostCa) {   // FUN_00229BE0
        for (int v : {race.course, race.dir, race.weather}) s += static_cast<char>('A' + v);
    }
    return s + '.' + static_cast<char>('0' + slot / 10) + static_cast<char>('0' + slot % 10);
}

// Text of the title: the course, the weather and the direction (FUN_00229BE0) or the level (FUN_00229AE0), then the number.
bool title_tail(const IFileSource& game, const Preview& v, int slot, std::string& out, std::string& err) {
    const auto text = [&](uint32_t pointer) {
        uint8_t w[4];
        if (!cardb::elf_read(game, pointer, w, 4, err)) return false;
        const uint32_t at = uint32_t(w[0]) | uint32_t(w[1]) << 8 | uint32_t(w[2]) << 16 | uint32_t(w[3]) << 24;
        for (uint32_t i = 0; at != 0 && i < 0x40; ++i) {
            uint8_t c = 0;
            if (!cardb::elf_read(game, at + i, &c, 1, err)) return false;
            if (c == 0) break;
            out.push_back(static_cast<char>(c));
        }
        return true;
    };
    if (v.course < 0 || v.course > 20 || v.weather < 0 || v.weather > 5 || v.dir < 0 || v.dir > 1) {
        err = "bad race in the replay";
        return false;
    }
    if (!text(0x3C6610u + 4u * static_cast<uint32_t>(v.course)) || !text(0x3C6670u + 4u * static_cast<uint32_t>(v.weather)) ||
        !text(0x3C6688u + 4u * static_cast<uint32_t>(v.dir)) || !text(0x3C78D8u))
        return false;
    out[out.size() - 3] = static_cast<char>(out[out.size() - 3] + (slot + 1) / 10);
    out[out.size() - 1] = static_cast<char>(out[out.size() - 1] + (slot + 1) % 10);
    return true;
}

}  // namespace

uint8_t steer_byte(float steer) {
    const float value = -std::clamp(steer, -1.0f, 1.0f);
    if (value <= -1.0f) return 0;
    if (value >= 1.0f) return 255;
    const bool right = value > 0.0f;
    const float raw = value * 255.0f * 0.5f + (right ? 127.0f : 128.0f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(raw)), right ? 128 : 0, right ? 255 : 128));
}

float steer_value(uint8_t byte) {
    const float value = 2.0f * static_cast<float>(static_cast<int>(byte) - (byte > 0x80 ? 0x7F : 0x80)) / 255.0f;
    return -std::clamp(value, -1.0f, 1.0f);
}

bool read(const std::vector<uint8_t>& file, Race& out) {
    Preview preview;
    if (!parse(file, preview)) return false;
    const uint8_t* p = &file[16];
    const uint32_t ncars = get32(file, 16 + 0xD80);
    if (ncars != 1 && ncars != 2) return false;
    const uint32_t nruns = get32(file, 16 + kRunCount);
    if (nruns > kMaxRuns) return false;

    Race r;
    r.course = p[4];
    r.dir = p[5];
    r.weather = p[6];
    r.night = p[7];
    r.start_entry = static_cast<int>(get16(file, 16 + 8));
    r.goal_entry = static_cast<int>(get16(file, 16 + 0xA));
    r.ca_open = get32(file, 16 + 0xC);
    r.cars.reserve(ncars);
    for (uint32_t i = 0; i < ncars; ++i) {
        const uint8_t* c = p + kCars + i * kCarBytes;
        Car car;
        car.record.assign(0xD8, 0);
        std::memcpy(car.record.data(), c, 0xC4);
        car.rival = c[0x6A0] == 2;
        car.automatic = c[0x6A4] != 0;
        // The file has the loss of torque in percent instead of the wear: the wear that gives the same loss.
        const float wear = (static_cast<float>(std::min<int>(c[0x6A8], 30)) + 0.5f) / 30.0f * 100.0f;
        if (c[0x6A8] != 0) std::memcpy(car.record.data() + 0xC8, &wear, 4);
        car.sp = static_cast<int32_t>(get32(file, 16 + kResult + i * kResultCar + 0x38));
        r.cars.push_back(std::move(car));
    }
    r.kind = p[kCondition];
    r.race_type = p[0xEE4];
    r.tour = r.race_type == 0 && p[kCondition + 1] == 3;
    r.practice = r.race_type == 4;
    r.rival_id = static_cast<int>(get32(file, 16 + 0xEF0));
    r.ability = get32(file, 16 + 0xEF4);
    r.mark = get32(file, 16 + 0xEF8);
    r.speed_factor = getf(file, 16 + 0xEFC);
    r.limit_ms = unpack_time(get32(file, 16 + 0xED4));
    r.target_points = static_cast<int32_t>(get32(file, 16 + 0xED8));
    r.finished = p[0xEC8] != 0;
    r.won = p[0xEC9] != 0;
    r.end_step = get32(file, 16 + 0xEC0);
    r.gym_level = p[0xF40];
    for (size_t i = 0; i < 5; ++i) r.cameras[i] = get32(file, 16 + kCameras + 4 * i);

    std::vector<uint16_t> ch[kChannels];
    for (uint32_t i = 0; i < nruns; ++i) {
        const size_t at = 16 + kRuns + kRunBytes * i;
        const int32_t c = static_cast<int32_t>(get32(file, at));
        if (c < -1 || c >= kChannels) return false;
        if (c == -1) continue;
        const int room = c == 5 ? 42 : 64;
        const size_t lengths = c == 5 ? 0x58 : 0x44;
        for (int k = 0; k < room; ++k) {
            const uint8_t len = file[at + lengths + static_cast<size_t>(k)];
            if (len == 0) break;
            const uint16_t val = c == 5 ? static_cast<uint16_t>(get16(file, at + 4 + 2 * static_cast<size_t>(k)))
                                        : static_cast<uint16_t>(file[at + 4 + static_cast<size_t>(k)]);
            ch[c].insert(ch[c].end(), len, val);
        }
    }
    const size_t nsteps = ch[0].size();
    if (nsteps == 0) return false;
    for (int c = 1; c < kChannels; ++c)
        if (ch[c].size() != nsteps) return false;
    r.steps.resize(nsteps);
    for (size_t i = 0; i < nsteps; ++i) {
        Step& s = r.steps[i];
        s.throttle = static_cast<uint8_t>(ch[0][i]);
        s.brake = static_cast<uint8_t>(ch[1][i]);
        s.handbrake = static_cast<uint8_t>(ch[2][i]);
        s.steer = static_cast<uint8_t>(ch[3][i]);
        s.type = static_cast<uint8_t>(ch[4][i]);
        s.buttons = ch[5][i];
    }
    out = std::move(r);
    return true;
}

bool load(const std::string& root, Set set, int slot, Race& out, std::string& err, const Preview& race) {
    if (root.empty() || slot < 0 || slot >= kSlots) {
        err = "bad replay slot";
        return false;
    }
    const std::string name = slot_name(slot, set, race);
    Bytes d;
    if (!saveio::read_file((std::filesystem::path(root) / name / name).string(), d)) {
        err = "cannot read replay";
        return false;
    }
    if (!read(d, out)) {
        err = "bad replay";
        return false;
    }
    return true;
}

bool build(const IFileSource& game, const Race& race, std::vector<uint8_t>& out, std::string& err) {
    if (race.cars.empty() || race.cars.size() > 2 || race.steps.empty()) {
        err = "no race to save";
        return false;
    }
    BuildToc toc;
    Bytes db, wheels, p(kPayload, 0);
    if (!toc.load(game, err) || !toc.read_entry(game, kDbToc, db, err) || !toc.read_entry(game, kWheelToc, wheels, err)) return false;

    put32(p, 0, static_cast<uint32_t>(kPreview));
    put8(p, 4, static_cast<uint32_t>(race.course));
    put8(p, 5, static_cast<uint32_t>(race.dir));
    put8(p, 6, static_cast<uint32_t>(race.weather));
    put8(p, 7, static_cast<uint32_t>(race.night));
    put16(p, 8, static_cast<uint32_t>(race.start_entry));
    put16(p, 0xA, static_cast<uint32_t>(race.goal_entry));
    put32(p, 0xC, race.ca_open);
    put32(p, 0x10, 0xFFFFFFFFu);
    for (size_t i = 0; i < race.cars.size(); ++i) {
        if (!put_car(game, db, wheels, race.cars[i], race.course, race.weather, race.record && race.tour, &p[kCars + i * kCarBytes], err)) return false;
        put32(p, kResult + i * kResultCar + 0x38, static_cast<uint32_t>(race.cars[i].sp));
    }
    put32(p, 0xD80, static_cast<uint32_t>(race.cars.size()));

    put32(p, kResult, pack_time(race.time_ms));
    put32(p, kResult + 4, pack_time(race.time_ms));
    put32(p, kResult + 0x2C, 1);
    putf(p, kResult + 0x78, race.mean_kmh);
    put32(p, kResult + 0x7C, race.samples);
    putf(p, kResult + 0x80, race.max_kmh);
    putf(p, kResult + 0x8C, race.distance_km);
    put32(p, 0xEC0, race.end_step);
    putf(p, 0xEC4, race.gap_m);
    put8(p, 0xEC8, race.finished ? 1 : 0);
    put8(p, 0xEC9, race.won ? 1 : 0);
    putf(p, 0xECC, race.power_diff);

    put8(p, kCondition, race.kind);
    put8(p, kCondition + 1, 1);
    for (size_t i = 0; i < 6; ++i) put8(p, 0xEDC + i, race.date[i]);
    put8(p, 0xEE2, race.nick[0]);
    put8(p, 0xEE3, race.nick[1]);
    put8(p, 0xEE4, race.practice ? 4 : 2);
    put8(p, 0xEE5, race.practice ? 0 : 4);
    put32(p, 0xEE8, static_cast<uint32_t>(race.days));
    put32(p, 0xEEC, static_cast<uint32_t>(race.cp_k));
    if (!race.practice && !race.record) {
        put32(p, 0xED4, pack_time(race.limit_ms));
        put32(p, 0xED8, static_cast<uint32_t>(race.target_points));
        put32(p, 0xEF0, static_cast<uint32_t>(race.rival_id));
        put32(p, 0xEF4, race.ability);
        put32(p, 0xEF8, race.mark);
        putf(p, 0xEFC, race.speed_factor);
        if (race.kind == 0) put32(p, 0xF3C, 12000);   // SP of our car at the start: the replay of an SP battle ends at GO without it
    }
    if (race.record) {   // TIME ATTACK of RECORD CHALLENGE, as the original writes it
        put16(p, 8, race.dir != 0 ? 0u : 9u);   // the whole course, by its entries
        put16(p, 0xA, race.dir != 0 ? 9u : 0u);
        for (uint32_t o : {0x78u, 0x7Cu, 0x80u, 0x8Cu}) put32(p, kResult + o, 0);
        const size_t n = std::min<size_t>(race.sections.size(), 10);
        for (size_t i = 0; i < 10; ++i) put32(p, kResult + 4 + 4 * i, i < n ? pack_time(race.sections[i]) : 0);
        put32(p, kResult + 0x2C, static_cast<uint32_t>(n));
        put32(p, kResult + 0x30, pack_time(race.loss_ms));
        put32(p, kResult + 0x34, static_cast<uint32_t>(race.hits));
        put32(p, kResult + 0x88, static_cast<uint32_t>(race.hits));
        put32(p, 0xEB8, static_cast<uint32_t>(race.points));
        put8(p, kCondition + 1, race.tour ? 3 : 2);
        put8(p, 0xEE4, 0);
        put8(p, 0xEE5, 4);
        put32(p, 0xEE8, 1);
        put32(p, 0xEEC, 0);
        put32(p, 0xEFC, 0);
        if (!race.tour) {   // SEEN: all 0 in a file of RECORD TOUR
            put8(p, 0xF8C, static_cast<uint32_t>(race.category));
            put8(p, 0xF8D, 2);   // no ghost
            for (size_t i = 0; i < 6; ++i) put32(p, 0xF90 + 4 * i, race.targets[i]);
        }
    }
    put_steps(p, race.steps);
    for (size_t i = 0; i < 5; ++i) put32(p, kCameras + 4 * i, race.cameras[i]);

    out.assign(kFile, 0);
    std::memcpy(&out[16], p.data(), kPayload);
    put32(out, 0, static_cast<uint32_t>(kPreview));
    put32(out, 4, saveio::crc16_ccitt(p.data(), kPreview));
    put32(out, 8, static_cast<uint32_t>(kPayload));
    put32(out, 12, saveio::crc16_ccitt(p.data(), kPayload));
    return true;
}

bool parse(const std::vector<uint8_t>& f, Preview& v) {
    if (f.size() != kFile || get32(f, 0) != kPreview || get32(f, 8) != kPayload || get32(f, 4) != saveio::crc16_ccitt(&f[16], kPreview) ||
        get32(f, 12) != saveio::crc16_ccitt(&f[16], kPayload))
        return false;
    const uint8_t* p = &f[16];
    v.car_id = static_cast<int>(get16(f, 16 + 0x28));
    v.maker = p[0x165];
    v.drive_class = p[0x166];
    v.turbo = p[0x135] != 0 || p[0x31] != 0;
    v.course = p[4];
    v.dir = p[5];
    v.weather = p[6];
    v.night = p[7];
    v.kind = p[0xED0];
    v.race_type = p[0xEE4];
    v.mode = p[0xED1];
    v.rival_id = static_cast<int>(get32(f, 16 + 0xEF0));
    v.gym_level = p[0xF40];
    v.days = static_cast<int32_t>(get32(f, 16 + 0xEE8));
    v.day = p[0xEDF];
    v.month = p[0xEE0];
    v.year = 2000 + p[0xEE1];
    v.time_ms = unpack_time(get32(f, 16 + kResult)) + unpack_time(get32(f, 16 + kResult + 0x30));   // and the penalties
    return true;
}

std::array<Slot, kSlots> list(const std::string& root, Set set, const Preview& race) {
    std::array<Slot, kSlots> out;
    if (root.empty()) return out;
    namespace fs = std::filesystem;
    for (int i = 0; i < kSlots; ++i) {
        std::error_code ec;
        const std::string name = slot_name(i, set, race);
        const fs::path dir = fs::path(root) / name;
        if (!fs::exists(dir, ec) && !ec) continue;
        Bytes d;
        Slot& s = out[static_cast<size_t>(i)];
        s.state = saveio::read_file((dir / name).string(), d) && parse(d, s.preview) ? Slot::State::kValid : Slot::State::kBroken;
    }
    return out;
}

Set set_of(const Preview& race, bool ghost) {
    if (ghost) return race.kind == 1 ? Set::kGhostCa : Set::kGhostTa;
    return !race.record() ? Set::kConquest : race.tour() ? Set::kTour : race.kind == 1 ? Set::kCaAttack : Set::kTimeAttack;
}

bool write(const std::string& root, const IFileSource& game, int slot, const std::vector<uint8_t>& file, std::string& backup, std::string& err,
           bool ghost) {
    Preview v;
    if (slot < 0 || slot >= kSlots || !parse(file, v)) {
        err = "bad replay";
        return false;
    }
    std::string tail;
    if (!title_tail(game, v, slot, tail, err)) return false;
    static constexpr uint32_t kTitle[6] = {1, 2, 3, 5, 6, 4};   // table 0x3C78A0
    const Set set = set_of(v, ghost);
    return saveio::write_folder(root, slot_name(slot, set, v), game, kTitle[static_cast<size_t>(set)], tail, file, backup, err);
}

}  // namespace replayio
