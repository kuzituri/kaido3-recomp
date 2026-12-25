#pragma once
// Day / night clock advance (FUN_00239940) and day HOME popup check (FUN_002370C0).
// See native/docs/scenes/day_advance.md and native/docs/scenes/day_night.md section 3.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "formats/save_data.h"
#include "game/day_tables.h"
#include "vfs/file_source.h"

namespace game {

struct DayClock {
    uint8_t sec = 0;
    uint8_t min = 0;
    uint8_t hour = 0;
    uint8_t day = 0;
    uint8_t month = 0;
    uint8_t year = 0;
};

struct DayPerf {
    float torque = 0.0f;
    uint32_t power = 0;
};

using PerfFn = std::function<DayPerf(const std::vector<uint8_t>& sys, size_t rec_off)>;

struct PopupRequest {
    int index = 0;
    int param = 0;
};

// Full FUN_00239940 advance on a raw sys payload (0x21E28 bytes).
void advance_day(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t,
                 const DayClock& clock = {}, const PerfFn& perf = {});

// The tables of the disc, read at the first call; nullptr when they cannot be read.
const DayTables* day_tables(const IFileSource& game);
DayClock pc_clock();

// The same with these tables and the clock of the PC.
void advance_day(saveio::SaveData& save, uint32_t& rng, const IFileSource& game);

// FUN_002370C0: evaluates TOC 3136 popup rules, sets bits in sys+0xCE40, appends type-10 events, returns popups added.
std::vector<PopupRequest> home_events(std::vector<uint8_t>& sys, const DayTables& t);

// Standalone steps used by NEW GAME (new_game.md 3.2 step 3).
void apply_unlocks(std::vector<uint8_t>& sys, const DayTables& t,
                   const DayClock& clock = {}, const PerfFn& perf = {});
void refresh_market(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t);
void refresh_tuning_stock(std::vector<uint8_t>& sys, const DayTables& t);
void make_lineups(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t);
void move_wandering_rivals(std::vector<uint8_t>& sys, uint32_t& rng, const DayTables& t);

}  // namespace game
