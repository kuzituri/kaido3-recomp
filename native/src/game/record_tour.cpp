#include "game/record_tour.h"

#include <algorithm>
#include <cstddef>
#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace game {
namespace {

constexpr int kTourBlockSize = 0xC50;
constexpr int kTourCarAt = 6;
constexpr int kTourStagesAt = 0xCC;
constexpr int kStageStride = 0x10C;
constexpr int kGroups = 4;
constexpr int kWeathers = 4;
constexpr uint32_t kTocTargets = 3139;

// Stage record offsets (section 4).
constexpr int kHeadFree = 0x30, kHeadUsed = 0x34, kHeadCount = 0x38, kEntries = 0x3C;
constexpr int kRef = 0x9C, kRefCount = 0xC4;
constexpr int kSec = 0xC8, kSecCount = 0xF0;
constexpr int kLoss = 0xF4, kHits = 0xF8, kPlace = 0xFC, kRetired = 0x100;
constexpr int kWeather = 0x104, kMask = 0x108;

bool has_block(const saveio::SaveData& s) {
    return s.sys.size() >= static_cast<size_t>(kTourAt + kTourBlockSize);
}

int stage_base(int stage) {
    return kTourAt + kTourStagesAt + stage * kStageStride;
}

uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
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

int rand_mod(Rng& rng, int n) {
    return n <= 0 ? 0 : static_cast<int>(rng() % static_cast<uint32_t>(n));
}

int rand_range(Rng& rng, int lo, int hi) {
    return hi <= lo ? lo : lo + rand_mod(rng, hi - lo);
}

}  // namespace

bool TourTables::load(const IFileSource& game, std::string& err) {
    if (!cardb::elf_read(game, 0x3DCD90u, reinterpret_cast<uint8_t*>(weather_chances.data()), sizeof(weather_chances), err)) return false;
    if (!cardb::elf_read(game, 0x3DCE20u, reinterpret_cast<uint8_t*>(mask_ranges.data()), sizeof(mask_ranges), err)) return false;
    if (!cardb::elf_read(game, 0x3DCE80u, reinterpret_cast<uint8_t*>(team_weights.data()), sizeof(team_weights), err)) return false;
    if (!cardb::elf_read(game, 0x3DCEB0u, reinterpret_cast<uint8_t*>(rival_ranges.data()), sizeof(rival_ranges), err)) return false;

    BuildToc toc;
    std::vector<uint8_t> raw;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocTargets, raw, err)) return false;
    constexpr size_t kExpected = static_cast<size_t>(kTourStages * kWeathers * 10 * 4);
    if (raw.size() < kExpected) {
        err = "tour target table too short";
        return false;
    }
    for (int s = 0; s < kTourStages; ++s) {
        for (int w = 0; w < kWeathers; ++w) {
            for (int i = 0; i < 10; ++i) {
                const size_t off = static_cast<size_t>(s * 0xA0 + w * 0x28 + i * 4);
                targets[s][w][i] = rd_u32(raw.data() + off);
            }
        }
    }
    return true;
}

int64_t TourTables::target_ms(int stage, int weather, int word) const {
    if (stage < 0 || stage >= kTourStages || weather < 0 || weather >= kWeathers || word < 0 || word >= 10) return 0;
    return static_cast<int64_t>(targets[stage][weather][word]) * 1000 / 60;
}

int tour_course(int stage) {
    static constexpr int kCourses[kTourStages] = {1, 9, 0, 4, 10, 3, 12, 2, 6, 5, 11};
    return (stage >= 0 && stage < kTourStages) ? kCourses[stage] : 0;
}

int tour_kind(int course, int weather) {
    const bool snow = (course == 5 || course == 6);
    switch (weather) {
        case 0: return 0;
        case 1: return 3;
        case 2: return snow ? 2 : 1;
        case 3: return snow ? 5 : 4;
        default: return 0;
    }
}

bool tour_open(const saveio::SaveData& save) {
    return save.usable() && has_block(save) && save.s16(kTourAt) == 1;
}

int tour_stage(const saveio::SaveData& save) {
    return has_block(save) ? static_cast<int>(save.s16(kTourAt + 2)) : 0;
}

int tour_group(const saveio::SaveData& save) {
    return has_block(save) ? static_cast<int>(save.u8(kTourAt + 4)) : 0;
}

