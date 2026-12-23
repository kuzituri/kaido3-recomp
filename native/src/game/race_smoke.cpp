#include "game/race_smoke.h"

#include <algorithm>
#include <cmath>

#include "game/race_fx_params.h"

namespace game {
namespace {

constexpr int kDirtLeftMax = 25;   // frames, immediate in FUN_00372F90

const FxDesc& desc_of(uint8_t type) {
    if (type == 20 || type == 21) return race_fx().flame[type - 20];
    return race_fx().type[type < RaceFxParams::kTypes ? type : 0];
}

// After the last key the last value holds.
float curve(const std::vector<FxKey>& k, float age) {
    if (k.empty()) return 0.0f;
    if (age <= k[0].t) return k[0].v;
    for (size_t i = 1; i < k.size(); ++i) {
        if (age <= k[i].t) {
            const float d = k[i].t - k[i - 1].t;
            if (d == 0.0f) return k[i - 1].v;
            return (k[i].v - k[i - 1].v) / d * (age - k[i - 1].t) + k[i - 1].v;
        }
    }
    return k.back().v;
}

}  // namespace

void RaceSmoke::set_course(int course, int weather) {
    dirt_course_ = course == 7 || course == 11;
    wet_ = weather != 0 && weather != 3;
    fine_ = weather == 0;
}

void RaceSmoke::reset(uint32_t seed) {
    rng_ = seed;
    for (float& a : acc_) a = 0.0f;
    for (float& a : acc_leaf_) a = 0.0f;
    for (float& a : acc_petal_) a = 0.0f;
    for (int& n : dirt_left_) n = 0;
    acc_rear_ = 0.0f;
    p_.clear();
}

float RaceSmoke::rnd() {
    rng_ = rng_ * 0x41c64e6du + 0x3039u;
    return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
}

// The game reads the curves before it counts the age up (FUN_003778C0), so a drawn particle has the values of the age before.
// Flames keep the age of the curves (RaceFlame::step).
static float curve_age(const SmokeParticle& s) { return s.type >= 20 ? s.age : std::max(0.0f, s.age - 1.0f); }

float RaceSmoke::size(const SmokeParticle& s) {
    const FxDesc& d = desc_of(s.type);
    return d.size.empty() ? s.scale : curve(d.size, curve_age(s)) * s.scale;
}

float RaceSmoke::alpha(const SmokeParticle& s) {
    const float age = curve_age(s), u = std::min(1.0f, age / std::max(1.0f, s.life));
    return std::max(0.0f, curve(desc_of(s.type).alpha, age) * (1.0f - u * u * u));
}

void RaceSmoke::color(const SmokeParticle& s, uint8_t rgb[3]) {
    const FxDesc& d = desc_of(s.type);
    for (int i = 0; i < 3; ++i) rgb[i] = static_cast<uint8_t>(std::clamp(d.col[i], 0.0f, 255.0f));
}

bool RaceSmoke::opaque(const SmokeParticle& s) { return desc_of(s.type).opaque; }

bool RaceSmoke::additive(const SmokeParticle& s) { return desc_of(s.type).additive; }

bool RaceSmoke::upright(const SmokeParticle& s) { return desc_of(s.type).upright; }

RaceFlame::Particles RaceFlame::off() {
    Particles p;
    for (auto& pipe : p)
        for (SmokeParticle& s : pipe) s.life = 0.0f;
    return p;
}

void RaceFlame::reset(uint32_t seed) {
    rng_ = seed;
    p_ = off();
}

float RaceFlame::rnd() {
    rng_ = rng_ * 0x41c64e6du + 0x3039u;
    return static_cast<float>((rng_ >> 16) & 0x7fff) * 3.051851e-05f;
}

// A new flame replaces the old one. The age kept here is the one the size and alpha curves use (the game counts it up afterwards).
void RaceFlame::step(float scale) {
    if (!race_fx().loaded) return;
    auto spread = [this](float v) { return -v + 2.0f * v * rnd(); };
    for (auto& pipe : p_) {
        for (int k = 0; k < 2; ++k) {
            SmokeParticle& s = pipe[k];
            const FxDesc& d = race_fx().flame[k];
            if (scale > 0.0f) {
                s = SmokeParticle{};
                s.type = static_cast<uint8_t>(20 + k);
                s.life = std::trunc(d.life + spread(d.life_var));
                // Cone around the up axis; FUN_00387848 then turns the upward part to the rear.
                const float th = std::min(std::fabs((d.cone + spread(d.cone_var)) * 0.017453292f), 3.1415927f);
                const float az = rnd() * 6.2831855f - 3.1415927f;
                const float sp = (d.speed + spread(d.speed_var)) * 0.016666668f;
                s.vel[0] = -std::cos(th) * sp;
                s.vel[2] = std::sin(th) * std::cos(az) * sp;
                s.mass = d.mass + spread(d.mass_var);
                const float size = 1.0f + scale / 3.0f;
                s.scale = k == 0 ? size : std::max(1.5f * size, 0.7f);
                s.rot = rnd() * 6.2831855f;
                s.age = 0.0f;
            } else if (s.life > 0.0f && ++s.age >= s.life) {
                s.life = 0.0f;
            }
            if (s.life <= 0.0f) continue;
            const float v = std::sqrt(s.vel[0] * s.vel[0] + s.vel[2] * s.vel[2]);
            const float drag = std::min(v, (0.2f + 0.6f * rnd()) * v / s.mass);
            for (int i = 0; i < 3; ++i) {
                s.vel[i] -= s.vel[i] * drag;
                s.pos[i] += s.vel[i];
            }
        }
    }
}

// FUN_00377960.
void RaceSmoke::spawn(const float pos[3], uint8_t type, float scale) {
    const FxDesc& d = desc_of(type);
    auto spread = [this](float v) { return -v + 2.0f * v * rnd(); };
    SmokeParticle s;
    for (int i = 0; i < 3; ++i) s.pos[i] = pos[i];
    s.type = type;
    s.life = std::trunc(d.life + spread(d.life_var));
    if (d.ring) {
        const float az = rnd() * 6.2831855f - 3.1415927f;
        s.pos[0] += 0.5f * d.box * std::cos(az);
        s.pos[2] += 0.5f * d.box * std::sin(az);
    } else if (d.box > 0.0f) {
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
    s.scale = d.size.empty() ? d.size0 + spread(d.size_var) : scale;
    s.rot = rnd() * 6.2831855f;
    s.spin = 2.0f * std::trunc(spread(d.spin)) * 6.2831855f / 256.0f;
    p_.push_back(s);
}

// Emitter scale: intensity * lerp(lo, 1, random), not below floor_scale.
float RaceSmoke::rnd_scale(float intensity, float lo, float floor_scale) {
    const float a = intensity * (lo + (1.0f - lo) * rnd());
    if (a <= floor_scale) return floor_scale;
    return intensity * (lo + (1.0f - lo) * rnd());
}

void RaceSmoke::step(const float contact[4][3], const float slip[4], const float wheel_omega[4], const bool grounded[4],
                     const uint8_t kind[4]) {
    // Emitters (FUN_00372F90, parameters in race_fx_params.h). slip_n = slip speed above the dead zone, spin_n = wheel spin, both 0..1.
    //   asphalt (kind != 1, 2, 8): rate_base + rate_slip * slip_n while slipping (type 0, pic[13]).
    //   dirt/grass (kind == 8):    dirt_rate * max(slip_n, spin_n) (type 5, pic[6]); the wheel then keeps shedding dust at
    //                              dirt_left_rate for as many frames as it was on the dirt (at most kDirtLeftMax).
    const RaceFxParams& fx = race_fx();
    if (!fx.loaded) return;
    const float dead = fx.slip_min_kmh / 3.6f;
    auto take = [](float& acc, float rate) {
        acc += rate;
        if (acc < 1.0f) return 0;
        const int n = static_cast<int>(acc);
        acc -= static_cast<float>(n);
        return n;
    };
    const uint8_t dust = dirt_course_ ? 5 : 6;
    if (wet_) {
        // FUN_003725F0: intensity = max(slip speed / 10 m/s, wheel spin / 50 rad/s).
        //   road: type 1 (spray). Dirt: type 10 on the courses 7 and 11, otherwise 11, also shed afterwards. Kinds 1 / 2: type 10.
        const uint8_t mud = dirt_course_ ? 10 : 11;
        for (int w = 0; w < 4; ++w) {
            const uint8_t k = kind[w];
            const bool special = k == 1 || k == 2, dirt = k == 8;
            const float slip_n = grounded[w] && slip[w] > fx.w_slip_min_kmh / 3.6f ? std::min(std::fabs(slip[w]), 10.0f) / 10.0f : 0.0f;
            const float inten = std::max(slip_n, std::min(std::fabs(wheel_omega[w]), 50.0f) / 50.0f);
            const auto emit = [&](uint8_t type, float rate, float lo) {
                const int n = take(acc_[w], rate * inten);
                for (int i = 0; i < n; ++i) spawn(contact[w], type, rnd_scale(inten, lo, inten * lo));
                return n;
            };
            if (grounded[w] && dirt) {
                emit(mud, fx.w_dirt_rate, fx.w_dirt_scale);
                if (dirt_left_[w] < kDirtLeftMax) ++dirt_left_[w];
            } else if (grounded[w] && special) {
                emit(10, fx.w_wet_rate, fx.w_wet_scale);
            } else if (grounded[w]) {
                emit(1, fx.w_road_rate, fx.w_road_scale);
            }
            if (dirt_left_[w] > 0 && (!grounded[w] || (!special && !dirt)))
                dirt_left_[w] = std::max(0, dirt_left_[w] - (emit(mud, fx.w_dirt_left_rate, fx.w_dirt_scale) + 1));
        }
    } else {
        float sum = 0.0f;
        for (int w = 0; w < 4; ++w) {
            const uint8_t k = kind[w];
            const float slip_n = (grounded[w] && slip[w] > dead) ? std::min(std::fabs(slip[w]), 15.0f) / 15.0f : 0.0f;
            const float spin_n = std::min(std::fabs(wheel_omega[w]), 120.0f) / 120.0f;
            const float inten = std::max(slip_n, spin_n);
            sum += inten;
            const bool wet = k == 1 || k == 2;
            const bool dirt = k == 8;
            if (grounded[w] && !wet && !dirt && slip_n > 0.0f) {
                const int n = take(acc_[w], fx.rate_base + fx.rate_slip * slip_n);
                for (int i = 0; i < n; ++i) spawn(contact[w], 0, rnd_scale(slip_n, fx.smoke_scale, fx.smoke_scale));
            } else if (grounded[w] && dirt) {
                const int n = take(acc_[w], fx.dirt_rate * inten);
                for (int i = 0; i < n; ++i) spawn(contact[w], dust, rnd_scale(inten, fx.dirt_scale, fx.dirt_scale));
                if (dirt_left_[w] < kDirtLeftMax) ++dirt_left_[w];
            } else if (grounded[w] && wet) {
                const int n = take(acc_[w], fx.wet_rate * inten);
                for (int i = 0; i < n; ++i) spawn(contact[w], 9, rnd_scale(inten, fx.wet_scale, fx.wet_scale));
            }
            if (dirt_left_[w] > 0 && (!grounded[w] || (!wet && !dirt))) {
                const int n = take(acc_[w], fx.dirt_left_rate * inten);
                for (int i = 0; i < n; ++i) spawn(contact[w], dust, rnd_scale(inten, fx.dirt_scale, fx.dirt_scale));
                dirt_left_[w] = std::max(0, dirt_left_[w] - (n + 1));
            }
        }

        // Rear plume (type 8): both rear wheels on the dirt, at a random point between them.
        if (grounded[2] && grounded[3] && kind[2] == 8 && kind[3] == 8) {
            const float mean = sum / 4.0f;
            const int n = take(acc_rear_, 0.8f * fx.dirt_rate * mean);
            for (int i = 0; i < n; ++i) {
                const float t = rnd();
                float mid[3];
                for (int c = 0; c < 3; ++c) mid[c] = contact[3][c] * t + contact[2][c] * (1.0f - t);
                spawn(mid, dirt_course_ ? 8 : 7, rnd_scale(mean, fx.dirt_scale, fx.dirt_rate));
            }
        }
    }

    // Leaves on the road of the courses 2 and 3 (kind 6), petals on the one of 1 and 9 (kind 5), stirred up by the turning wheels.
    if (fine_) {
        const auto stir = [&](int w, uint8_t on, float& acc, float rate, float lo, float hi, uint8_t type, float scale) {
            const float t = (std::min(std::fabs(wheel_omega[w]), hi) - lo) / (hi - lo);
            if (t <= 0.0f || kind[w] != on) return;
            for (int n = take(acc, rate * t); n > 0; --n) spawn(contact[w], type, scale);
        };
        for (int w = 0; w < 4; ++w) {
            stir(w, 6, acc_leaf_[w], fx.leaf_rate, fx.leaf_lo, fx.leaf_hi, 3, 1.0f);
            stir(w, 5, acc_petal_[w], fx.petal_rate, fx.petal_lo, fx.petal_hi, 4, 0.7f);   // size: immediate in FUN_003720A0
        }
    }

    // Update (FUN_003778C0 / FUN_003774E0): lift / mass and quadratic drag, position += velocity, then age + 1.
    size_t o = 0;
    for (size_t i = 0; i < p_.size(); ++i) {
        SmokeParticle s = p_[i];
        if (s.age >= s.life) continue;
        const FxDesc& d = desc_of(s.type);
        const float v = std::sqrt(s.vel[0] * s.vel[0] + s.vel[1] * s.vel[1] + s.vel[2] * s.vel[2]);
        const float lift = d.lift * std::clamp(d.lift_scale / s.mass, 0.0f, 0.05f);
        const float drag = d.drag ? std::min(v, (0.2f + 0.6f * rnd()) * v / s.mass) : 0.0f;
        for (int k = 0; k < 3; ++k) s.vel[k] += d.fall[k] - s.vel[k] * drag;
        s.vel[1] += lift;
        for (int k = 0; k < 3; ++k) s.pos[k] += s.vel[k];
        s.rot += s.spin;
        s.age += 1.0f;
        p_[o++] = s;
    }
    p_.resize(o);
}

}  // namespace game
