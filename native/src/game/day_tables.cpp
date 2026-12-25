#include "game/day_tables.h"

#include <cstring>

#include "formats/car_db.h"
#include "formats/toc.h"

namespace game {
namespace {

constexpr size_t kTocCarDb = 2870;
constexpr size_t kTocCourse = 3101;
constexpr size_t kTocRival = 3102;
constexpr size_t kTocMail = 3125;
constexpr size_t kTocSponsor = 3126;
constexpr size_t kTocFixedCar = 3127;
constexpr size_t kTocStoryArgs = 3128;
constexpr size_t kTocUnlock = 3135;
constexpr size_t kTocHomeRules = 3136;

constexpr int kPartCats[] = {1, 2, 3, 4, 5, 6, 7, 8, 10, 11, 12, 13, 14, 15, 17, 18, 19, 20, 21, 22, 23, 24,
                             29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39};

uint16_t rd_u16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); }

uint32_t rd_u32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int32_t rd_s32(const uint8_t* p) { return static_cast<int32_t>(rd_u32(p)); }

template <typename T, size_t N>
bool read_elf_array(const IFileSource& game, uint32_t va, std::array<T, N>& dst, std::string& err) {
    return cardb::elf_read(game, va, reinterpret_cast<uint8_t*>(dst.data()), N * sizeof(T), err);
}

bool parse_rules(const std::vector<uint8_t>& blob, std::vector<DayRule>& out, std::string& err) {
    if (blob.size() < 4) {
        err = "day rule table too short";
        return false;
    }
    const uint32_t count = rd_u32(blob.data());
    if (4ull + 4ull * count > blob.size()) {
        err = "day rule offset table truncated";
        return false;
    }
    out.clear();
    out.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t off = rd_u32(blob.data() + 4u + 4u * i);
        if (static_cast<size_t>(off) + 12u > blob.size()) {
            err = "day rule header out of bounds";
            return false;
        }
        const uint32_t nc = rd_u32(blob.data() + off);
        const uint32_t na = rd_u32(blob.data() + off + 4u);
        const uint32_t formula = rd_u32(blob.data() + off + 8u);
        if (static_cast<size_t>(off) + 12u + 8ull * (nc + na) > blob.size()) {
            err = "day rule body out of bounds";
            return false;
        }
        DayRule rule;
        rule.formula = formula;
        rule.conds.reserve(nc);
        rule.actions.reserve(na);
        for (uint32_t k = 0; k < nc; ++k) {
            const uint8_t* p = blob.data() + off + 12u + 8u * k;
            rule.conds.emplace_back(rd_u32(p), rd_s32(p + 4u));
        }
        for (uint32_t k = 0; k < na; ++k) {
            const uint8_t* p = blob.data() + off + 12u + 8u * (nc + k);
            rule.actions.emplace_back(rd_u32(p), rd_s32(p + 4u));
        }
        out.push_back(std::move(rule));
    }
    return true;
}

uint8_t decode_part_b(const DayTables& t, uint32_t pid) {
    int cat = 0;
    for (int c : kPartCats) {
        if (pid >= t.part_groups[static_cast<size_t>(c)].base) cat = c;
    }
    if (pid >= 0x30Eu) cat = 0;
    if (cat == 0) return 0;
    const PartGroup& g = t.part_groups[static_cast<size_t>(cat)];
    const uint32_t off = static_cast<uint16_t>(pid - g.base);
    if (g.n2 == 1) return 0;
    const uint32_t denom = static_cast<uint32_t>(g.n4) * static_cast<uint32_t>(g.n3);
    return static_cast<uint8_t>((off / denom) % g.n2);
}

void build_drive_parts(DayTables& t) {
    for (auto& mask : t.drive_parts) mask.fill(0);
    auto mark = [&](uint32_t id) {
        const uint8_t b = decode_part_b(t, id);
        if (b < 4) t.drive_parts[b][id >> 5] |= 1u << (id & 31u);
    };
    for (uint32_t id = 0; id < 0x168u; ++id) mark(id);
    for (uint32_t id = 0x1CAu; id < 0x1FAu; ++id) mark(id);
}

}  // namespace

bool load_day_tables(const IFileSource& game, DayTables& out, std::string& err) {
    BuildToc toc;
    if (!toc.load(game, err)) return false;

    std::vector<uint8_t> unlock_blob;
    std::vector<uint8_t> home_blob;
    if (!toc.read_entry(game, kTocCarDb, out.car_db, err)) return false;
    if (!toc.read_entry(game, kTocCourse, out.courses, err)) return false;
    if (!toc.read_entry(game, kTocRival, out.rivals, err)) return false;
    if (!toc.read_entry(game, kTocMail, out.mails, err)) return false;
    if (!toc.read_entry(game, kTocSponsor, out.sponsors, err)) return false;
    if (!toc.read_entry(game, kTocFixedCar, out.fixed_cars, err)) return false;
    for (size_t i = 0; i < 3; ++i) {
        if (!toc.read_entry(game, kTocStoryArgs + i, out.story_args[i], err)) return false;
    }
    if (!toc.read_entry(game, kTocUnlock, unlock_blob, err)) return false;
    if (!toc.read_entry(game, kTocHomeRules, home_blob, err)) return false;

    if (!parse_rules(unlock_blob, out.unlock_rules, err)) return false;
    if (!parse_rules(home_blob, out.home_rules, err)) return false;

    if (!read_elf_array(game, 0x3C67D0u, out.unlock_formulas, err)) return false;
    if (!read_elf_array(game, 0x3C6820u, out.home_formulas, err)) return false;
    if (!read_elf_array(game, 0x3C6850u, out.unlock_defaults, err)) return false;
    if (!read_elf_array(game, 0x3C6880u, out.home_defaults, err)) return false;
    if (!read_elf_array(game, 0x3D7C90u, out.market_miles_norm, err)) return false;
    if (!read_elf_array(game, 0x3D7D40u, out.market_miles_kind2, err)) return false;
    if (!read_elf_array(game, 0x3D7DF4u, out.rank_thresholds, err)) return false;
    if (!read_elf_array(game, 0x3D7E80u, out.course_event_types, err)) return false;
    if (!read_elf_array(game, 0x3DDB90u, out.weather_divisors, err)) return false;
    if (!read_elf_array(game, 0x3DDD50u, out.story_part_cats, err)) return false;
    if (!read_elf_array(game, 0x3DDDD0u, out.wear_table, err)) return false;

    std::array<uint8_t, 40 * 6> raw_groups{};
    if (!cardb::elf_read(game, 0x3DEB00u, raw_groups.data(), raw_groups.size(), err)) return false;
    for (size_t i = 0; i < 40; ++i) {
        const uint8_t* p = raw_groups.data() + i * 6u;
        out.part_groups[i] = {rd_u16(p), p[2], p[3], p[4], p[5]};
    }

    build_drive_parts(out);
    return true;
}

}  // namespace game
