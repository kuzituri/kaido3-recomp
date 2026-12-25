#include "game/new_game.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace game {
namespace {

constexpr size_t kSysSize = 0x21E28;

// Event queue at sys+0xD0B8 (day_night.md 3.2 d).
// Layout inferred from day_night.md 3.2 d and 4.6: 32 nodes of 0x1C bytes starting at +0x8C (sys+0xD144).
// Each node stores type (s32 at +0), param (s32 at +4), index (s32 at +8).
// Active/free heads at sys+0xD134/0xD13A/0xD13C/0xD13E (s16), counts at sys+0xD138/0xD140 (s32).
constexpr size_t kEqBase = 0xD0B8;
constexpr size_t kEqFreeHead = 0xD134;   // s16
constexpr size_t kEqFreeCount = 0xD138;  // s32
constexpr size_t kEqFreeTail = 0xD13A;   // s16
constexpr size_t kEqHead = 0xD13C;       // s16
constexpr size_t kEqTail = 0xD13E;       // s16
constexpr size_t kEqCount = 0xD140;      // s32
constexpr size_t kEqNodes = kEqBase + 0x8C;  // sys+0xD144
constexpr size_t kEqNodeSize = 0x1C;
constexpr int kEqCapacity = 32;

constexpr size_t kCarListStart = 0xD74;
constexpr size_t kCarListEnd = 0x3878;  // exclusive (+0xD74..0x3877)

void wr16(std::vector<uint8_t>& b, size_t off, int16_t v) {
    if (off + 2 > b.size()) return;
    const uint16_t u = static_cast<uint16_t>(v);
    b[off] = static_cast<uint8_t>(u & 0xFFu);
    b[off + 1] = static_cast<uint8_t>((u >> 8) & 0xFFu);
}

void wr32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    if (off + 4 > b.size()) return;
    b[off] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    b[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    b[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

int16_t rd16(const std::vector<uint8_t>& b, size_t off) {
    if (off + 2 > b.size()) return -1;
    return static_cast<int16_t>(b[off] | (b[off + 1] << 8));
}

uint32_t rd32(const std::vector<uint8_t>& b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
}

void zero_range(std::vector<uint8_t>& b, size_t off, size_t len) {
    if (off >= b.size()) return;
    const size_t n = std::min(len, b.size() - off);
    std::memset(b.data() + off, 0, n);
}

void fill_range(std::vector<uint8_t>& b, size_t off, size_t len, uint8_t val) {
    if (off >= b.size()) return;
    const size_t n = std::min(len, b.size() - off);
    std::memset(b.data() + off, val, n);
}

// FUN_0032D930: car record clear (0xD8 bytes). FUN_00186080 is OPEN so bytes are cleared to 0.
void reset_car_record(std::vector<uint8_t>& b, size_t off) {
    zero_range(b, off, 0xD8);  // OPEN: FUN_00186080 default car record fields
    if (off + 0xD8 <= b.size()) {
        b[off + 0xC4] = 0;
        zero_range(b, off + 0xC8, 0x10);
    }
}

// FUN_0023B970(sys): common clear (also run at boot by FUN_00313B90).
// Does not touch +0xD4C4, +0x210F0, +0x21D40 (options), +0x21E24.
void common_clear(saveio::SaveData& save) {
    auto& s = save.sys;
    wr32(s, 0x00, 0);
    wr32(s, 0x04, 0);
    wr32(s, 0x08, 0);
    zero_range(s, 0x0C, 11);              // +0x0C..0x16 name
    fill_range(s, 0x17, 4, 0x14);         // +0x17..0x1A nickname words
    zero_range(s, 0x1C, 0xC6C);           // +0x1C..0xC87 statistics (FUN_00352DC0)
    zero_range(s, 0xC88, 0x48);           // +0xC88..0xCCF
    s[0xCD0] = 0x14;
    s[0xCD1] = 0x14;
    wr32(s, 0xCD4, 0);
    wr32(s, 0xCD8, 0);                    // weather
    wr32(s, 0xCDC, 0);                    // dolls owned
    wr32(s, 0xCE0, 4);                    // equipped doll (4 = none)
    zero_range(s, 0xCE4, 0x2C);           // +0xCE4..0xD0F
    wr32(s, 0xD10, 1);                    // day
    wr32(s, 0xD14, 0);                    // 0 = day, 1 = night
    zero_range(s, 0xD18, 0x54);           // +0xD18..0xD6B
    wr32(s, 0xD6C, 0);                    // fans
    wr32(s, 0xD70, 2000);                 // CP / 1000

    // Car list (+0xD74..): 0x32 free nodes, empty owned list.
    zero_range(s, kCarListStart, kCarListEnd - kCarListStart);
    for (int i = 0; i < 0x32; ++i) {
        wr16(s, kCarListStart + 4 * static_cast<size_t>(i), static_cast<int16_t>(i + 1 < 0x32 ? i + 1 : -1));
        wr16(s, kCarListStart + 4 * static_cast<size_t>(i) + 2, static_cast<int16_t>(i));
    }
    wr16(s, 0xE38, -1);
    wr32(s, 0xE3C, 0);
    wr16(s, 0xE40, -1);
    wr16(s, 0xE42, -1);
    wr16(s, 0xE44, 0);

    wr32(s, 0x3878, 0x32);
    wr32(s, 0x387C, 0);

    // +0x3880 car record (FUN_0032D930) + 3-node list at +0x3958.
    reset_car_record(s, 0x3880);
    zero_range(s, 0x3958, 0x10);  // OPEN: 3-node list at +0x3958
    wr16(s, 0x395A, 0);

    zero_range(s, 0x3BBC, 0x6C);  // +0x3BBC..0x3C27

    // +0x3C28 (FUN_00325020): s16 list links.
    static constexpr int16_t kMarketLinks[] = {1, 0, 2, 1, 3, 2, 4, 3, 5, 4, 6, 5, -1, 6, 0, -1, -1, -1, 0};
    for (size_t i = 0; i < sizeof(kMarketLinks) / sizeof(kMarketLinks[0]); ++i) {
        wr16(s, 0x3C28 + 2 * i, kMarketLinks[i]);
    }
    zero_range(s, 0x4254, 0x1C);  // +0x4254..0x426F market timers
    zero_range(s, 0x4270, 0x1A);  // +0x4270..0x4289 list reset

    zero_range(s, 0x45EC, 0x64);  // +0x45EC..0x464F owned parts

    // +0x4650 (FUN_0035C550): bytes +0..0x30D and words +0x310..0x373 = 0.
    zero_range(s, 0x4650, 0x30E);
    zero_range(s, 0x4650 + 0x310, 0x64);

    wr32(s, 0x49C4, 0);
    wr32(s, 0x49C8, 0);
    zero_range(s, 0x49CC, 0x165 * 6);  // course records
    wr32(s, 0x5254, 0);

    // +0x5258..0x52CF: 30 words = -1 (FUN_0032DBC0).
    for (size_t i = 0; i < 30; ++i) wr32(s, 0x5258 + 4 * i, 0xFFFFFFFFu);

    // +0x52D0..0x566B: 33 lineups of 7 words = -1 (FUN_0032DB30).
    for (size_t i = 0; i < 33 * 7; ++i) wr32(s, 0x52D0 + 4 * i, 0xFFFFFFFFu);

    // +0x566C story rival (FUN_0032BAF0).
    zero_range(s, 0x566C, 3);
    s[0x566C + 3] = 0x15;
    zero_range(s, 0x566C + 4, 4);
    fill_range(s, 0x566C + 8, 3, 0xFF);
    s[0x566C + 0xB] = 0;
    wr16(s, 0x566C + 0xC, 1);
    wr16(s, 0x566C + 0xE, 0x1BF);
    wr32(s, 0x566C + 0x10, 0xFFFFFu);
    wr32(s, 0x566C + 0x14, 0);
    reset_car_record(s, 0x566C + 0x18);

    // +0x575C (FUN_0032B570).
    reset_car_record(s, 0x575C);
    zero_range(s, 0x575C + 0xD8, 3);
    s[0x575C + 0xDB] = 4;
    zero_range(s, 0x575C + 0xDC, 0x0C);

    zero_range(s, 0x6AB4, 0x2C);    // +0x6AB4..0x6ADF
    zero_range(s, 0x6AE0, 0x23B8);  // +0x6AE0..0x8E97 (FUN_00340820)
    zero_range(s, 0x8E98, 0x10);    // +0x8E98..0x8EA7

    // +0x8EA8, +0xAE74: two mail boxes, stride 0x1FCC, 0x77-node lists emptied.
    zero_range(s, 0x8EA8, 0x1FCC);  // OPEN: exact mail box free-list links
    zero_range(s, 0xAE74, 0x1FCC);  // OPEN: exact mail box free-list links

    wr32(s, 0xCE40, 0);             // popups shown
    zero_range(s, 0xCE44, 0x18);    // +0xCE44..0xCE5B sponsors
    zero_range(s, 0xCE5C, 0x1E8);   // +0xCE5C..0xD043 (FUN_003531C0)
    zero_range(s, 0xD044, 0x71);    // +0xD044..0xD0B4

    event_queue_reset(save);
}

// Step 3 placeholders (new_game.md 3.2): to be filled in later.
void init_unlock_rules(saveio::SaveData& save) {
    (void)save;  // TODO: FUN_002374D0 (unlock rules, all bits)
}

void init_used_car_market(saveio::SaveData& save, uint32_t& rng) {
    (void)save;
    (void)rng;   // TODO: FUN_00237C70 (used-car market)
}

void init_market_table(saveio::SaveData& save) {
    (void)save;  // TODO: FUN_002378F0
}

void init_course_lineups(saveio::SaveData& save, uint32_t& rng) {
    (void)save;
    (void)rng;   // TODO: FUN_0022E6B0 (11 courses x 3 slots)
}

void init_wandering_rivals(saveio::SaveData& save, uint32_t& rng) {
    (void)save;
    (void)rng;   // TODO: FUN_0022E9C0 (day_night.md 3.1)
}

// Step 4 placeholder: FUN_0032B030(sys+0x575C, sys+0x45EC).
void init_starter_car_slot(saveio::SaveData& save, uint32_t& rng) {
    (void)save;
    (void)rng;   // TODO: FUN_0032B030 (table 0x3DDD60[rand%14])
}

// New game starting money formula from the first three keyboard cells (new_game.md 3.3).
int32_t starting_money_k(const NameCells& name) {
    const int r0 = name[0].row, c0 = name[0].col;
    const int r1 = name[1].row, c1 = name[1].col;
    const int r2 = name[2].row, c2 = name[2].col;
    const int part_a = (((13 * r0 + c0) & 1) + 1) * 1000;
    const int b = (r1 == 4 && c1 > 10) ? ((c1 + 52) % 3 + 8) : ((13 * r1 + c1) % 3 + 7);
    const int part_b = b * 100;
    const int part_c = ((13 * r2 + c2) % 10) * 10;
    return std::min<int32_t>(part_a + part_b + part_c, 999999999);
}

// FUN_0023A5D0(sys, name).
void new_game_core(saveio::SaveData& save, const NameCells& name, uint32_t& rng, const IFileSource& game) {
    (void)game;
    common_clear(save);
    // Step 2: 11-byte name -> +0x0C; sys[0] = 1.
    for (size_t i = 0; i < 10; ++i) save.sys[0x0C + i] = static_cast<uint8_t>(name_cell_char(name[i]));
    save.sys[0x0C + 10] = 0;
    save.sys[0] = 1;
    // Step 3: unlock rules, market, lineups, wandering rivals (placeholders).
    init_unlock_rules(save);
    init_used_car_market(save, rng);
    init_market_table(save);
    init_course_lineups(save, rng);
    init_wandering_rivals(save, rng);
    // Step 4: event queue reset, FUN_0032B030 placeholder, push type-9 event.
    event_queue_reset(save);
    init_starter_car_slot(save, rng);
    event_push(save, 9);
}

}  // namespace

char name_cell_char(const NameCell& cell) {
    if (cell.row == 0 && cell.col >= 0 && cell.col < 13) return static_cast<char>('A' + cell.col);
    if (cell.row == 1 && cell.col >= 0 && cell.col < 13) return static_cast<char>('N' + cell.col);
    if (cell.row == 2 && cell.col >= 0 && cell.col < 13) return static_cast<char>('a' + cell.col);
    if (cell.row == 3 && cell.col >= 0 && cell.col < 13) return static_cast<char>('n' + cell.col);
    if (cell.row == 4) {
        if (cell.col >= 0 && cell.col <= 9) return static_cast<char>('0' + cell.col);
        if (cell.col == 10) return '-';
        if (cell.col == 11) return '_';
    }
    return '\0';
}

void event_queue_reset(saveio::SaveData& save) {
    auto& s = save.sys;
    if (s.size() < kEqNodes + kEqNodeSize * kEqCapacity) return;
    zero_range(s, kEqBase, 0x8C + kEqNodeSize * kEqCapacity);
    for (int i = 0; i < kEqCapacity; ++i) {
        // Link entries at sys+0xD0B8 + 4*i: +0 prev, +2 next (day_night.md 3.2 d).
        wr16(s, kEqBase + 4 * static_cast<size_t>(i), static_cast<int16_t>(i - 1));
        wr16(s, kEqBase + 4 * static_cast<size_t>(i) + 2, static_cast<int16_t>(i + 1 < kEqCapacity ? i + 1 : -1));
    }
    wr16(s, kEqFreeHead, -1);
    wr32(s, kEqFreeCount, 0);
    wr16(s, kEqFreeTail, -1);
    wr16(s, kEqHead, -1);
    wr16(s, kEqTail, -1);
    wr32(s, kEqCount, 0);
}

bool event_push(saveio::SaveData& save, int32_t type, int32_t index, int32_t param) {
    auto& s = save.sys;
    if (s.size() < kEqNodes + kEqNodeSize * kEqCapacity) return false;
    const int32_t count = static_cast<int32_t>(rd32(s, kEqCount));
    if (count >= kEqCapacity) return false;
    // Find first free node index (simple linear scan over nodes with type == 0).
    int slot = -1;
    for (int i = 0; i < kEqCapacity; ++i) {
        if (rd32(s, kEqNodes + static_cast<size_t>(i) * kEqNodeSize) == 0) {
            slot = i;
            break;
        }
    }
    if (slot < 0) return false;
    const size_t node = kEqNodes + static_cast<size_t>(slot) * kEqNodeSize;
    zero_range(s, node, kEqNodeSize);
    wr32(s, node + 0, static_cast<uint32_t>(type));
    wr32(s, node + 4, static_cast<uint32_t>(param));
    wr32(s, node + 8, static_cast<uint32_t>(index));
    const int16_t tail = rd16(s, kEqTail);
    wr16(s, kEqBase + 4 * static_cast<size_t>(slot), tail);
    wr16(s, kEqBase + 4 * static_cast<size_t>(slot) + 2, -1);
    if (tail >= 0) wr16(s, kEqBase + 4 * static_cast<size_t>(tail) + 2, static_cast<int16_t>(slot));
    else wr16(s, kEqHead, static_cast<int16_t>(slot));
    wr16(s, kEqTail, static_cast<int16_t>(slot));
    wr32(s, kEqCount, static_cast<uint32_t>(count + 1));
    return true;
}

bool has_event(const saveio::SaveData& save, int32_t type) {
    const auto& s = save.sys;
    if (s.size() < kEqNodes + kEqNodeSize * kEqCapacity) return false;
    int16_t node = rd16(s, kEqHead);
    for (int steps = 0; node >= 0 && node < kEqCapacity && steps < kEqCapacity; ++steps) {
        if (static_cast<int32_t>(rd32(s, kEqNodes + static_cast<size_t>(node) * kEqNodeSize)) == type) return true;
        node = rd16(s, kEqBase + 4 * static_cast<size_t>(node) + 2);
    }
    return false;
}

bool no_car_yet(const saveio::SaveData& save) { return has_event(save, 9); }

void start_new_game(saveio::SaveData& save, const NameCells& name, bool advance, uint32_t& rng, const IFileSource& game) {
    if (save.sys.size() < kSysSize) save.sys.resize(kSysSize, 0);
    ++save.generation;
    if (!advance) {
        new_game_core(save, name, rng, game);
        save.set_s32(0xD70, starting_money_k(name));
        return;
    }
    // FUN_0023A3D0: ADVANCE NEW GAME keeps car list and records (+0xD74..0x3877).
    std::vector<uint8_t> kept_cars(save.sys.begin() + static_cast<std::ptrdiff_t>(kCarListStart),
                                   save.sys.begin() + static_cast<std::ptrdiff_t>(kCarListEnd));
    new_game_core(save, name, rng, game);
    wr32(save.sys, 0x04, 1);
    wr32(save.sys, 0xD70, 200000);
    std::memcpy(save.sys.data() + kCarListStart, kept_cars.data(), kept_cars.size());
    wr32(save.sys, 0xCDC, rd32(save.sys, 0xCDC) | 0xFu);
    wr32(save.sys, 0xCE40, rd32(save.sys, 0xCE40) | 0x3Fu | (1u << 17));
}

}  // namespace game
