#pragma once
// Replay files of the memory card, BISLPM-66022-RCQ.00 to .19 and RTA, RCA (native/docs/scenes/replay.md, "File"). A file made here can be read by
// the game itself: header, preview (the race and its cars), the recorded controls as runs, the choice of the roadside cameras.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "vfs/file_source.h"

namespace replayio {

constexpr int kSlots = 20;
// RCQ, RTA, RCA: the last two of RECORD CHALLENGE. Ghosts: T or C, then a letter each for course, direction and weather, so every
// such race has a list of its own; the file is that of a replay.
enum class Set { kConquest, kTimeAttack, kCaAttack, kGhostTa, kGhostCa, kTour };
constexpr size_t kPreview = 0xFB0, kPayload = 0x117E0, kFile = 16 + kPayload;

// The controls of one frame as the file keeps them.
struct Step {
    uint8_t throttle = 0, brake = 0, handbrake = 0;
    uint8_t steer = 0x80;    // 0 = left, 0x80 = straight on
    uint8_t type = 0;        // 0 pad, 1 steering controller, 2 driven by the computer (after the end)
    uint16_t buttons = 0;
};
constexpr uint16_t kShiftUp = 0x1, kShiftDown = 0x2, kView = 0x40, kLookBack = 0x80, kPassing = 0x100, kReverse = 0x200, kShiftHeld = 0x2000,
                   kLight = 0x4000;

struct Car {
    std::vector<uint8_t> record;   // car record of the save or of the rival
    bool rival = false, automatic = true;
    int32_t sp = 12000;   // at the end
};

struct Race {
    int course = 0, dir = 0, weather = 0, night = 0, start_entry = 0, goal_entry = 0;
    uint32_t ca_open = 0;
    std::vector<Car> cars;
    uint32_t kind = 0;          // of the race: 0 SP, 1 CA, 2 TA, ..
    bool practice = false;
    uint8_t race_type = 2;      // byte 0xEE4: 2 battle, 4 practice
    bool record = false;        // RECORD CHALLENGE, TIME ATTACK: 0xEE4 = 0 and the fields below
    bool tour = false;          // with `record`: RECORD TOUR, 0xED1 = 3
    int category = 0, hits = 0, points = 0;
    int64_t loss_ms = 0;
    std::vector<int64_t> sections;
    uint32_t targets[6] = {};   // the row of the course in BUILD.TOC 3138
    int gym_level = 0;          // 0xF40
    int rival_id = 0;
    uint32_t ability = 0, mark = 0;
    float speed_factor = 0.0f;
    int64_t limit_ms = 0;       // CA and TA battles: the time and the points to reach
    int32_t target_points = 0;
    bool finished = true, won = true;
    int64_t time_ms = 0;
    uint32_t end_step = 0;      // frames of the record up to the end of the race
    float mean_kmh = 0.0f, max_kmh = 0.0f, distance_km = 0.0f, gap_m = 0.0f, power_diff = 0.0f;
    uint32_t samples = 0;       // of the mean speed, one per second
    int32_t days = 0, cp_k = 0;
    uint8_t nick[2] = {0, 0};
    uint8_t date[6] = {};       // second, minute, hour, day, month, year - 2000
    uint32_t cameras[5] = {};   // ReplayPick
    std::vector<Step> steps;
};

// What the list of the save page shows of a file.
struct Preview {
    int car_id = 0, maker = 0, drive_class = 0;
    bool turbo = false;
    int course = 0, dir = 0, weather = 0, night = 0;
    int kind = 0, race_type = 0, rival_id = 0;
    int gym_level = 0;          // of GYMKHANA (course 8)
    int32_t days = 0;
    int year = 0, month = 0, day = 0;
    int64_t time_ms = 0;
    bool practice() const { return race_type == 4; }
    int mode = 0;               // 0xED1: 1 CONQUEST, 2 RECORD CHALLENGE, 3 RECORD TOUR
    bool record() const { return race_type == 0; }   // without a rival and a day: the last two
    bool tour() const { return record() && mode == 3; }
};

struct Slot {
    enum class State { kFree, kValid, kBroken };
    State state = State::kFree;
    Preview preview;
};

// Exact inverse of the steering byte in game::drive_input (0 = left, 0x80 = straight on, +1 = full left).
uint8_t steer_byte(float steer);
float steer_value(uint8_t byte);

// The whole file with its header.
bool build(const IFileSource& game, const Race& race, std::vector<uint8_t>& out, std::string& err);

// Inverse of build(); false when parse() fails or the data make no sense.
bool read(const std::vector<uint8_t>& file, Race& out);

// Reads the replay of place `slot` under `root` (as list() does) and calls read().
bool load(const std::string& root, Set set, int slot, Race& out, std::string& err, const Preview& race = {});   // race: for the ghosts

// The preview of a whole file; false when the file is damaged.
bool parse(const std::vector<uint8_t>& file, Preview& out);

std::array<Slot, kSlots> list(const std::string& root, Set set = Set::kConquest, const Preview& race = {});   // race: for the ghosts

// The set a race is saved in: RECORD CHALLENGE has its own.
Set set_of(const Preview& race, bool ghost = false);

// Writes `file` as number `slot` of its set (set_of) under `root` (saveio::save_root). An existing replay is copied to the backup folder first.
bool write(const std::string& root, const IFileSource& game, int slot, const std::vector<uint8_t>& file, std::string& backup, std::string& err,
           bool ghost = false);

}  // namespace replayio
