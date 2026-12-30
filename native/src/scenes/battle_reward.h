#pragma once
// What a rival race changes in the system data (FUN_0022C2F0, FUN_00233A90, FUN_00234A00; go_pass.md 6.1-6.3). In memory only.
#include <cstdint>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "scenes/battle_notice.h"
#include "scenes/rival_info.h"

namespace garage {

struct BattleOutcome {
    int rival_id = -1;
    bool win = false;
    int32_t final_sp = 0;
    uint32_t battle_kind = 0;
    float power_diff = 0.0f;   // desc+0xECC: power of the own car less that of the rival
    float distance_km = 0.0f;  // desc+0xE1C
};

void apply_battle_result(saveio::SaveData& save, const RivalTable& rivals, const game::DealerData& prices, const BattleOutcome& r,
                         uint32_t& rng, std::vector<WonItem>& won);   // won: what the pages after the race show

// Shared C-EXP / parking-lineup helpers (used by rival battles and sponsor tests).
bool current_level_failed(const saveio::SaveData& save);
void take_from_parking(saveio::SaveData& save, int rival);

// Shared item grant helpers (used by rival battles and category races).
bool grant_prize(saveio::SaveData& save, int prize_id, int32_t source_id, std::vector<WonItem>& won);
void grant_part(saveio::SaveData& save, int part_id, std::vector<WonItem>& won);
bool grant_car(saveio::SaveData& save, const game::DealerData& prices, int car_id, std::vector<WonItem>& won);

}  // namespace garage
