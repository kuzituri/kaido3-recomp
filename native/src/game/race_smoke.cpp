#include "game/race_smoke.h"

#include <algorithm>
#include <cmath>

namespace game {
namespace {

constexpr float kDead = 11.111111f;       // FUN_0016FC50 dead zone: 40 km/h (m/s)
constexpr float kRateBase = 0.5f;         // param struct 0x3CB570 +0x08
constexpr float kRateSlip = 0.16666667f;  // +0x0C
constexpr float kSizeScale0 = 1.3f;       // +0x10 (asphalt type 0)
constexpr float kDirtRate = 0.85f;        // dirt/grass wheel dust emission rate (type 5, pic[6])
constexpr float kDirtClodRate = 0.45f;    // dirt/grass clods emission rate (type 3, pic[9])
constexpr float kDirtScale5 = 1.50f;      // dirt wheel dust billowing scale (type 5)
constexpr float kDirtScale7 = 1.90f;      // dirt rear-center plume scale (type 7)
constexpr float kWetRate = 0.16666667f;   // +0x44 (wet/snow type 9)
constexpr float kWetScale = 0.5f;         // +0x50 (wet/snow type 9)

struct Key {
    float t, v;
};
// Type 0 (asphalt, desc 0x3CBAB0, pic[13]): RGBA (128, 128, 128, 128), life 60 +- 20.
constexpr Key kSize0[] = {{0, 0.3f}, {60, 0.5f}, {80, 0.8f}};                       // 0x3CBA90
constexpr Key kAlpha0[] = {{1, 38}, {5, 76}, {50, 102}, {80, 51}};                  // 0x3CBA60

// Type 5 (dirt wheel dust, desc 0x3CC040, pic[6]): RGBA (84.5, 83.5, 72.0) + boost (32, 32, 32), life 45 +- 10.
constexpr Key kSize5[] = {{0, 0.25f}, {8, 0.65f}, {20, 0.85f}, {45, 1.05f}};        // 0x3CC010
constexpr Key kAlpha5[] = {{0, 16}, {8, 128}, {30, 112}, {55, 40}};                 // 0x3CBFF0

// Type 7 (dirt rear-center plume, desc 0x3CC2A0, pic[6]): RGBA (84.5, 83.5, 72.0) + boost (64, 64, 64), life 55 +- 10.
constexpr Key kSize7[] = {{0, 0.45f}, {12, 0.85f}, {35, 1.10f}, {55, 1.20f}};       // 0x3CC270
constexpr Key kAlpha7[] = {{0, 16}, {10, 128}, {38, 112}, {65, 44}};                // 0x3CC240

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
    for (float& a : acc_clod_) a = 0.0f;
    acc_rear_ = 0.0f;
    p_.clear();
}

float RaceSmoke::rnd() {
    rng_ = rng_ * 0x41c64e6du + 0x3039u;
    return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
}

float RaceSmoke::size(const SmokeParticle& s) {
    switch (s.type) {
        case 3: return 0.11f;
        case 5: return curve(kSize5, s.age) * kDirtScale5;
        case 7: return curve(kSize7, s.age) * kDirtScale7;
        case 9: return curve(kSize5, s.age) * kWetScale;
        default: return curve(kSize0, s.age) * kSizeScale0;
    }
}

float RaceSmoke::alpha(const SmokeParticle& s) {
    const float u = std::min(1.0f, s.age / std::max(1.0f, s.life));
    float base = 0.0f;
    switch (s.type) {
        case 3: base = 128.0f; break;
        case 5: base = curve(kAlpha5, s.age); break;
        case 7: base = curve(kAlpha7, s.age); break;
        case 9: base = curve(kAlpha5, s.age) * 0.7f; break;
        default: base = curve(kAlpha0, s.age); break;
    }
    return std::max(0.0f, base * (1.0f - u * u * u));
}

void RaceSmoke::color(const SmokeParticle& s, uint8_t rgb[3]) {
    switch (s.type) {
        case 3:
            // SLPM_660.22 desc 0x3CBE00 (pic[9] already carries earthy brown (141, 83, 60)).
            rgb[0] = 128;
            rgb[1] = 128;
            rgb[2] = 128;
            break;
        case 5:
            // SLPM_660.22 desc 0x3CC040 (pic[6]): RGBA (84.5, 83.5, 72.0) + boost (32, 32, 32) -> bright sandy-khaki dust.
            rgb[0] = 132;
            rgb[1] = 128;
            rgb[2] = 102;
            break;
        case 7:
            // SLPM_660.22 desc 0x3CC2A0 (pic[6]): RGBA (84.5, 83.5, 72.0) + boost (64, 64, 64) -> bright sandy-tan rear plume.
            rgb[0] = 150;
            rgb[1] = 145;
            rgb[2] = 115;
            break;
        case 9:
            rgb[0] = 112;
            rgb[1] = 118;
            rgb[2] = 124;
            break;
        default:
            rgb[0] = 128;
            rgb[1] = 128;
            rgb[2] = 128;
            break;
    }
}

void RaceSmoke::spawn(const float pos[3], uint8_t type) {
    SmokeParticle s;
    for (int i = 0; i < 3; ++i) s.pos[i] = pos[i];
    s.type = type;
    if (type == 3) {
        s.life = std::trunc(28.0f + 16.0f * rnd() - 8.0f);   // 28 +- 8
    } else if (type == 5) {
        s.life = std::trunc(45.0f + 20.0f * rnd() - 10.0f);  // 45 +- 10
    } else if (type == 7) {
        s.life = std::trunc(55.0f + 20.0f * rnd() - 10.0f);  // 55 +- 10
    } else if (type == 9) {
        s.life = std::trunc(30.0f + 20.0f * rnd() - 10.0f);  // 30 +- 10
    } else {
        s.life = std::trunc(60.0f + 40.0f * rnd() - 20.0f);  // 60 +- 20
    }
    // FUN_00377000: cone around the emitter's up axis, random azimuth.
    float th = (1.0f + 90.0f * rnd() - 45.0f) * 0.017453292f;
    th = std::min(std::fabs(th), 3.1415927f);
    const float az = rnd() * 6.2831855f - 3.1415927f;
    const float base_sp = (type == 3) ? 3.2f : ((type == 5 || type == 7) ? 1.45f : 0.5f);
    const float sp = (base_sp + 0.6f * rnd() - 0.3f) * 0.016666668f;
    s.vel[0] = std::sin(th) * std::sin(az) * sp;
    s.vel[1] = std::cos(th) * sp;
    s.vel[2] = std::sin(th) * std::cos(az) * sp;
    if (type == 5 || type == 7) {
        // Start slightly above ground so large billowing dust puffs do not clip half-submerged into the grass.
        s.pos[1] += 0.25f;
    }
    s.rot = rnd() * 6.2831855f;
    p_.push_back(s);
}

void RaceSmoke::step(const float contact[4][3], const float slip[4], const float wheel_speed[4], const bool grounded[4],
                     const uint8_t kind[4]) {
    // Emitters (SLPM_660.22 FUN_00372F90):
    //   asphalt (kind != 1, 2, 8): rate = 0.5 + 0.1667 * min(|slip|, 15)/15 while |slip| > 40 km/h (type 0, pic[13]).
    //   dirt/grass (kind == 8):    intensity = max(slip_n, min(|wheel_speed| km/h, 120)/120),
    //                              emits wheel dust (type 5, pic[6]), clods (type 3, pic[9]), and rear plume (type 7, pic[6]).
    //   wet/snow (kind == 1, 2):   rate = 0.1667 * speed_n (type 9).
    float dirt_intensity[4] = {0, 0, 0, 0};
    for (int w = 0; w < 4; ++w) {
        if (!grounded[w]) continue;
        const uint8_t k = kind[w];
        if (k == 8) {
            const float slip_n = (slip[w] > kDead) ? std::min(std::fabs(slip[w]), 15.0f) / 15.0f : 0.0f;
            const float speed_kmh = std::fabs(wheel_speed[w]) * 3.6f;
            const float speed_n = (speed_kmh > 4.0f) ? std::min(speed_kmh, 100.0f) / 100.0f : 0.0f;
            const float inten = std::max(slip_n, speed_n);
            dirt_intensity[w] = inten;
            if (inten <= 0.04f) continue;
            const float spin_boost = (slip[w] > kDead) ? 1.35f : 1.0f;
            acc_[w] += kDirtRate * inten * spin_boost;
            if (acc_[w] >= 1.0f) {
                const int n = static_cast<int>(acc_[w]);
                acc_[w] -= static_cast<float>(n);
                for (int i = 0; i < n; ++i) spawn(contact[w], 5);
            }
            if (slip[w] > 4.0f || speed_kmh > 15.0f) {
                acc_clod_[w] += kDirtClodRate * inten;
                if (acc_clod_[w] >= 1.0f) {
                    const int nc = static_cast<int>(acc_clod_[w]);
                    acc_clod_[w] -= static_cast<float>(nc);
                    for (int i = 0; i < nc; ++i) spawn(contact[w], 3);
                }
            }
        } else if (k == 1 || k == 2) {
            const float speed_kmh = std::fabs(wheel_speed[w]) * 3.6f;
            const float speed_n = (speed_kmh > 10.0f) ? std::min(speed_kmh, 120.0f) / 120.0f : 0.0f;
            if (speed_n <= 0.05f) continue;
            acc_[w] += kWetRate * speed_n;
            if (acc_[w] < 1.0f) continue;
            const int n = static_cast<int>(acc_[w]);
            acc_[w] -= static_cast<float>(n);
            for (int i = 0; i < n; ++i) spawn(contact[w], 9);
        } else {
            if (slip[w] <= kDead) continue;
            const float sn = std::min(std::fabs(slip[w]), 15.0f) / 15.0f;
            acc_[w] += kRateBase + kRateSlip * sn;
            if (acc_[w] < 1.0f) continue;
            const int n = static_cast<int>(acc_[w]);
            acc_[w] -= static_cast<float>(n);
            for (int i = 0; i < n; ++i) spawn(contact[w], 0);
        }
    }

    // Rear-center dirt plume (FUN_00372F90 type 7): when either rear wheel (w=2,3) is grounded on kind == 8.
    if ((grounded[2] && kind[2] == 8) || (grounded[3] && kind[3] == 8)) {
        const float rear_i = std::max(dirt_intensity[2], dirt_intensity[3]);
        const float mean_i = 0.5f * (rear_i + 0.25f * (dirt_intensity[0] + dirt_intensity[1] + dirt_intensity[2] + dirt_intensity[3]));
        if (mean_i > 0.04f) {
            acc_rear_ += 1.0f * mean_i;
            if (acc_rear_ >= 1.0f) {
                const int n = static_cast<int>(acc_rear_);
                acc_rear_ -= static_cast<float>(n);
                float mid[3];
                for (int c = 0; c < 3; ++c) mid[c] = 0.5f * (contact[2][c] + contact[3][c]);
                for (int i = 0; i < n; ++i) spawn(mid, 7);
            }
        }
    }

    // Update (FUN_003778C0): position += velocity, gravity/drag per particle type, then age + 1.
    size_t o = 0;
    for (size_t i = 0; i < p_.size(); ++i) {
        SmokeParticle s = p_[i];
        if (s.age >= s.life) continue;
        for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
        if (s.type == 3) {
            s.vel[1] -= 0.012f;   // ballistic gravity for dirt clods
        } else if (s.type == 5 || s.type == 7) {
            for (int k = 0; k < 3; ++k) s.vel[k] *= 0.975f;
        }
        s.age += 1.0f;
        p_[o++] = s;
    }
    p_.resize(o);
}

}  // namespace game