void get_tour_car(const saveio::SaveData& save, uint8_t* out) {
    if (!out || !has_block(save)) return;
    std::memcpy(out, save.sys.data() + kTourAt + kTourCarAt, kTourCarSize);
}

void set_tour_car(saveio::SaveData& save, const uint8_t* car) {
    if (!car || !has_block(save)) return;
    std::memcpy(save.sys.data() + kTourAt + kTourCarAt, car, kTourCarSize);
}

TourStage read_tour_stage(const saveio::SaveData& save, int stage) {
    TourStage out;
    if (!has_block(save) || stage < 0 || stage >= kTourStages) return out;
    const int base = stage_base(stage);
    const int count = std::clamp<int>(save.s16(base + kHeadCount), 0, kTourTeams);
    int node = save.s16(base + kHeadUsed);
    out.order.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        if (node < 0 || node >= kTourTeams) break;
        const int entry_idx = save.s16(base + node * 4 + 2);
        if (entry_idx < 0 || entry_idx >= kTourTeams) break;
        const int e = base + kEntries + entry_idx * 8;
        out.order.push_back({save.s32(e + 4), time_at(save, e)});
        node = save.s16(base + node * 4);
    }
    out.reference_count = std::clamp<int>(save.s32(base + kRefCount), 0, 10);
    for (int i = 0; i < 10; ++i) out.reference[i] = time_at(save, base + kRef + 4 * i);
    const int sec_count = std::clamp<int>(save.s32(base + kSecCount), 0, 10);
    out.sections.resize(static_cast<size_t>(sec_count));
    for (int i = 0; i < sec_count; ++i) out.sections[i] = time_at(save, base + kSec + 4 * i);
    out.loss_ms = time_at(save, base + kLoss);
    out.hits = save.s32(base + kHits);
    out.place = std::clamp<int>(save.s32(base + kPlace), 0, kTourTeams - 1);
    out.retired = save.s32(base + kRetired) != 0;
    out.weather = std::clamp<int>(save.u8(base + kWeather), 0, kWeathers - 1);
    out.mask = save.u32(base + kMask);
    return out;
}

void write_tour_stage(saveio::SaveData& save, int stage, const TourStage& st) {
    if (!has_block(save) || stage < 0 || stage >= kTourStages) return;
    const int base = stage_base(stage);
    std::memset(save.sys.data() + base, 0, kStageStride);

    // The linked list in order (next = index of the next node, -1 at the end, entry = i), with heads at +0x30 (free), +0x34 (used),
    // each followed by -1, and the count at +0x38; as seen in the memory of the original.
    const int n = std::min<int>(static_cast<int>(st.order.size()), kTourTeams);
    for (int i = 0; i < n; ++i) {
        put16(save, base + i * 4, i + 1 < n ? i + 1 : -1);
        put16(save, base + i * 4 + 2, i);
        put32(save, base + kEntries + i * 8, packed(st.order[i].ms));
        save.set_s32(base + kEntries + i * 8 + 4, st.order[i].id);
    }
    for (int i = n; i < kTourTeams; ++i) {
        put16(save, base + i * 4, i + 1 < kTourTeams ? i + 1 : -1);
        put16(save, base + i * 4 + 2, i);
    }
    put16(save, base + kHeadFree, n < kTourTeams ? n : -1);
    put16(save, base + kHeadFree + 2, -1);
    put16(save, base + kHeadUsed, n > 0 ? 0 : -1);
    put16(save, base + kHeadUsed + 2, -1);
    put16(save, base + kHeadCount, n);

    for (int i = 0; i < 10; ++i) put32(save, base + kRef + 4 * i, packed(st.reference[i]));
    save.set_s32(base + kRefCount, std::clamp(st.reference_count, 0, 10));

    const int sec_count = std::min<int>(static_cast<int>(st.sections.size()), 10);
    for (int i = 0; i < sec_count; ++i) put32(save, base + kSec + 4 * i, packed(st.sections[i]));
    save.set_s32(base + kSecCount, sec_count);

    put32(save, base + kLoss, packed(st.loss_ms));
    save.set_s32(base + kHits, st.hits);
    save.set_s32(base + kPlace, std::clamp(st.place, 0, kTourTeams - 1));
    save.set_s32(base + kRetired, st.retired ? 1 : 0);
    save.set_u8(base + kWeather, static_cast<uint8_t>(std::clamp(st.weather, 0, kWeathers - 1)));
    put32(save, base + kMask, st.mask);
}

