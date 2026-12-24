#pragma once
// What the parts and the settings of a save car record do to its car DB record: FUN_00360600 (engine block of the engine level),
// FUN_00173630 (parts) and FUN_00174ED0 (settings). The result is a DB record again, so the readers of the stock values work for every
// owned car. native/docs/scenes/car_select.md 5.
#include <cstdint>
#include <string>
#include <vector>

#include "vfs/file_source.h"

namespace game {

constexpr size_t kSaveCarBytes = 0xD8;   // one car record of the save

struct TunedCar {
    std::vector<uint8_t> rec;            // car DB record with the parts and settings applied
    float ride_f = 0.0f, ride_r = 0.0f;  // spec+0x6C8 / +0x6DC: the ride height, subtracted from the wheel positions (m)
};

// `db` = the stock record (cardb::kCarDbRecBytes bytes), `r` = the car record of the save (kSaveCarBytes), null = stock.
bool tune_car(const IFileSource& game, const uint8_t* db, const uint8_t* r, TunedCar& out, std::string& err);

// Torque and power curve of a car record with power-band shift `shift` x 100 rpm (instead of record byte 0x6B).
struct PowerCurve {
    int n = 0;
    float torque[32] = {};
    float ps[32] = {};
    float peak_torque = 0.0f;
    float peak_ps = 0.0f;
    float torque_rpm = 0.0f;
    float redline = 0.0f;
};
bool power_curve(const IFileSource& game, const uint8_t* db, const uint8_t* record, int shift, PowerCurve& out, std::string& err);

// Do the engine or the turbo parts of the record belong together (FUN_0035EAF0, FUN_0035E840)? 2 = all three, 1 = in part, 0 = no.
int parts_match(const uint8_t* r, bool turbo);

// The numbers of the stats block (FUN_00222AF0).
struct CarStats {
    int maker_msg = 0;
    int drive_icon = 0;     // picture of the drive badge
    bool turbo = false;
    bool known = false;     // false: the block shows dashes (rival cars)
    int weight_kg = 0, cc = 0, ps = 0, ps_rpm = 0;
    int torque_x10 = 0;     // kg m x 10
    int torque_rpm = 0;
};
// Drive picture (FF, FR, MR, RR, 4WD) of a car DB record; the same order on the stats block and on the race label (0x1F93F4).
int drive_icon(uint32_t car_id, const uint8_t* rec);
bool car_stats(const IFileSource& game, uint32_t car_id, const uint8_t* r, CarStats& out, std::string& err);

}  // namespace game
