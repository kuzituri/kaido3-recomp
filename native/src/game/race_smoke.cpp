#include "game/race_smoke.h"

#include <algorithm>
#include <cmath>

namespace game {
namespace {

constexpr float kDead = 11.111111f;          // FUN_0016FC50 dead zone: 40 km/h (m/s), 0x3CB570 +0x14
// Emitter parameters, table 0x3CB570.
constexpr float kRateBase = 0.5f;            // +0x08 asphalt
constexpr float kRateSlip = 0.16666667f;     // +0x0C
constexpr float kSmokeScale = 1.3f;          // +0x10
constexpr float kDirtRate = 0.41666666f;     // +0x18 dirt
constexpr float kDirtLeftRate = 0.16666667f; // +0x1C after leaving the dirt
constexpr float kDirtScale = 0.8f;           // +0x2C
constexpr int kDirtLeftMax = 25;
constexpr float kWetRate = 0.16666667f;      // +0x44 (wet/snow type 9)
constexpr float kWetScale = 0.5f;            // +0x50 (wet/snow type 9)

struct Key {
    float t, v;
};
// Curves of the particle descriptors (+0xBC alpha, +0xC0 size); after the last key the last value holds.
constexpr Key kSize0[] = {{0, 0.3f}, {60, 0.5f}, {80, 0.8f}};                       // 0x3CBA90
constexpr Key kAlpha0[] = {{1, 38}, {5, 76}, {50, 102}, {80, 51}};                  // 0x3CBA60
constexpr Key kSize5[] = {{0, 0.2f}, {5, 0.65f}, {10, 0.75f}, {20, 0.9f}};          // 0x3CC010
constexpr Key kAlpha5[] = {{0, 0}, {10, 229}, {20, 102}};                           // 0x3CBFF0
constexpr Key kSize8[] = {{0, 0.5f}, {10, 0.8f}, {30, 1.0f}, {35, 0.5f}};           // 0x3CC3A0
constexpr Key kAlpha8[] = {{0, 0}, {10, 229}, {30, 102}, {40, 51}};                 // 0x3CC370
// Type 9 (wet/snow) is not ported from its descriptor yet: the values below are a placeholder, not used on the TEST COURSE.
constexpr Key kSize9[] = {{0, 0.22f}, {8, 0.50f}, {20, 0.66f}, {42, 0.80f}};
constexpr Key kAlpha9[] = {{0, 8}, {8, 40}, {26, 32}, {45, 12}};

// Descriptor fields used by the spawn and the update.
struct Desc {
    float mass, mass_var;      // +0x04 / +0x08
    float cone, cone_var;      // +0x7C / +0x80 (degrees)
    float speed, speed_var;    // +0x84 / +0x88 (m/s)
    float box;                 // +0x8C side of the square the particles start on (FUN_00376DE0), 0 = a point (FUN_00377000)
    float life, life_var;      // +0x94 / +0x98 (frames)
    float lift;                // +0x64 upward force
};
constexpr Desc kDesc0 = {10.0f, 5.0f, 1.0f, 45.0f, 0.5f, 0.2f, 0.0f, 60.0f, 20.0f, 0.0f};    // 0x3CBAB0
constexpr Desc kDesc5 = {5.0f, 2.0f, 20.0f, 0.0f, 1.0f, 0.5f, 0.6f, 30.0f, 10.0f, 0.4f};     // 0x3CC040
constexpr Desc kDesc8 = {6.0f, 1.0f, 30.0f, 5.0f, 1.5f, 0.5f, 0.7f, 40.0f, 10.0f, 0.6f};     // 0x3CC3D0
constexpr Desc kDesc9 = {1.0f, 0.0f, 1.0f, 45.0f, 0.5f, 0.3f, 0.0f, 30.0f, 10.0f, 0.0f};     // placeholder

const Desc& desc_of(uint8_t type) {
    switch (type) {
        case 5: return kDesc5;
        case 8: return kDesc8;
        case 9: return kDesc9;
        default: return kDesc0;
    }
}

template <size_t N>
float curve(const Key (&k)[N], float age) {
    if (age <= k[0].t) return k[0].v;
    for (size_t i = 1; i < N; ++i) {
        if (age <= k[i].t) {
            const float d = k[i].t - k[i - 1].t;
            if (d == 0.0f) return k[i - 1].v;
            return (k[i].v - k[i - 1].v) / d * (age - k[i - 1].t) + k[i - 1].v;
        }
    }
    return k[N - 1].v;
}

}  // namespace

void RaceSmoke::reset(uint32_t seed) {
    rng_ = seed;
    for (float& a : acc_) a = 0.0f;
    for (int& n : dirt_left_) n = 0;
    acc_rear_ = 0.0f;
    p_.clear();
}

float RaceSmoke::rnd() {
    rng_ = rng_ * 0x41c64e6du + 0x3039u;
    return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
}

float RaceSmoke::size(const SmokeParticle& s) {
    switch (s.type) {
        case 5: return curve(kSize5, s.age) * s.scale;
        case 8: return curve(kSize8, s.age) * s.scale;
        case 9: return curve(kSize9, s.age) * s.scale;
        default: return curve(kSize0, s.age) * s.scale;
    }
}

float RaceSmoke::alpha(const SmokeParticle& s) {
    const float u = std::min(1.0f, s.age / std::max(1.0f, s.life));
    float base = 0.0f;
    switch (s.type) {
        case 5: base = curve(kAlpha5, s.age); break;
        case 8: base = curve(kAlpha8, s.age); break;
        case 9: base = curve(kAlpha9, s.age) * 0.7f; break;
        default: base = curve(kAlpha0, s.age); break;
    }
    return std::max(0.0f, base * (1.0f - u * u * u));
}

void RaceSmoke::color(const SmokeParticle& s, uint8_t rgb[3]) {
    switch (s.type) {
        case 5: rgb[0] = 84; rgb[1] = 83; rgb[2] = 72; break;   // 84.5, 83.5, 72
        case 8: rgb[0] = rgb[1] = rgb[2] = 84; break;           // 84.5
        case 9: rgb[0] = 112; rgb[1] = 118; rgb[2] = 124; break;
        default: rgb[0] = rgb[1] = rgb[2] = 128; break;
    }
}

// FUN_00377960.
void RaceSmoke::spawn(const float pos[3], uint8_t type, float scale) {
    const Desc& d = desc_of(type);
    auto spread = [this](float v) { return -v + 2.0f * v * rnd(); };
    SmokeParticle s;
    for (int i = 0; i < 3; ++i) s.pos[i] = pos[i];
    s.type = type;
    s.life = std::trunc(d.life + spread(d.life_var));
    if (d.box > 0.0f) {
        // FUN_00376DE0: on the edge of a square; one axis at +-box/2, the other one random.
        const int r = static_cast<int>(100.0f * rnd()) & 3;
        const float edge = 0.5f * d.box * ((r >> 1) ? -1.0f : 1.0f);
        const float along = spread(0.5f * d.box);
        s.pos[(r & 1) ? 2 : 0] += edge;
        s.pos[(r & 1) ? 0 : 2] += along;
    }
    // FUN_00377000 / FUN_00376A20: cone around the emitter's up axis, random azimuth.
    float th = (d.cone + spread(d.cone_var)) * 0.017453292f;
    th = std::min(std::fabs(th), 3.1415927f);
    const float az = rnd() * 6.2831855f - 3.1415927f;
    const float sp = (d.speed + spread(d.speed_var)) * 0.016666668f;
    s.vel[0] = std::sin(th) * std::sin(az) * sp;
    s.vel[1] = std::cos(th) * sp;
    s.vel[2] = std::sin(th) * std::cos(az) * sp;
    s.mass = d.mass + spread(d.mass_var);
    s.scale = scale;
    s.rot = rnd() * 6.2831855f;
    p_.push_back(s);
}

// Emitter scale of the dirt types: intensity * lerp(0.8, 1, random), not below floor_scale.
float RaceSmoke::dirt_scale(float intensity, float floor_scale) {
    const float a = intensity * (kDirtScale + (1.0f - kDirtScale) * rnd());
    if (a <= floor_scale) return floor_scale;
    return intensity * (kDirtScale + (1.0f - kDirtScale) * rnd());
}

void RaceSmoke::step(const float contact[4][3], const float slip[4], const float wheel_omega[4], const bool grounded[4],
                     const uint8_t kind[4]) {
    // Emitters (FUN_00372F90). slip_n = min(|slip|, 15 m/s) / 15 above the 40 km/h dead zone, spin_n = min(|omega|, 120 rad/s) / 120.
    //   asphalt (kind != 1, 2, 8): rate = 0.5 + 0.1667 slip_n while slipping (type 0, pic[13]).
    //   dirt/grass (kind == 8):    rate = 0.4167 max(slip_n, spin_n) (type 5, pic[6]); the wheel then keeps shedding dust at
    //                              0.1667 max(slip_n, spin_n) for as many frames as it was on the dirt (at most 25).
    auto take = [](float& acc, float rate) {
        acc += rate;
        if (acc < 1.0f) return 0;
        const int n = static_cast<int>(acc);
        acc -= static_cast<float>(n);
        return n;
    };
    float sum = 0.0f;
    for (int w = 0; w < 4; ++w) {
        const uint8_t k = kind[w];
        const float slip_n = (grounded[w] && slip[w] > kDead) ? std::min(std::fabs(slip[w]), 15.0f) / 15.0f : 0.0f;
        const float spin_n = std::min(std::fabs(wheel_omega[w]), 120.0f) / 120.0f;
        const float inten = std::max(slip_n, spin_n);
        sum += inten;
        const bool wet = k == 1 || k == 2;
        const bool dirt = k == 8;
        if (grounded[w] && !wet && !dirt && slip_n > 0.0f) {
            const int n = take(acc_[w], kRateBase + kRateSlip * slip_n);
            for (int i = 0; i < n; ++i) spawn(contact[w], 0, kSmokeScale);
        } else if (grounded[w] && dirt) {
            const int n = take(acc_[w], kDirtRate * inten);
            for (int i = 0; i < n; ++i) spawn(contact[w], 5, dirt_scale(inten, kDirtScale));
            if (dirt_left_[w] < kDirtLeftMax) ++dirt_left_[w];
        } else if (grounded[w] && wet) {
            const int n = take(acc_[w], kWetRate * inten);
            for (int i = 0; i < n; ++i) spawn(contact[w], 9, kWetScale);
        }
        if (dirt_left_[w] > 0 && (!grounded[w] || (!wet && !dirt))) {
            const int n = take(acc_[w], kDirtLeftRate * inten);
            for (int i = 0; i < n; ++i) spawn(contact[w], 5, dirt_scale(inten, kDirtScale));
            dirt_left_[w] = std::max(0, dirt_left_[w] - (n + 1));
        }
    }

    // Rear plume (type 8): both rear wheels on the dirt, at a random point between them.
    if (grounded[2] && grounded[3] && kind[2] == 8 && kind[3] == 8) {
        const float mean = sum / 4.0f;
        const int n = take(acc_rear_, 0.8f * kDirtRate * mean);
        for (int i = 0; i < n; ++i) {
            const float t = rnd();
            float mid[3];
            for (int c = 0; c < 3; ++c) mid[c] = contact[3][c] * t + contact[2][c] * (1.0f - t);
            spawn(mid, 8, dirt_scale(mean, kDirtRate));
        }
    }

    // Update (FUN_003778C0 / FUN_003774E0): lift / mass and quadratic drag, position += velocity, then age + 1.
    size_t o = 0;
    for (size_t i = 0; i < p_.size(); ++i) {
        SmokeParticle s = p_[i];
        if (s.age >= s.life) continue;
        const Desc& d = desc_of(s.type);
        const float v = std::sqrt(s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]);
        const float lift = d.lift * std::clamp(0.0027222f / s.mass, 0.0f, 0.05f);
        const float drag = std::min(v, (0.2f + 0.6f * rnd()) * v / s.mass);
        for (int k = 0; k < 3; ++k) s.vel[k] -= s.vel[k] * drag;
        s.vel[1] += lift;
        for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
        s.age += 1.0f;
        p_[o++] = s;
    }
    p_.resize(o);
}

}  // namespace game
