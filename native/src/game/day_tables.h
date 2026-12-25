#pragma once
// Runtime-loaded disc and executable tables for day/night advance (FUN_00239940) and home events (FUN_002370C0).
// See native/docs/scenes/day_advance.md.
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "vfs/file_source.h"

namespace game {

struct DayRule {
    uint32_t formula = 0;
    std::vector<std::pair<uint32_t, int32_t>> conds;
    std::vector<std::pair<uint32_t, int32_t>> actions;
};

struct PartGroup {
    uint16_t base = 0;
    uint8_t n1 = 0;
    uint8_t n2 = 0;
    uint8_t n3 = 0;
    uint8_t n4 = 0;
};

struct DayTables {
    // Disc tables (decompressed BUILD.TOC entries)
    std::vector<uint8_t> car_db;                      // TOC 2870: 0x1C00 per car id
    std::vector<uint8_t> courses;                     // TOC 3101: 0x211 records of 0x184
    std::vector<uint8_t> rivals;                      // TOC 3102: 0x58 each
    std::vector<uint8_t> mails;                       // TOC 3125: 12 each
    std::vector<uint8_t> sponsors;                    // TOC 3126: 0x28 each
    std::vector<uint8_t> fixed_cars;                  // TOC 3127: {u16 car, u16 days}
    std::array<std::vector<uint8_t>, 3> story_args;   // TOC 3128..3130: 3 bytes per line
    std::vector<DayRule> unlock_rules;                // TOC 3135
    std::vector<DayRule> home_rules;                  // TOC 3136 (first 0x8A used)

    // Executable tables (SLPM_660.22 virtual addresses)
    std::array<uint32_t, 20> unlock_formulas{};       // 0x3C67D0
    std::array<uint32_t, 10> home_formulas{};         // 0x3C6820
    std::array<int32_t, 10> unlock_defaults{};        // 0x3C6850
    std::array<int32_t, 10> home_defaults{};          // 0x3C6880
    std::array<int32_t, 42> market_miles_norm{};      // 0x3D7C90: {s32 base, s32 range} x 21
    std::array<int32_t, 42> market_miles_kind2{};     // 0x3D7D40: {s32 base, s32 range} x 21
    std::array<int32_t, 20> rank_thresholds{};        // 0x3D7DF4
    std::array<uint32_t, 6> course_event_types{};     // 0x3D7E80: {u32 mask, u32 value} x 3
    std::array<uint8_t, 36> weather_divisors{};       // 0x3DDB90: u8[3] x 12
    std::array<uint8_t, 16> story_part_cats{};        // 0x3DDD50: u8 x 16
    std::array<float, 256> wear_table{};              // 0x3DDDD0: f32 indexed by u8 byte
    std::array<PartGroup, 40> part_groups{};          // 0x3DEB00: {u16 base, u8 n1..n4} x 40

    // Derived bitsets over part ids (0..0x30D, 100 bytes = 25 u32 words)
    std::array<std::array<uint32_t, 25>, 4> drive_parts{};

    const uint8_t* car(uint32_t car_id) const { return car_db.data() + static_cast<size_t>(car_id) * 0x1C00u; }
    const uint8_t* course(size_t i) const { return courses.data() + i * 0x184u; }
    size_t rival_index(int kind, size_t i) const {
        static constexpr size_t kBase[3] = {0u, 0x21u, 0x3Fu};
        return kBase[kind] + i;
    }
    const uint8_t* rival(int kind, size_t i) const { return rivals.data() + rival_index(kind, i) * 0x58u; }
    const uint8_t* mail_header(size_t msg) const { return mails.data() + msg * 12u; }
    const uint8_t* sponsor(size_t i) const { return sponsors.data() + i * 0x28u; }
};

// Loads all disc and executable tables once into out. Returns false and sets err on failure.
bool load_day_tables(const IFileSource& game, DayTables& out, std::string& err);

}  // namespace game
