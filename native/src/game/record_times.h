#pragma once
// RECORD CHALLENGE, TIME ATTACK: the RP of a race and the list of the best runs (record_challenge.md 9).
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "formats/toc.h"
#include "game/part_list.h"

namespace game {

struct RecordRun {
    int course = 0, dir = 0, category = 0;   // course: as in the lists of the menus (10 = LONG COURSE, 11 to 18 = circuits)
    int car = 0, weather = 0, night = 0, hits = 0;
    int64_t loss_ms = 0;
    std::vector<int64_t> sections;   // CA ATTACK: the points
    int kind = 0;                    // 1 = CA ATTACK
    int64_t time_ms = 0;             // CA ATTACK: the time of the goal
    int best_cap = 0, cap_records = 0;   // CA ATTACK: the best cap ever, how often it was beaten in this race
};

struct RecordTarget {
    uint32_t row[6] = {};  // as on the disc
    int points = 0;        // RP for a run below the target
    int64_t ms = 0;        // 0 = none
    int ca = 0;            // CA ATTACK: points
};

// Place in the list, 0 = the best; 10 = none.
int record_rank(const saveio::SaveData& save, const RecordRun& run);
// RP of a finished race. FUN_001B2C00.
int record_points(const saveio::SaveData& save, const RecordRun& run, const RecordTarget& target);
// Puts the run into the list and adds the RP, in memory only. Returns the place. FUN_00316470, FUN_00314D90.
int record_store(saveio::SaveData& save, const RecordRun& run, int points);
// The 20 characters of a finished run. FUN_001B0010, FUN_00386920.
std::string record_password(const RecordRun& run);
// CA ATTACK: the points of the sections of the best run (empty = none), and the best cap ever.
std::vector<int64_t> record_best_points(const saveio::SaveData& save, int course, int dir, int category);
int record_best_cap(const saveio::SaveData& save);
// RECORD POINT EXCHANGE: a course (index of the list) is paid and can be raced.
void buy_course(saveio::SaveData& save, int course, int price);

// The tyres of the course and the weather, the brake pads and two settings that the game gives a NORMAL CAR (and, but for the pads, every
// car of maker 0x11) just before the race. course: index of the list; weather: as course_weather(); maker, drive: car database +0x2F5, +0x2F6.
// FUN_003196A0.
void fit_record_car(const PartList& parts, uint8_t* record, int course, int weather, bool normal, int maker, int drive);

// Target of a course from the disc.
RecordTarget record_target(const IFileSource& game, int course, int dir);

}  // namespace game
