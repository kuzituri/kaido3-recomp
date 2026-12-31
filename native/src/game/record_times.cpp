#include "game/record_times.h"

#include <algorithm>
#include <array>

#include "game/course_table.h"

namespace game {
namespace {

constexpr int kTimeRecords = 0x15E70;   // 0x630 a course, 0x318 a direction, 0x108 a category
constexpr int kPointRecords = 0xEC70;    // CA ATTACK: 0x600 a course, 0x300 a direction, 0x100 a category (FUN_00315330)
constexpr int kBestCap = 0xEC6C;
constexpr int kFree = 0x28, kUsed = 0x2C, kCount = 0x30, kEntries = 0x34, kBest = 0xD4;
constexpr int kPlaces = 10;
constexpr size_t kPointsAt = 0xEC68;
constexpr int kPointsMax = 999;
constexpr uint32_t kTocTargets = 3138;   // 6 words a course: price, RP, TIME ATTACK (two directions, 1/60 s), CA ATTACK (two directions)
constexpr int kNewBest = 5;

int block_of(const RecordRun& r) {
    if (r.kind == 1) return kPointRecords + r.course * 0x600 + r.dir * 0x300 + r.category * 0x100;
    return kTimeRecords + r.course * 0x630 + r.dir * 0x318 + r.category * 0x108;
}

int64_t sum_of(const RecordRun& r) {
    int64_t s = 0;
    for (int64_t v : r.sections) s += v;
    return s;
}

// A time: minutes * 2 (bit 0 = the sign), then thousandths * 64 + seconds.
int64_t time_at(const saveio::SaveData& s, int at) {
    const int lo = static_cast<uint16_t>(s.s16(at)), hi = static_cast<uint16_t>(s.s16(at + 2));
    const int64_t ms = (lo >> 1) * 60000LL + (hi & 0x3F) * 1000 + (hi >> 6);
    return (lo & 1) != 0 ? -ms : ms;
}

uint32_t packed(int64_t ms) {
    ms = std::clamp<int64_t>(ms, 0, 99LL * 60000 + 59999);
    return static_cast<uint32_t>(ms / 60000 << 1 | (ms / 1000 % 60) << 16 | (ms % 1000) << 22);
}

void put16(saveio::SaveData& s, int at, int v) {
    s.set_u8(at, static_cast<uint8_t>(v));
    s.set_u8(at + 1, static_cast<uint8_t>(v >> 8));
}

void put32(saveio::SaveData& s, int at, uint32_t v) {
    put16(s, at, static_cast<int>(v & 0xFFFF));
    put16(s, at + 2, static_cast<int>(v >> 16));
}

// Address of the link that leads to place `n`.
int link_to(const saveio::SaveData& s, int block, int n) {
    int at = block + kUsed;
    for (; n > 0; --n) at = block + std::clamp<int>(s.s16(at), 0, kPlaces - 1) * 4;
    return at;
}

}  // namespace

int record_rank(const saveio::SaveData& save, const RecordRun& run) {
    if (!save.usable()) return kPlaces;
    const int block = block_of(run), count = std::clamp<int>(save.s16(block + kCount), 0, kPlaces);
    const int64_t total = sum_of(run) + run.loss_ms;
    int n = 0;
    for (; n < count; ++n) {
        const int node = block + std::clamp<int>(save.s16(link_to(save, block, n)), 0, kPlaces - 1) * 4;
        const int entry = block + kEntries + std::clamp<int>(save.s16(node + 2), 0, kPlaces - 1) * 16;
        if (run.kind == 1) {   // the most points first, FUN_003163B0
            if (static_cast<int32_t>(save.u32(entry + 8)) < total) break;
            continue;
        }
        if (time_at(save, entry + 8) + time_at(save, entry + 12) > total) break;
    }
    return n;
}

int record_points(const saveio::SaveData& save, const RecordRun& run, const RecordTarget& target) {
    int rp = 1;
    if (record_rank(save, run) == 0) rp += kNewBest;
    if (run.kind == 1) rp += run.cap_records * 2;
    if (run.kind == 1 ? sum_of(run) >= target.ca : sum_of(run) < target.ms) rp += target.points;
    if (run.hits == 0) rp += run.course <= 10 ? 15 : run.course <= 18 ? 5 : 1;
    return rp;
}

int record_store(saveio::SaveData& save, const RecordRun& run, int points) {
    if (!save.usable()) return kPlaces;
    put16(save, static_cast<int>(kPointsAt), std::min(save.s16(kPointsAt) + points, kPointsMax));
    if (run.kind == 1) put32(save, kBestCap, static_cast<uint32_t>(run.best_cap));
    const int place = record_rank(save, run), block = block_of(run);
    if (place == 0) {
        for (int i = 0; i < 10; ++i)
            put32(save, block + kBest + 4 * i, i < static_cast<int>(run.sections.size()) ? run.kind == 1 ? static_cast<uint32_t>(run.sections[i]) : packed(run.sections[i]) : 0);
        put32(save, block + kBest + 0x28, static_cast<uint32_t>(std::min<size_t>(run.sections.size(), 10)));
        if (run.kind != 1) {
            put32(save, block + kBest + 0x2C, packed(run.loss_ms));
            put32(save, block + kBest + 0x30, static_cast<uint32_t>(run.hits));
        }
    }
    if (place >= kPlaces) return place;
    if (save.s16(block + kCount) == kPlaces) {   // the last one goes
        const int link = link_to(save, block, kPlaces - 1), node = save.s16(link);
        put16(save, link, save.s16(block + node * 4));
        put16(save, block + node * 4, save.s16(block + kFree));
        put16(save, block + kFree, node);
        put16(save, block + kCount, kPlaces - 1);
    }
    const int node = save.s16(block + kFree);
    if (node < 0 || node >= kPlaces) return kPlaces;   // a damaged list
    const int link = link_to(save, block, place);
    put16(save, block + kFree, save.s16(block + node * 4));
    put16(save, block + node * 4, save.s16(link));
    put16(save, link, node);
    put16(save, block + kCount, save.s16(block + kCount) + 1);
    const int entry = block + kEntries + std::clamp<int>(save.s16(block + node * 4 + 2), 0, kPlaces - 1) * 16;
    put16(save, entry, run.car);
    save.set_u8(entry + 2, static_cast<uint8_t>(run.weather));
    save.set_u8(entry + 3, static_cast<uint8_t>(run.night));
    put32(save, entry + 4, static_cast<uint32_t>(run.hits));
    put32(save, entry + 8, run.kind == 1 ? static_cast<uint32_t>(sum_of(run)) : packed(sum_of(run)));
    put32(save, entry + 12, packed(run.kind == 1 ? run.time_ms : run.loss_ms));
    return place;
}

std::string record_password(const RecordRun& run) {
    const bool ca = run.kind == 1;
    const int64_t total = std::clamp<int64_t>(ca ? run.time_ms : sum_of(run), 0, 99LL * 60000 + 59999);
    constexpr uint32_t kWeather[6] = {0, 2, 2, 1, 3, 3};   // FUN_0022A1A0
    uint32_t a[3];
    // Bits 0-1 of the first word: 0 = TIME ATTACK, 1 = CA ATTACK; bits 11-31 (desc 0xDCC) are the points (0 in TIME ATTACK).
    a[0] = (ca ? 1u | static_cast<uint32_t>(sum_of(run) & 0x1FFFFF) << 11 : 0u) | static_cast<uint32_t>(run.night & 1) << 2 | static_cast<uint32_t>(course_of_list(run.course) & 31) << 3 | static_cast<uint32_t>(run.dir & 1) << 8 |
           kWeather[std::clamp(run.weather, 0, 5)] << 9;
    a[1] = static_cast<uint32_t>(total / 60000) | static_cast<uint32_t>(total / 1000 % 60) << 7 | static_cast<uint32_t>(total % 1000) << 13 | static_cast<uint32_t>(run.car) << 23;
    a[2] = static_cast<uint32_t>(run.category & 3) | static_cast<uint32_t>((ca ? run.hits : run.loss_ms / 500) & 0x3FFF) << 2;
    // FUN_00385DB0: the complement of the sum of the big-endian halves goes into the last two bytes.
    uint32_t sum = 0;
    for (uint32_t w : a) sum += ((w & 0xFF) << 8 | (w >> 8 & 0xFF)) + ((w >> 16 & 0xFF) << 8 | w >> 24);
    sum = ~sum & 0xFFFF;
    a[2] |= (sum >> 8) << 16 | (sum & 0xFF) << 24;
    // FUN_003865F0, FUN_003864F0: the cipher.
    const auto rol = [](uint32_t v, uint32_t n) { n &= 31; return n == 0 ? v : v << n | v >> (32 - n); };
    uint32_t key[3] = {0x506A7270, 0x42543253, 0x46454443};
    std::array<uint32_t, 195> s;
    for (uint32_t i = 0; i < s.size(); ++i) s[i] = 0xB7E15163u + i * 0x9E3779B9u;
    uint32_t x = 0, y = 0;
    for (uint32_t k = 0; k < 585; ++k) {
        x = s[k % 195] = rol(s[k % 195] + x + y, 3);
        y = key[k % 3] = rol(key[k % 3] + x + y, x + y);
    }
    for (int i = 0; i < 3; ++i) a[i] += s[i];
    for (int r = 1; r <= 64; ++r)
        for (int i = 0; i < 3; ++i) a[i] = rol(a[i] ^ a[(i + 1) % 3], a[(i + 1) % 3]) + s[3 * r + i];
    // FUN_00386280: 5 bits a character.
    std::string out;
    for (int i = 0; i < 20; ++i) {
        const int bit = 5 * i;
        uint32_t v = a[bit / 32] >> (bit % 32);
        if (bit % 32 > 27 && bit / 32 < 2) v |= a[bit / 32 + 1] << (32 - bit % 32);
        out += "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"[v & 31];
    }
    return out;
}

std::vector<int64_t> record_best_points(const saveio::SaveData& save, int course, int dir, int category) {
    RecordRun r;
    r.kind = 1, r.course = course, r.dir = dir, r.category = category;
    const int block = block_of(r);
    std::vector<int64_t> out;
    if (!save.usable() || save.s16(block + kCount) == 0) return out;
    for (uint32_t i = 0; i < std::min<uint32_t>(save.u32(block + kBest + 0x28), 10); ++i) out.push_back(static_cast<int32_t>(save.u32(block + kBest + 4 * static_cast<int>(i))));
    return out;
}

int record_best_cap(const saveio::SaveData& save) { return save.usable() ? static_cast<int>(save.u32(kBestCap)) : 0; }

void buy_course(saveio::SaveData& save, int course, int price) {
    put16(save, static_cast<int>(kPointsAt), save.s16(kPointsAt) - price);
    put32(save, 0xD4E8, save.u32(0xD4E8) | 1u << course);
}

void fit_record_car(const PartList& parts, uint8_t* record, int course, int weather, bool normal, int maker, int drive) {
    constexpr int kOwnMaker = 0x11, kLongCourse = 10, kBrakePads = 0x227;
    if (!normal && maker != kOwnMaker) return;
    // Tyres: fine, rain and storm, snow and snowstorm, fog and the LONG COURSE.
    static constexpr int kNormal[4] = {0x23F, 0x245, 0x24C, 0x239}, kOther[4] = {0x241, 0x247, 0x24D, 0x23B};
    static constexpr int kKind[6] = {0, 1, 2, 3, 1, 2};
    if (weather >= 0 && weather < 6) parts.fit(record, parts.part((normal ? kNormal : kOther)[course == kLongCourse ? 3 : kKind[weather]]));
    if (normal && maker != kOwnMaker) parts.fit(record, parts.part(kBrakePads));
    // SPRING RATE at the rear, HAND BRAKE WORK.
    if (drive == 4) record[0x5D] = 4;
    else if (drive == 1 || drive == 2) record[0x5D] = 0xFE;
    else if (drive == 0) record[0x5D] = 5;
    record[0x66] = 2;
}

RecordTarget record_target(const IFileSource& game, int course, int dir) {
    BuildToc toc;
    std::vector<uint8_t> raw;
    std::string err;
    const size_t at = static_cast<size_t>(course) * 24;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocTargets, raw, err) || raw.size() < at + 24) return {};
    const auto word = [&](size_t o) { return static_cast<int64_t>(raw[o] | raw[o + 1] << 8 | raw[o + 2] << 16) | static_cast<int64_t>(raw[o + 3]) << 24; };
    RecordTarget out;
    for (size_t i = 0; i < 6; ++i) out.row[i] = static_cast<uint32_t>(word(at + 4 * i));
    out.points = static_cast<int>(word(at + 4));
    out.ca = static_cast<int>(word(at + 16 + 4 * static_cast<size_t>(dir)));
    out.ms = word(at + 8 + 4 * static_cast<size_t>(dir)) * 1000 / 60;
    return out;
}

}  // namespace game
