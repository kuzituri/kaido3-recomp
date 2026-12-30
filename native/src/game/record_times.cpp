#include "game/record_times.h"

#include <algorithm>

namespace game {
namespace {

constexpr int kTimeRecords = 0x15E70;   // 0x630 a course, 0x318 a direction, 0x108 a category
constexpr int kFree = 0x28, kUsed = 0x2C, kCount = 0x30, kEntries = 0x34, kBest = 0xD4;
constexpr int kPlaces = 10;
constexpr size_t kPointsAt = 0xEC68;
constexpr int kPointsMax = 999;
constexpr uint32_t kTocTargets = 3138;   // 6 words a course: price, RP, TIME ATTACK (two directions, 1/60 s), CA ATTACK (two directions)
constexpr int kNewBest = 5;

int block_of(const RecordRun& r) { return kTimeRecords + r.course * 0x630 + r.dir * 0x318 + r.category * 0x108; }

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
        if (time_at(save, entry + 8) + time_at(save, entry + 12) > total) break;
    }
    return n;
}

int record_points(const saveio::SaveData& save, const RecordRun& run, const RecordTarget& target) {
    int rp = 1;
    if (record_rank(save, run) == 0) rp += kNewBest;
    if (sum_of(run) < target.ms) rp += target.points;
    if (run.hits == 0) rp += run.course <= 10 ? 15 : run.course <= 18 ? 5 : 1;
    return rp;
}

int record_store(saveio::SaveData& save, const RecordRun& run, int points) {
    if (!save.usable()) return kPlaces;
    put16(save, static_cast<int>(kPointsAt), std::min(save.s16(kPointsAt) + points, kPointsMax));
    const int place = record_rank(save, run), block = block_of(run);
    if (place == 0) {
        for (int i = 0; i < 10; ++i)
            put32(save, block + kBest + 4 * i, i < static_cast<int>(run.sections.size()) ? packed(run.sections[i]) : 0);
        put32(save, block + kBest + 0x28, static_cast<uint32_t>(std::min<size_t>(run.sections.size(), 10)));
        put32(save, block + kBest + 0x2C, packed(run.loss_ms));
        put32(save, block + kBest + 0x30, static_cast<uint32_t>(run.hits));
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
    put32(save, entry + 8, packed(sum_of(run)));
    put32(save, entry + 12, packed(run.loss_ms));
    return place;
}

RecordTarget record_target(const IFileSource& game, int course, int dir) {
    BuildToc toc;
    std::vector<uint8_t> raw;
    std::string err;
    const size_t at = static_cast<size_t>(course) * 24;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocTargets, raw, err) || raw.size() < at + 24) return {};
    const auto word = [&](size_t o) { return static_cast<int64_t>(raw[o] | raw[o + 1] << 8 | raw[o + 2] << 16) | static_cast<int64_t>(raw[o + 3]) << 24; };
    return {static_cast<int>(word(at + 4)), word(at + 8 + 4 * static_cast<size_t>(dir)) * 1000 / 60};
}

}  // namespace game
