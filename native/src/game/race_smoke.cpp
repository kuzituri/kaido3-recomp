#include "game/race_smoke.h"

#include <algorithm>
#include <cmath>

namespace game {
namespace {

constexpr float kDead = 11.111111f;       // FUN_0016FC50 dead zone: 40 km/h
constexpr float kRateBase = 0.5f;         // param struct 0x3CB570 +8
constexpr float kRateSlip = 0.16666667f;  // +0xC
constexpr float kSizeScale = 1.3f;        // +0x10 (particle +0x18)

struct Key {
    float t, v;
};
constexpr Key kSize[] = {{0, 0.3f}, {60, 0.5f}, {80, 0.8f}};                       // desc +0xC0 curve at 0x3CBA90
constexpr Key kAlpha[] = {{1, 38}, {5, 76}, {50, 102}, {80, 51}};                  // desc +0xBC curve at 0x3CBA60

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
    p_.clear();
}

float RaceSmoke::rnd() {
    rng_ = rng_ * 0x41c64e6du + 0x3039u;
    return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
}

float RaceSmoke::size(const SmokeParticle& s) { return curve(kSize, s.age) * kSizeScale; }

float RaceSmoke::alpha(const SmokeParticle& s) {
    const float u = std::min(1.0f, s.age / s.life);
    return std::max(0.0f, curve(kAlpha, s.age) * (1.0f - u * u * u));
}

void RaceSmoke::step(const float contact[4][3], const float slip[4], const bool emit[4]) {
    // Emitters (FUN_00372F90): rate = 0.5 + 0.1667 * min(slip, 15) / 15 puffs per frame and tyre while the slip exceeds the dead zone.
    for (int w = 0; w < 4; ++w) {
        if (!emit[w] || slip[w] <= kDead) continue;
        const float sn = std::min(std::fabs(slip[w]), 15.0f) / 15.0f;
        acc_[w] += kRateBase + kRateSlip * sn;
        if (acc_[w] < 1.0f) continue;
        const int n = static_cast<int>(acc_[w]);
        acc_[w] -= static_cast<float>(n);
        for (int k = 0; k < n; ++k) {
            SmokeParticle s;
            for (int i = 0; i < 3; ++i) s.pos[i] = contact[w][i];
            s.life = std::trunc(60.0f + 40.0f * rnd() - 20.0f);   // FUN_00377960: desc +0x94 +- +0x98
            // FUN_00377000: cone of half angle |1 deg +- 45 deg| around the emitter's up axis, random azimuth, speed (0.5 +- 0.2) / 60.
            float th = (1.0f + 90.0f * rnd() - 45.0f) * 0.017453292f;
            th = std::min(std::fabs(th), 3.1415927f);
            const float az = rnd() * 6.2831855f - 3.1415927f;
            const float sp = (0.5f + 0.4f * rnd() - 0.2f) * 0.016666668f;
            s.vel[0] = std::sin(th) * std::sin(az) * sp;
            s.vel[1] = std::cos(th) * sp;
            s.vel[2] = std::sin(th) * std::cos(az) * sp;
            s.rot = rnd() * 6.2831855f;   // particle +0x20: random byte angle, spin 0 (desc +0x15 = 0)
            p_.push_back(s);
        }
    }
    // Update (FUN_003778C0): position += velocity, then age + 1; particles with age >= life are removed.
    size_t o = 0;
    for (size_t i = 0; i < p_.size(); ++i) {
        SmokeParticle s = p_[i];
        if (s.age >= s.life) continue;
        for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
        s.age += 1.0f;
        p_[o++] = s;
    }
    p_.resize(o);
}

}  // namespace game
