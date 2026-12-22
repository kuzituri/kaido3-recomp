#pragma once
// Parameters of the race effects (tyre smoke, dirt dust, tyre marks), read at run time from the user's SLPM_660.22.
// Only the addresses and the layout are kept here; no value of the game is stored in the source.
#include <cstdint>
#include <string>
#include <vector>

#include "vfs/file_source.h"

namespace game {

struct FxKey {
    float t, v;
};

// Particle descriptor (FUN_00377960 / FUN_003774E0): the fields the port uses.
struct FxDesc {
    float mass = 1, mass_var = 0;     // +0x04 / +0x08
    float col[3] = {0, 0, 0};         // +0x18
    float lift = 0, lift_scale = 0;   // +0x64 / +0x6C
    float cone = 0, cone_var = 0;     // +0x7C / +0x80 (degrees)
    float speed = 0, speed_var = 0;   // +0x84 / +0x88 (m/s)
    float box = 0;                    // +0x8C side of the square the particles start on (FUN_00376DE0), 0 = a point
    float life = 1, life_var = 0;     // +0x94 / +0x98 (frames)
    bool additive = false;            // draw mode +0xCA bit 4: ALPHA 0x48, otherwise 0x44
    std::vector<FxKey> alpha, size;   // +0xBC (integer values) / +0xC0 (floats); a key with t < 0 ends the list
};

struct RaceFxParams {
    bool loaded = false;
    // Emitter table 0x3CB570.
    float rate_base = 0, rate_slip = 0;     // +0x08 / +0x0C asphalt
    float smoke_scale = 0;                  // +0x10
    float slip_min_kmh = 0;                 // +0x14
    float dirt_rate = 0, dirt_left_rate = 0;   // +0x18 / +0x1C
    float dirt_scale = 0;                   // +0x2C
    float wet_rate = 0, wet_scale = 0;      // +0x44 / +0x50
    uint32_t skid_nodes = 0;                // +0x94 ring size
    float skid_slip_kmh = 0;                // +0x98
    int skid_frames_min = 0, skid_frames_max = 0;   // +0x9C / +0xA0
    // Tyre mark descriptor 0x3CB550.
    int skid_life = 0;                      // +0x00 (frames)
    float skid_width = 0, skid_alpha = 0;   // +0x04 / +0x08
    int skid_fade = 0;                      // +0x0C (frames)
    float skid_far = 0;                     // +0x10 (m)
    FxDesc smoke, dust, plume;              // types 0, 5, 8 of the descriptor table 0x3CC700
    FxDesc flame[2];                        // exhaust flame: table 0x3CF0E0 (pictures 0 and 1)
};

const RaceFxParams& race_fx();
// Reads the parameters once. On failure the effects stay off.
bool load_race_fx(const IFileSource& game, std::string& err);

}  // namespace game
