#pragma once
// Driving controls of the race: DualShock 2 values -> CarInput (FUN_001BDCF0 with the analogue read FUN_001BF180).
// The response curves of the game are read at run time from the user's SLPM_660.22; no value is stored in the source.
#include <string>

#include "formats/key_map.h"
#include "game/car_physics.h"
#include "input/pad_state.h"
#include "vfs/file_source.h"

namespace game {

struct DriveSetup {
    keymap::Map map;
    bool right_stick = false;
    bool ramp = true;
};

// Reads the response curves once. Until then the controls are used without a curve.
bool load_drive_curves(const IFileSource& game, std::string& err);

// Everything but the shift buttons (the caller handles their one-frame delay).
CarInput drive_input(const PadFrame& pad, const DriveSetup& setup);
bool held(const PadFrame& pad, const DriveSetup& setup, int function);
bool edge(const PadFrame& pad, const DriveSetup& setup, int function);

}  // namespace game
