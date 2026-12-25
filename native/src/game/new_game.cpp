#include "game/new_game.h"
#include "game/day_advance.h"
#include "game/day_internal.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

namespace game {
namespace {

constexpr size_t kSysSize = 0x21E28;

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

// FUN_0032D930: an empty car record.
void reset_car_record(std::vector<uint8_t>& b, size_t off) {
    const day_impl::CarRec rec = day_impl::new_record();
    if (off + 0xD8 <= b.size()) std::memcpy(b.data() + off, rec.data(), 0xD8);
}

day_impl::List events(day_impl::Sys& s) { return day_impl::List(s, day_impl::kEvents, 0x80, 0x84, 0x88); }
uint8_t event_type(day_impl::Sys& s, int pos) { return s.u8(day_impl::kEvents + 0x8C + static_cast<size_t>(events(s).data(pos)) * 0x1C); }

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
    wr16(s, 0xE3C, 0);
    wr16(s, 0xE3E, -1);
    wr16(s, 0xE40, -1);
    wr16(s, 0xE42, -1);
    wr16(s, 0xE44, 0);

    wr32(s, 0x3878, 0x32);
    wr32(s, 0x387C, 0);

    // +0x3880 car record (FUN_0032D930) + 3-node list at +0x3958.
    reset_car_record(s, 0x3880);
    zero_range(s, 0x3958, 0x18);
    static constexpr int16_t kSmallList[] = {1, 0, 2, 1, -1, 2, 0, -1, -1, -1};   // 3 nodes, all free
    for (size_t i = 0; i < std::size(kSmallList); ++i) wr16(s, 0x3958 + 2 * i, kSmallList[i]);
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

    // +0x8EA8, +0xAE74: two mail boxes, lists of 0x7F nodes emptied.
    day_impl::Sys view(s);
    for (size_t box : {size_t{0x8EA8}, size_t{0xAE74}}) {
        zero_range(s, box, 0x1FCC);
        day_impl::List(view, box, 0x1FC, 0x200, 0x204).reset(0x7F);
        for (size_t o : {0x1FEu, 0x200u, 0x202u}) wr16(s, box + o, -1);
    }

    wr32(s, 0xCE40, 0);             // popups shown
    zero_range(s, 0xCE44, 0x18);    // +0xCE44..0xCE5B sponsors
    zero_range(s, 0xCE5C, 0x1E8);   // +0xCE5C..0xD043 (FUN_003531C0)
    zero_range(s, 0xD044, 0x71);    // +0xD044..0xD0B4

