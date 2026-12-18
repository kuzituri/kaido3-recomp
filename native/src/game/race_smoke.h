#pragma once
// Tyre smoke of the race (fx3, native/docs/fx3.md): the game's particle emitter FUN_00372F90 (asphalt branch, particle type 0,
// descriptor 0x3CBAB0) + particle update FUN_003778C0 / 003774E0 / 377400 / 377210 + spawn FUN_00377960 / 377000, all decoded
// from the oracle (WATCH run fx3A). One step per 1/60 s frame. The random stream (FUN_00141480) is the game's LCG but is not
// bit-matched to the oracle (the oracle seed depends on every earlier call), so the puffs match in statistics, not in place.
#include <cstdint>
#include <vector>

namespace game {

struct SmokeParticle {
    float pos[3] = {0, 0, 0};   // world position (m)
    float vel[3] = {0, 0, 0};   // m per frame, constant over the life (the type 0 descriptor has no force term)
    float age = 0.0f;           // frames
    float life = 60.0f;         // frames (60 +- 20)
    float rot = 0.0f;           // quad rotation (rad), fixed
};

class RaceSmoke {
public:
    void reset(uint32_t seed = 0x1234567u);
    // contact: world position of each tyre's ground contact (FL, FR, RL, RR); slip: tyre slip speed (m/s); on_asphalt: the
    // wheel touches the ground on a surface that is not kind 1 / 2 / 8 (FUN_003748A0 / FUN_00374850).
    void step(const float contact[4][3], const float slip[4], const bool emit[4]);
    const std::vector<SmokeParticle>& particles() const { return p_; }
    bool empty() const { return p_.empty(); }

    // Descriptor 0x3CBAB0 curves (size = curve * 1.3, alpha in GS units 0..128 incl. the (1 - u^3) fade of FUN_00377210).
    static float size(const SmokeParticle& s);
    static float alpha(const SmokeParticle& s);

private:
    float rnd();   // FUN_00141480 / 32768
    uint32_t rng_ = 1;
    float acc_[4] = {0, 0, 0, 0};
    std::vector<SmokeParticle> p_;
};

}  // namespace game