void new_tour(saveio::SaveData& save, const TourTables& tables, int group, const uint8_t* car_record, Rng& rng) {
    if (!has_block(save)) return;
    clear_tour(save);
    put16(save, kTourAt, 1);
    put16(save, kTourAt + 2, 0);
    save.set_u8(kTourAt + 4, static_cast<uint8_t>(std::clamp(group, 0, kGroups - 1)));
    set_tour_car(save, car_record);
    TourStage st;
    generate_stage(st, tables, group, rng);
    write_tour_stage(save, 0, st);
}

void generate_stage(TourStage& st, const TourTables& tables, int group, Rng& rng) {
    group = std::clamp(group, 0, kGroups - 1);
    const auto& wc = tables.weather_chances[group];
    if (wc[0] > 0 && rand_mod(rng, wc[0]) == 0) st.weather = 3;
    else if (wc[1] > 0 && rand_mod(rng, wc[1]) == 0) st.weather = 2;
    else if (wc[2] > 0 && rand_mod(rng, wc[2]) == 0) st.weather = 1;
    else st.weather = 0;

    // FUN_003180A0: pick n distinct random bits out of 1..7.
    const auto& mr = tables.mask_ranges[group];
    const int n = std::clamp(mr[0] + rand_mod(rng, std::max(1, mr[1] - mr[0] + 1)), 0, 7);
    std::array<int, 7> bits = {1, 2, 3, 4, 5, 6, 7};
    st.mask = 0;
    for (int i = 0; i < n; ++i) {
        const int j = i + rand_mod(rng, 7 - i);
        std::swap(bits[i], bits[j]);
        st.mask |= 1u << bits[i];
    }
}

void generate_rivals(TourStage& st, const TourTables& tables, int stage, int group, Rng& rng) {
    group = std::clamp(group, 0, kGroups - 1);
    const int w = std::clamp(st.weather, 0, kWeathers - 1);
    const auto& r = tables.rival_ranges[group];

    // Section 9 reads past the 40-byte row in the original game; 0 + random, as seen in its memory.
    int64_t base = 0;
    for (int i = 0; i < 10; ++i) {
        const int64_t ref = (i < 9 ? tables.target_ms(stage, w, i + 1) : 0) + rand_range(rng, r[0], r[1]);
        st.reference[i] = ref;
        base += ref;
    }
    st.reference_count = 10;

    // Weighted random draw without replacement of the 11 rival teams (FUN_00317EC0 / FUN_00317C90).
    std::array<int, 11> ids{};
    std::array<uint32_t, 11> weights = tables.team_weights;
    for (int i = 0; i < 11; ++i) ids[i] = i;
    st.order.clear();
    st.order.reserve(kTourTeams);
    int remaining = 11;
    for (int draw = 0; draw < 11; ++draw) {
        uint64_t total_w = 0;
        for (int i = 0; i < remaining; ++i) total_w += weights[i];
        int pick = 0;
        if (total_w > 0) {
            uint64_t x = static_cast<uint64_t>(rng()) % total_w;
            for (int i = 0; i < remaining; ++i) {
                if (x < weights[i]) {
                    pick = i;
                    break;
                }
                x -= weights[i];
            }
        } else {
            pick = rand_mod(rng, remaining);
        }
        st.order.push_back({ids[pick], base});
        base += rand_range(rng, r[2], r[3]);
        --remaining;
        ids[pick] = ids[remaining];
        weights[pick] = weights[remaining];
    }
}

void finish_stage(TourStage& st, const TourTables& tables, int stage, bool finished,
                  const std::vector<int64_t>& sections, int64_t loss_ms, int hits) {
    if (finished) {
        const size_t n = std::min<size_t>(sections.size(), 10);
        st.sections.assign(sections.begin(), sections.begin() + static_cast<ptrdiff_t>(n));
        st.loss_ms = loss_ms;
        st.hits = hits;
        st.retired = st.sections.empty();
    } else {
        st.sections.clear();
        st.loss_ms = tables.target_ms(stage, st.weather, 0);
        st.hits = 0;
        st.retired = true;
    }

    st.order.erase(std::remove_if(st.order.begin(), st.order.end(),
                                  [](const TourEntry& e) { return e.id == kTourPlayer; }),
                   st.order.end());
    const int64_t total = tour_time(st, true);
    size_t pos = 0;
    // Insert after strictly smaller times so ties favour the player (FUN_003172E0).
    while (pos < st.order.size() && st.order[pos].ms < total) ++pos;
    st.order.insert(st.order.begin() + static_cast<ptrdiff_t>(pos), {kTourPlayer, total});
    if (st.order.size() > kTourTeams) st.order.resize(kTourTeams);
    st.place = static_cast<int>(pos);
}