    event_queue_reset(save);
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
    common_clear(save);
    // Step 2: 11-byte name -> +0x0C; sys[0] = 1.
    for (size_t i = 0; i < 10; ++i) save.sys[0x0C + i] = static_cast<uint8_t>(name_cell_char(name[i]));
    save.sys[0x0C + 10] = 0;
    save.sys[0] = 1;
    // Step 3: unlock rules, used-car market, tuning cars, line-ups, wandering rivals.
    if (const DayTables* t = day_tables(game)) {
        apply_unlocks(save.sys, *t, pc_clock());
        refresh_market(save.sys, rng, *t);
        refresh_tuning_stock(save.sys, *t);
        make_lineups(save.sys, rng, *t);
        move_wandering_rivals(save.sys, rng, *t);
    }
    // Step 4: event queue reset, FUN_0032B030 placeholder, push type-9 event.
    event_queue_reset(save);
    init_starter_car_slot(save, rng);
    day_impl::Sys s(save.sys);
    day_impl::event_push(s, 9, 0, 0, 0, 0, 0, 0);   // no car yet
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
    day_impl::Sys s(save.sys);
    zero_range(save.sys, day_impl::kEvents, 0x8C + 0x1C * 32);
    day_impl::events_clear(s);
}

bool has_event(const saveio::SaveData& save, int32_t type) {
    auto& sys = const_cast<std::vector<uint8_t>&>(save.sys);   // the view is only read here
    if (sys.size() < kSysSize - 4) return false;
    day_impl::Sys s(sys);
    for (int i = 0; i < events(s).size(); ++i)
        if (event_type(s, i) == type) return true;
    return false;
}

bool remove_event(saveio::SaveData& save, int32_t type) {
    if (save.sys.size() < kSysSize - 4) return false;
    day_impl::Sys s(save.sys);
    bool removed = false;
    for (int i = events(s).size() - 1; i >= 0; --i) {
        if (event_type(s, i) != type) continue;
        events(s).remove(i);
        removed = true;
    }
    return removed;
}

std::vector<std::pair<int, int>> popup_events(const saveio::SaveData& save) {
    std::vector<std::pair<int, int>> out;
    if (save.sys.size() < kSysSize - 4) return out;
    auto& sys = const_cast<std::vector<uint8_t>&>(save.sys);
    day_impl::Sys s(sys);
    for (int i = 0; i < events(s).size(); ++i) {
        if (event_type(s, i) != 10) continue;
        const size_t o = day_impl::kEvents + 0x8C + static_cast<size_t>(events(s).data(i)) * 0x1C;
        out.emplace_back(s.s32(o + 8), s.s32(o + 16));
    }
    return out;
}

bool no_car_yet(const saveio::SaveData& save) { return has_event(save, 9); }

std::array<int, 3> notice_counts(const saveio::SaveData& save) {
    std::array<int, 3> n = {0, 0, 0};
    const std::vector<uint8_t>& s = save.sys;
    if (s.size() < kSysSize) return n;
    const auto s16 = [&](size_t at) { return static_cast<int>(static_cast<int16_t>(s[at] | (s[at + 1] << 8))); };
    const auto u32 = [&](size_t at) { return static_cast<uint32_t>(s[at] | (s[at + 1] << 8) | (s[at + 2] << 16)) | (static_cast<uint32_t>(s[at + 3]) << 24); };
    // Information: 16-byte entries from +0x5844, the word at +8 is the read flag.
    const uint32_t infos = std::min<uint32_t>(u32(0x6AB4), (0x6AB4 - 0x5844) / 16);
    for (uint32_t i = 0; i < infos; ++i) n[0] += u32(0x584C + i * 16) == 0 ? 1 : 0;
    // The two mail boxes: lists of 0x7F nodes {next, data}; byte 0 of a mail is its read flag.
    for (const size_t box : {size_t{0x8EA8}, size_t{0xAE74}}) {
        int node = s16(box + 0x200);
        const int count = std::min(s16(box + 0x204), 0x7F);
        for (int i = 0; i < count && node >= 0 && node < 0x7F; ++i) {
            const int data = s16(box + static_cast<size_t>(node) * 4 + 2);
            if (data >= 0 && data < 0x7F) n[1] += s[box + 0x208 + static_cast<size_t>(data) * 0x3C] == 0 ? 1 : 0;
            node = s16(box + static_cast<size_t>(node) * 4);
        }
    }
    // BBS: 20 boards of 8-byte posts (0 not written yet, 1 new, 2 read); board k > 0 counts when bit k - 1 of +0x49C4 is set.
    struct Board { uint16_t at, posts; };
    static const Board kBoards[20] = {{0x0000, 0x112}, {0x0890, 0x33}, {0x0A28, 0x37}, {0x0BE0, 0x3B}, {0x0DB8, 0x3A}, {0x0F88, 0x3E}, {0x1178, 0x3F},
                                      {0x1370, 0x46},  {0x15A0, 0x43}, {0x1978, 0x39}, {0x17B8, 0x38}, {0x1B40, 0x40}, {0x1D40, 0x1D}, {0x1E28, 0x1F},
                                      {0x1F20, 0x1D},  {0x2008, 0x1C}, {0x20E8, 0x11}, {0x2170, 0x1C}, {0x2310, 0x15}, {0x2250, 0x18}};
    const uint32_t open = u32(0x49C4);
    for (uint32_t k = 0; k < 20; ++k) {
        if (k > 0 && ((open >> (k - 1)) & 1u) == 0) continue;
        for (size_t i = 0; i < kBoards[k].posts; ++i) n[2] += s[0x6AE0u + kBoards[k].at + i * 8] == 1 ? 1 : 0;
    }
    return n;
}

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
