#pragma once
// Writes the system save (native/docs/scenes/save_system_data.md 3 to 5): the three files of BISLPM-66022-SYS.00, readable by
// the game itself. The existing save folder is copied to <root>/../mc0_backup/<time>/ first; without a checked copy nothing is
// written. New files are written next to the old ones, read back, and only then put in their place.
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace saveio {

enum class SlotState { kNew, kValid, kBroken };          // questions 0x0F, 0x10, 0x11

// Folder the game is allowed to save to, "" = none. Without --memcard it is <game_dir>/mc0. `memcard_write`: writing is allowed;
// main.cpp sets it for a player's run without --memcard, every other run needs --memcard-write. The reference snapshot of the comparison tools is never writable.
std::string save_root(const std::string& memcard, bool memcard_write, const std::string& game_dir);

SlotState inspect_slot(const std::string& root, const IFileSource& game);

// Writes `save` under `root`. False with `err`: the old save is untouched. `backup` = folder of the copy ("" for a new save).
bool write_save(const std::string& root, const IFileSource& game, SaveData& save, std::string& backup, std::string& err);

// The folder `name` of the card with its three files: data, icon and title (type 0 the system save, 1 a replay of a race). An existing folder
// is copied to the backup first. False with `err`: the old files are untouched.
bool write_folder(const std::string& root, const std::string& name, const IFileSource& game, uint32_t icon_type, const std::string& title_tail,
                  const std::vector<uint8_t>& data, std::string& backup, std::string& err);
bool read_file(const std::string& path, std::vector<uint8_t>& out);

}  // namespace saveio
