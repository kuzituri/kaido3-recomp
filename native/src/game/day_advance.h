#pragma once
// Day / night clock advance (FUN_00239940, native/docs/scenes/day_night.md section 2).
#include <cstdint>

#include "formats/save_data.h"
#include "vfs/file_source.h"

namespace game {

// Advances the in-memory save between day (sys+0xD14 == 0) and night (1).
void advance_day(saveio::SaveData& save, uint32_t& rng, const IFileSource& game);

}  // namespace game
