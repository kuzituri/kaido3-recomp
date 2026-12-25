#include "game/day_advance.h"

namespace game {

// FUN_00239940: step 1 of native/docs/scenes/day_night.md section 2 (toggle sys+0xD14; increment day sys+0xD10 on
// night -> day). The remaining steps (weather, wandering rivals, events, weekly/daily resets) are left to fill in later.
void advance_day(saveio::SaveData& save, uint32_t& rng, const IFileSource& game) {
    (void)rng;
    (void)game;
    if (!save.usable()) return;
    if (save.u8(0xD14) == 0) {
        save.set_u8(0xD14, 1);
    } else {
        save.set_u8(0xD14, 0);
        save.set_s32(0xD10, save.s32(0xD10) + 1);
    }
}

}  // namespace game
