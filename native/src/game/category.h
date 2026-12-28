#pragma once
// CATEGORY RACE event table (BUILD.TOC 3102), open/entry checks, ranking and awards.
// Spec: native/docs/scenes/category_race.md.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "scenes/battle_reward.h"
#include "vfs/file_source.h"

namespace game {

struct CategoryCond {
    uint8_t type = 0;
    uint8_t value = 0;
};

// One 0x58-byte record from TOC 3102 (category_race.md 2).
struct CategoryEvent {
    uint32_t ignore_calendar = 0;           // +0x00: 1 = ignore calendar
    uint32_t calendar_mask = 0;             // +0x04: weekday 0..6, week 7..10, month 11..22, weather 23..26
    uint32_t req_clv = 0;                   // +0x08: required C-Lv
    uint32_t cond_and = 0;                  // +0x0C: 1 = AND, 0 = OR
    std::array<CategoryCond, 2> cond{};     // +0x10..0x13
    uint8_t course = 0;                     // +0x14: 0..10
    uint16_t start_pt = 0;                  // +0x18: 0..9
    uint16_t goal_pt = 0;                   // +0x1A: 0..9
    uint16_t rival_offset = 0xFFFF;         // +0x1C: MASTER FL/LF rival id - 0x1B5
    uint16_t kind = 0;                      // +0x1E: 1 CA, 2 TA, 3 FL, 4 LF, 5 TAC
    uint32_t ca_limit_frames = 0;           // +0x20: CA time limit at 60 Hz
    std::array<uint32_t, 5> targets{};      // +0x24..+0x34: 1ST..5TH CA points or TA/TAC frames
    std::array<uint32_t, 5> prizes{};       // +0x38..+0x48: CP prizes (units of 1,000)
    uint32_t c_exp = 0;                     // +0x4C: class points
    int16_t item_id = -1;                   // +0x50
    int16_t item_type = 0;                  // +0x52: 0 none, 1 PRIZE, 2 PARTS, 3 car
    uint8_t table = 0;                      // +0x54: 0 NORMAL, 1 ADVANCE, 2 MASTER
};

// Optional precomputed car stats for entry conditions 5 (weight), 9 (power) and 10 (torque).
struct CategoryCarMetrics {
    int weight_kg = 0;
    int ps = 0;
    int torque_kgm = 0;
    bool valid = false;
};

struct CategoryCheck {
    bool ok = true;
    int state = 0;          // 7 entry cond, 8 garage full, 9 C-Lv too low (category_race.md 3.3)
    uint32_t msg_id = 0;
    uint32_t param = 0;     // required C-Lv for state 9
};

struct CategoryAward {
    int32_t cp_prize = 0;
    int32_t sponsor_bonus = 0;
    int32_t total_cp = 0;
    int32_t c_exp_added = 0;
    bool first_clear = false;
    bool level_up = false;
    int new_level = 0;
};

class CategoryTable {
public:
    static constexpr uint32_t kToc = 3102;
    static constexpr int kTotal = 73;
    static constexpr size_t kRecordBytes = 0x58;
    static constexpr int kTableCount = 3;

    static constexpr int table_base(int table) {
        return table == 0 ? 0 : table == 1 ? 33 : table == 2 ? 63 : -1;
    }
    static constexpr int table_size(int table) {
        return table == 0 ? 33 : table == 1 ? 30 : table == 2 ? 10 : 0;
    }
    // Screen type (0 NORMAL, 1 GYMKHANA, 2 ADVANCE, 3 MASTER) -> table index 0..2, or -1.
    static constexpr int screen_type_to_table(int screen_type) {
        return screen_type == 0 ? 0 : screen_type == 2 ? 1 : screen_type == 3 ? 2 : -1;
    }

    static uint32_t name_msg(int table, int index);
    static uint32_t desc_msg(int table, int index, uint16_t kind);

    bool load(const IFileSource& game, std::string& err);
    bool loaded() const { return loaded_; }

    const CategoryEvent& event(int table, int index) const;
    const CategoryEvent& raw_event(int flat_index) const { return events_[static_cast<size_t>(flat_index)]; }

    // FUN_002318D0: open today check.
    bool event_open(const saveio::SaveData& save, int table, int index) const;
    // FUN_00230830: open event indices in `table` for `course`, in table order.
    std::vector<int> course_events(const saveio::SaveData& save, int course, int table) const;
    // Type-list enabled mask (category_race.md 1): bit 1 GYMKHANA always set, bits 0/2/3 from open events.
    uint32_t type_mask(const saveio::SaveData& save, int course) const;
    // Cleared bit check (sys+0xD04C / D054 / D058).
    static bool cleared(const saveio::SaveData& save, int table, int index);

    // C-Lv from C-EXP points using ELF table 0x3D7DF4 (max 20).
    int class_level(int32_t points) const;
    int32_t next_threshold(int32_t points) const;

    // Ordered OK checks of category_race.md 3.3.
    CategoryCheck check(const saveio::SaveData& save, const CategoryEvent& rec,
                        const uint8_t* car_rec, const std::vector<uint8_t>& car_db,
                        const CategoryCarMetrics* metrics = nullptr) const;

private:
    bool loaded_ = false;
    std::vector<CategoryEvent> events_;
    std::array<int32_t, 20> thresholds_{};  // ELF 0x3D7DF4
};

// FUN_002311F0: entry condition check (category_race.md 4).
bool category_entry_ok(const saveio::SaveData& save, const CategoryEvent& rec,
                       const uint8_t* car_rec, const std::vector<uint8_t>& car_db,
                       const CategoryCarMetrics* metrics = nullptr);

// FUN_0022C2F0: 0 = 1ST .. 4 = 5TH, 5 = OUT OF RANK, 6 = RETIRE.
int category_rank(const CategoryEvent& rec, bool won, bool retired, int32_t points, int64_t time_frames);

// FUN_00230940: applies stats, C-EXP, fans, CP, cleared bit, item grant and level-up event.
// sponsor_bonus is passed as 0 until FUN_0031F910 is ported.
CategoryAward category_apply_award(saveio::SaveData& save, const CategoryTable& table,
                                   int cat_table, int index, int rnk, int32_t sponsor_bonus,
                                   const DealerData& prices, std::vector<garage::WonItem>& won);

}  // namespace game
