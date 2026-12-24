#pragma once
// Store and car-record part changes for PARTS LIBRARY (screen 0x17, native/docs/scenes/parts_library.md 4).
// All functions operate in memory only; nothing writes a file.
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/part_list.h"

namespace game {

constexpr size_t kOwnedCountsOffset = 0x4650;
constexpr size_t kOwnedBitsOffset = 0x4960;

// Always-listed stock (level 0) part ids (0x500470, FUN_0035D910).
bool is_always_id(int id);
// Tracked spare part bitset (0x5004E0) excluding level-0 ids.
bool is_tracked(int id);

// Store operations on sys+0x4650 (counts) and sys+0x4960 (bits) (FUN_00238EC0 / 00238E30).
void store_add(saveio::SaveData& s, int id, int n = 1);
void store_remove(saveio::SaveData& s, int id, int n = 1);
int store_count(const saveio::SaveData& s, int id);

// Installed part id on a 0xD8-byte car record for category `cat` (-1 if unknown).
// For tyres (0x18) and wheels (0x27), `side`: 0/1 = front, 2 = rear.
int installed_id(const PartList& parts, const uint8_t* rec, int cat, int side = 0);

// Candidate part ids for category `cat` (FUN_0029A0B0).
std::vector<int> candidates(const PartList& parts, const saveio::SaveData& s, const uint8_t* rec, int cat);

struct Fit {
    int part = 0;
    int side = 0;          // 0 = both, 1 = front, 2 = rear (tyres / wheels)
    int option[3] = {};    // muffler tip; 0x24 stay/point/plate; 0x15/0x21/0x25 colour/type; wheel offset
};

// FUN_002984A0: fit a part onto `rec` and update the store (no wheel offset clamp yet).
void fit_part(const PartList& parts, saveio::SaveData& save, uint8_t* rec, const Fit& f);

// FUN_00297930: return fitted part(s) to the store (except 0x23 / 0x26) and reset to level 0.
void take_off(const PartList& parts, saveio::SaveData& save, uint8_t* rec, int cat, int side = 0);
void take_off_all(const PartList& parts, saveio::SaveData& save, uint8_t* rec);

// FUN_003199A0: reset tuning settings of `cat` when `always` or `new_level < old_level`.
void reset_settings(uint8_t* rec, int cat, int old_level, int new_level, bool always);

// Scrap `n` copies of part `id` from the store (no money, no record change).
void scrap_part(saveio::SaveData& save, int id, int n);

}  // namespace game
