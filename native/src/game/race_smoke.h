#pragma once
// Tyre smoke and dirt dust of the race (fx3): port of SLPM_660.22 FUN_00372F90 (asphalt type 0 desc 0x3CBAB0,
// dirt/grass type 5 desc 0x3CC040 + rear plume type 8 desc 0x3CC3D0), FUN_003725F0 (wet and snowy road: types 1, 10, 11) + particle update
// FUN_003778C0 / 003774E0 / 00377400 / 00377210 + spawn FUN_00377960 / 00377000 / 00376DE0. One step per 1/60 s frame.
// Types 5 / 8 are the pair of courses 7 (TEST COURSE) and 11 (effect object +0x1A1), the others use 6 / 7.
#include <array>
#include <cstdint>
#include <vector>

namespace game {

struct SmokeParticle {
    float pos[3] = {0, 0, 0};   // world position (m)
    float vel[3] = {0, 0, 0};   // m per frame
    float age = 0.0f;           // frames
    float life = 60.0f;         // frames
    float rot = 0.0f;           // quad rotation (rad)
    float spin = 0.0f;          // rad per frame (types 3 and 4)
    float mass = 1.0f;          // particle +0x14
    float scale = 1.0f;         // particle +0x18, multiplies the size curve
    uint8_t type = 0;           // 0 = asphalt smoke, 1 = road spray, 3 = fallen leaf, 4 = fallen petal, 5 / 6 = wheel dust, 7 / 8 = rear plume, 10 / 11 = mud, 20 / 21 = exhaust flame
};

class RaceSmoke {
public:
    void reset(uint32_t seed = 0x1234567u);
    void set_course(int course, int weather);   // race descriptor +4 / +6
    // contact: world position of each tyre's ground contact (0=FR, 1=FL, 2=RR, 3=RL);
    // slip: tyre slip speed (m/s); wheel_omega: wheel spin (rad/s, wheel+0x2A4);
    // grounded: wheel touches ground (wheel_load > 0); kind: road surface kind (8=dirt/grass, 1/2=wet/snow, else asphalt).
    void step(const float contact[4][3], const float slip[4], const float wheel_omega[4], const bool grounded[4],
              const uint8_t kind[4]);
    const std::vector<SmokeParticle>& particles() const { return p_; }
    bool empty() const { return p_.empty(); }

    // Descriptor curves (size = curve * scale, alpha in GS units, can exceed 128, incl. the (1 - u^3) fade of FUN_00377210).
    static float size(const SmokeParticle& s);
    static float alpha(const SmokeParticle& s);
    // Descriptor base RGB colour (desc +0x18) in GS vertex colour units.
    static void color(const SmokeParticle& s, uint8_t rgb[3]);
    static bool opaque(const SmokeParticle& s);
    static bool additive(const SmokeParticle& s);
    static bool upright(const SmokeParticle& s);

private:
    float rnd();   // FUN_00141480 / 32768
    void spawn(const float pos[3], uint8_t type, float scale);
    float rnd_scale(float intensity, float lo, float floor_scale);
    bool dirt_course_ = true, wet_ = false, fine_ = true;
    uint32_t rng_ = 1;
    float acc_[4] = {0, 0, 0, 0};
    int dirt_left_[4] = {0, 0, 0, 0};   // effect object +0x84: dust still shed after the wheel left the dirt
    float acc_leaf_[4] = {0, 0, 0, 0}, acc_petal_[4] = {0, 0, 0, 0};
    float acc_rear_ = 0.0f;
    std::vector<SmokeParticle> p_;
};

// Exhaust flame (FUN_00371F90, FUN_003874B0, FUN_00387800): two particles per exhaust pipe that live in the frame of the car.
class RaceFlame {
public:
    static constexpr int kPipes = 4;
    using Particles = std::array<std::array<SmokeParticle, 2>, kPipes>;   // life 0 = off; pos relative to the pipe
    void reset(uint32_t seed = 0x2345678u);
    void step(float scale);   // CarPhysicsState::flame_scale, 0 = no new flame in this frame
    const Particles& particles() const { return p_; }

private:
    float rnd();
    uint32_t rng_ = 1;
    Particles p_ = off();
    static Particles off();
};

}  // namespace game
