#pragma once
// New game initialization in memory (FUN_0023B970, FUN_0023A5D0, FUN_0023A3D0, native/docs/scenes/new_game.md).
// Never writes to a memory card file.
#include <array>
#include <cstdint>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace game {

// One keyboard cell position (row 0..5, col 0..12). Unused positions are (4, 12).
struct NameCell {
    int row = 4;
    int col = 12;
};

using NameCells = std::array<NameCell, 10>;

// Returns the ASCII character for a keyboard cell, or '\0' for Bs / End / unused cells.
char name_cell_char(const NameCell& cell);

// Empties the event queue at sys+0xD0B8 (32 nodes of 0x1C bytes from +0x8C).
void event_queue_reset(saveio::SaveData& save);

// Returns true when an event of `type` is currently in the queue at sys+0xD0B8.
bool has_event(const saveio::SaveData& save, int32_t type);

// Removes all events of `type` from the queue at sys+0xD0B8. Returns true if any were removed.
bool remove_event(saveio::SaveData& save, int32_t type);

// The popups (type-10 events) waiting for the day HOME, in order: {popup index, parameter}.
std::vector<std::pair<int, int>> popup_events(const saveio::SaveData& save);

// True while a type-9 event is queued (player has not bought a first car yet).
bool no_car_yet(const saveio::SaveData& save);

// Unread information, mails and BBS posts: the notice lines of HOME by day (FUN_00318730, FUN_00318280, FUN_00318450).
std::array<int, 3> notice_counts(const saveio::SaveData& save);

// Initializes a new game (or ADVANCE NEW GAME when `advance` is true) in memory only.
// Creates a zeroed sys payload if `save` has none. Never writes a file.
void start_new_game(saveio::SaveData& save, const NameCells& name, bool advance, uint32_t& rng, const IFileSource& game);

}  // namespace game
