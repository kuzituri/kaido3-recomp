#pragma once
// RECORD TOUR: save block, stages, rivals, placing and points (record_tour.md sections 4-7).
#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/part_list.h"
#include "vfs/file_source.h"

namespace game {

constexpr int kTourAt = 0x210F0;
constexpr int kTourStages = 11;
constexpr int kTourTeams = 12;
constexpr int kTourPlayer = 11;
constexpr int kTourCarSize = 0xC3;

using Rng = std::minstd_rand;

struct TourTables {
    std::array<std::array<int32_t, 3>, 4> weather_chances{};                  // ELF 0x3DCD90: {A, B, C} per group
    std::array<std::array<int32_t, 2>, 4> mask_ranges{};                      // ELF 0x3DCE20: {lo, hi} per group
    std::array<uint32_t, 11> team_weights{};                                  // ELF 0x3DCE80: 11 rival team weights
    std::array<std::array<int32_t, 4>, 4> rival_ranges{};                     // ELF 0x3DCEB0: {lo1, hi1, lo2, hi2} per group
    std::array<std::array<std::array<uint32_t, 10>, 4>, 11> targets{};        // BUILD.TOC 3139: 11 x 4 x 10 (1/60 s)

    bool load(const IFileSource& game, std::string& err);
    int64_t target_ms(int stage, int weather, int word) const;
};

struct TourEntry {
    int id = 0;
    int64_t ms = 0;
};

struct TourStage {
    std::vector<TourEntry> order;
    std::array<int64_t, 10> reference{};
    int reference_count = 0;
    std::vector<int64_t> sections;
    int64_t loss_ms = 0;
    int hits = 0;
    int place = 0;
    bool retired = false;
    int weather = 0;
    uint32_t mask = 0;
};

struct TourTotal {
    int id = 0;
    int points = 0;
};

// Course number of stage 0..10 (FUN_0022A0C0) and weather kind 0..5 (FUN_0022A200).
int tour_course(int stage);
int tour_kind(int course, int weather);

// In-memory access to the tour block at sys+0x210F0.
bool tour_open(const saveio::SaveData& save);
int tour_stage(const saveio::SaveData& save);
int tour_group(const saveio::SaveData& save);
void get_tour_car(const saveio::SaveData& save, uint8_t* out);
void set_tour_car(saveio::SaveData& save, const uint8_t* car);

TourStage read_tour_stage(const saveio::SaveData& save, int stage);
void write_tour_stage(saveio::SaveData& save, int stage, const TourStage& st);

// Start a new tour (FUN_00316BF0) and generate stage 0.
void new_tour(saveio::SaveData& save, const TourTables& tables, int group, const uint8_t* car_record, Rng& rng);
// Weather and random mask of a stage (FUN_00317AD0, FUN_003180A0).
void generate_stage(TourStage& st, const TourTables& tables, int group, Rng& rng);
// Rival reference sections and team times for GO RACE (FUN_003175B0).
void generate_rivals(TourStage& st, const TourTables& tables, int stage, int group, Rng& rng);
// Insert the player result into a stage (FUN_003172E0).
void finish_stage(TourStage& st, const TourTables& tables, int stage, bool finished,
                  const std::vector<int64_t>& sections, int64_t loss_ms, int hits);
// Write the stage, advance the stage index, and generate the next stage when there is one (FUN_003169A0).
void commit_stage(saveio::SaveData& save, const TourTables& tables, const TourStage& st, Rng& rng);

int tour_points(int place);
// The parts of a car of the group (0 to 3) when it is chosen. FUN_002D2E70.
void fit_tour_car(const PartList& parts, uint8_t* record, int group, const std::vector<uint8_t>& car_db);
// The tyres for the course and the weather kind, just before the race. FUN_002D2CF0.
void fit_tour_tyres(const PartList& parts, uint8_t* record, int course, int kind);
std::vector<TourTotal> tour_totals(const saveio::SaveData& save, int stages, const TourStage* extra);
int64_t tour_time(const TourStage& st, bool with_loss);
void clear_tour(saveio::SaveData& save);

}  // namespace game