void commit_stage(saveio::SaveData& save, const TourTables& tables, const TourStage& st, Rng& rng) {
    if (!has_block(save)) return;
    const int cur = tour_stage(save);
    if (cur < 0 || cur >= kTourStages) return;
    write_tour_stage(save, cur, st);
    const int next = cur + 1;
    put16(save, kTourAt + 2, next);
    if (next < kTourStages) {
        TourStage next_stage;
        generate_stage(next_stage, tables, tour_group(save), rng);
        write_tour_stage(save, next, next_stage);
    }
}

void fit_tour_car(const PartList& parts, uint8_t* record, int group, const std::vector<uint8_t>& car_db) {
    const size_t at = static_cast<size_t>(record[8] | record[9] << 8) * cardb::kCarDbRecBytes;
    if (at + cardb::kCarDbRecBytes > car_db.size()) return;
    const auto fit = [&](int id) { parts.fit(record, parts.part(id)); };
    fit(car_db[at + 0x2C5] == 0 ? 0x169 : 0x168);
    if (group < 2) {   // R and J: as from the works
        std::memset(record + 0xA, 0, 0x34);
        return;
    }
    static constexpr int kEngine[4][7] = {{5, 0x83, 0x107, 0x17B, 0x193, 0x1C3, 0x1CF}, {0x53, 0xD1, 0x137, 0x181, 0x199, 0x1B1, 0x1DB},
                                          {0x2F, 0xA1, 0x125, 0x187, 0x1AB, 0x1BD, 0x1D5}, {0x77, 0xEF, 0x155, 0x18D, 0x1A5, 0x1BD, 0x1E1}};
    static constexpr int kRow[8] = {0, 0, 0, 1, 1, 2, 2, 3};
    if (car_db[at + 0x2C4] < 8)
        for (int id : kEngine[kRow[car_db[at + 0x2C4]]]) fit(id);
    for (int id : {0x16F, 0x1FF, 0x205, 0x20B, 0x211, 0x215, 0x223, 0x229, 0x22F, 0x235, 0x241}) fit(id);
}

void fit_tour_tyres(const PartList& parts, uint8_t* record, int course, int kind) {
    static constexpr int kTyres[6] = {0x23B, 0x247, 0x24D, 0x23B, 0x247, 0x24D};
    parts.fit(record, parts.part(course == 11 ? kTyres[0] : kTyres[std::clamp(kind, 0, 5)]));
}

int tour_points(int place) {
    return std::max(6 - place, 0);
}

std::vector<TourTotal> tour_totals(const saveio::SaveData& save, int stages, const TourStage* extra) {
    std::vector<TourTotal> totals(kTourTeams);
    for (int i = 0; i < kTourTeams; ++i) totals[i] = {i, 0};
    auto add = [&](const TourStage& st) {
        for (size_t i = 0; i < st.order.size(); ++i) {
            const int id = st.order[i].id;
            if (id >= 0 && id < kTourTeams) totals[id].points += tour_points(static_cast<int>(i));
        }
    };
    const int limit = std::clamp(stages, 0, kTourStages);
    for (int s = 0; s < limit; ++s) add(read_tour_stage(save, s));
    if (extra) add(*extra);
    std::sort(totals.begin(), totals.end(), [](const TourTotal& a, const TourTotal& b) {
        return a.points != b.points ? a.points > b.points : a.id < b.id;
    });
    return totals;
}

int64_t tour_time(const TourStage& st, bool with_loss) {
    int64_t total = 0;
    for (int64_t v : st.sections) total += v;
    return with_loss ? total + st.loss_ms : total;
}

void clear_tour(saveio::SaveData& save) {
    if (!has_block(save)) return;
    std::memset(save.sys.data() + kTourAt, 0, kTourBlockSize);
}

}  // namespace game
