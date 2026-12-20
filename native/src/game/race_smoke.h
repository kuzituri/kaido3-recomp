#pragma once
// Tyre smoke and dirt dust of the race (fx3): port of SLPM_660.22 FUN_00372F90 (asphalt type 0 desc 0x3CBAB0,
// dirt/grass type 5 desc 0x3CC040 + rear plume type 7 desc 0x3CC2A0, wet/snow type 9) + particle update
// FUN_003778C0 / 003774E0 / 00377400 / 00377210 + spawn FUN_00377960 / 00377000. One step per 1/60 s frame.
#include <cstdint>
#include <vector>

namespace game {

struct SmokeParticle {
    float pos[3] = {0, 0, 0};   // world position (m)
    float vel[3] = {0, 0, 0};   // m per frame
    float age = 0.0f;           // frames
    float life = 60.0f;         // frames
    float rot = 0.0f;           // quad rotation (rad), fixed
    uint8_t type = 0;           // 0 = asphalt white smoke, 3 = dirt clods, 5 = dirt wheel dust, 7 = dirt rear plume, 9 = wet/snow spray
};

class RaceSmoke {
public:
    void reset(uint32_t seed = 0x1234567u);
    // contact: world position of each tyre's ground contact (0=FR, 1=FL, 2=RR, 3=RL);
    // slip: tyre slip speed (m/s); wheel_speed: tyre rolling/ground speed (m/s);
    // grounded: wheel touches ground (wheel_load > 0); kind: road surface kind (8=dirt/grass, 1/2=wet/snow, else asphalt).
    void step(const float contact[4][3], const float slip[4], const float wheel_speed[4], const bool grounded[4],
              const uint8_t kind[4]);
    const std::vector<SmokeParticle>& particles() const { return p_; }
    bool empty() const { return p_.empty(); }

    // Descriptor curves (size = curve * scale, alpha in GS units 0..128 incl. the (1 - u^3) fade of FUN_00377210).
    static float size(const SmokeParticle& s);
    static float alpha(const SmokeParticle& s);
    // Descriptor base RGB colour in GS vertex colour units (0..128, or boosted up to ~150 for PS2 +32/+64 dirt boost).
    static void color(const SmokeParticle& s, uint8_t rgb[3]);

private:
    float rnd();   // FUN_00141480 / 32768
    void spawn(const float pos[3], uint8_t type);
    uint32_t rng_ = 1;
    float acc_[4] = {0, 0, 0, 0};
    float acc_clod_[4] = {0, 0, 0, 0};
    float acc_rear_ = 0.0f;
    std::vector<SmokeParticle> p_;
};

}  // namespace game
