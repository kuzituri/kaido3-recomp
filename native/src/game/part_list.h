#pragma once
// The tuning parts as the game numbers them (0..0x30D): category and four digits, from the table at 0x3DEB00 of the ELF.
// car_select.md 8.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace game {

struct Part {
    int id = 0, cat = 0;
    int a = 0, type = 0, maker = 0, level = 0;   // digits; `type` is the engine type or the tyre type, `level` the wheel id for wheels
};

class PartList {
public:
    static constexpr int kParts = 0x30E;
    enum Cat { kEngineA = 1, kEngineC = 3, kEcu = 4, kTurboKit = 5, kIntercooler = 6, kAirCleaner = 8, kMuffler = 9, kLsd = 16, kTyre = 24, kGtWing = 0x24, kWheel = 39 };

    bool load(const IFileSource& game, std::string& err);
    Part part(int id) const;                           // FUN_0035CE90
    int id_of(int cat, int a, int type, int maker, int level) const;   // FUN_0035CDD0
    // FUN_0031AE80: the part is on the car with this record of the save.
    bool installed(const uint8_t* record, const Part& p) const;
    // FUN_00186710: install a part into a 0xD8-byte car record.
    void fit(uint8_t* record, const Part& p) const;

    struct Spare {
        Part part;
        int count = 0;
        bool installed = false;
    };
    // The parts in the player's store that can be fitted (FUN_002193C0): no stock parts and none of three categories. `record` = the car on show.
    std::vector<Spare> spares(const saveio::SaveData& s, const uint8_t* record) const;

    int wheel_brand(int id) const { return id > 0 && id <= static_cast<int>(brand_.size()) ? brand_[static_cast<size_t>(id - 1)] : 0; }
    int wheel_maker(int id) const { return id > 0 && id <= static_cast<int>(maker_.size()) ? maker_[static_cast<size_t>(id - 1)] : 0; }
    int wheel_number(int id) const;                    // 1.. within its brand

private:
    struct Row {
        int first = 0, n[4] = {1, 1, 1, 1};
        int size() const { return n[0] * n[1] * n[2] * n[3]; }
    };
    std::array<Row, 0x28> rows_{};
    std::vector<int> brand_;                           // of wheel id 1..
    std::vector<int> maker_;                           // of wheel id 1.. (0.. in order of first two file name letters)
};

}  // namespace game
