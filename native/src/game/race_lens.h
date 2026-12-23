#pragma once
// Rain drops on the lens in the view from the driver's seat (FUN_003835C0, FUN_003833F0, FUN_00382E40, FUN_00382BC0).
// Positions are pixels from the middle of the 640 x 448 picture, y down. One step per 1/60 s. Spec: native/docs/scenes/race_view.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace game {

struct LensDrop {
    enum : uint8_t { kRest = 0, kRun = 1, kFade = 2 };
    bool on = false;
    uint8_t state = kRest;
    uint8_t phase = 0;     // direction of travel, 1/16 turns
    uint32_t age = 0;
    float radius = 0.0f;
    float pos[2] = {0.0f, 0.0f};
    float vel[2] = {0.0f, 0.0f};

    float drawn_radius() const {
        if (state == kFade) return radius;
        if (age < 5) return radius * static_cast<float>(age) * 0.2f;
        return state == kRun ? radius * (1.0f - std::min(std::hypot(vel[0], vel[1]), 200.0f) * 0.003f) : radius;
    }
    float alpha() const { return state == kFade ? std::max(0.0f, 1.0f - static_cast<float>(age) * 0.06666667f) : 1.0f; }
};

class RaceLens {
public:
    using Drops = std::array<LensDrop, 50>;
    static constexpr float kTurn = 0.3926991f;   // 1/16 turn

    void reset(int weather) {
        n_ = weather == 1 ? 30 : weather == 4 ? 50 : 0;
        drops_ = {};
        odd_ = false;
        for (int i = 0; i < n_; ++i) spawn(drops_[static_cast<size_t>(i)]);
    }
    const Drops& drops() const { return drops_; }

    // v_ahead, v_side: velocity of the car in its own frame (m/s). The wind pushes the drops away from a point below (driving
    // forwards) or above the picture.
    void step(float v_ahead, float v_side, float speed_kmh) {
        if (n_ == 0) return;
        for (int i = 0; i < n_; ++i) {
            if (drops_[static_cast<size_t>(i)].on) continue;
            spawn(drops_[static_cast<size_t>(i)]);   // one per step
            break;
        }
        for (int i = 0; i < n_; ++i) {
            LensDrop& d = drops_[static_cast<size_t>(i)];
            if (!d.on) continue;
            if (d.state == LensDrop::kRest && d.age > 60) {
                if (rnd() < 0.003f) {
                    d.state = LensDrop::kFade;
                    d.age = 0;
                }
            } else if (d.state == LensDrop::kFade && d.age > 14) {
                d.on = false;
                continue;
            }
            if (std::fabs(d.pos[1]) > 284.0f || std::fabs(d.pos[0]) > 380.0f) {
                d.on = false;
                continue;
            }
            if (((i & 1) != 0) == odd_) merge(i);
            if (d.on && ++d.age > 5)
                for (int k = 0; k < 2; ++k) d.pos[k] += 0.03f * d.vel[k];
        }
        const float from[2] = {v_side * 40.0f, v_ahead < 0.0f ? -600.0f : 600.0f};
        for (LensDrop& d : drops_)
            if (d.on && d.age > 5) push(d, from, speed_kmh / 20.0f);
        odd_ = !odd_;
    }

private:
    float rnd() {   // FUN_00141480 / 32768
        rng_ = rng_ * 0x41c64e6du + 0x3039u;
        return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
    }
    void spawn(LensDrop& d) {
        d = {};
        d.on = true;
        d.pos[0] = (rnd() - 0.5f) * 640.0f;
        d.pos[1] = (rnd() - 0.5f) * 448.0f;
        d.radius = (rnd() * 0.6f + 0.8f) * 3.0f;
        d.phase = static_cast<uint8_t>(static_cast<int>(rnd() * 32768.0f) & 15);
    }
    // A drop that touches a later one flows into it.
    void merge(int i) {
        LensDrop& a = drops_[static_cast<size_t>(i)];
        for (int j = i + 1; j < n_; ++j) {
            LensDrop& b = drops_[static_cast<size_t>(j)];
            if (!b.on) continue;
            const float dx = a.pos[0] - b.pos[0], dy = a.pos[1] - b.pos[1], r2 = a.radius * a.radius + b.radius * b.radius;
            if (dx * dx + dy * dy >= r2 * 1.5f) continue;
            for (int k = 0; k < 2; ++k) {
                b.pos[k] = 0.5f * (a.pos[k] + b.pos[k]);
                b.vel[k] = 0.5f * (a.vel[k] + b.vel[k]);
            }
            b.radius = std::min(std::sqrt(r2), 8.0f);
            if (a.state == LensDrop::kRun) b.state = LensDrop::kRun;
            a.on = false;
            return;
        }
    }
    static void push(LensDrop& d, const float from[2], float wind) {
        if (d.state == LensDrop::kFade) return;
        const float dx = d.pos[0] - from[0], dy = d.pos[1] - from[1], len = std::hypot(dx, dy);
        const float f[2] = {dx / len * wind, dy / len * wind + d.radius * 0.12f};
        if (d.state == LensDrop::kRest) {
            d.vel[0] = d.vel[1] = 0.0f;
            if (f[0] * f[0] + f[1] * f[1] > 0.64000005f) d.state = LensDrop::kRun;
            return;
        }
        for (int k = 0; k < 2; ++k) d.vel[k] += f[k];
        const float v = std::hypot(d.vel[0], d.vel[1]);
        if (v * v < 0.25f) {
            d.vel[0] = d.vel[1] = 0.0f;
            d.state = LensDrop::kRest;
            return;
        }
        const float n[2] = {d.vel[0] / v, d.vel[1] / v};
        d.phase = 0;
        for (int k = 0; k < 16; ++k) {
            if (n[0] * std::sin(kTurn * static_cast<float>(k)) + n[1] * std::cos(kTurn * static_cast<float>(k)) > 0.9f) {
                d.phase = static_cast<uint8_t>(k);
                break;
            }
        }
        for (int k = 0; k < 2; ++k) d.vel[k] -= 0.5f * n[k];
    }

    Drops drops_{};
    int n_ = 0;
    bool odd_ = false;
    uint32_t rng_ = 0x1D2B7u;
};

}  // namespace game
