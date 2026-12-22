#pragma once
// Controller vibration while driving: strength of the large motor, once per frame (FUN_001BAB50, FUN_003298A0, FUN_001BD9A0). The game
// takes the first cause that applies: a landing, a wall contact, the ground under the wheels. It never uses the small motor.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "game/car_physics.h"

namespace game {

class RaceVibration {
public:
    void reset() { air_frames_ = 0; }

    // Large motor, 0 (off) .. 255. origin: body origin after the step.
    uint8_t step(const CarPhysicsState& st, const ee::V3& origin) {
        const bool grounded = std::any_of(st.wheel_load, st.wheel_load + 4, [](float f) { return f > 0.0f; });
        if (!grounded) ++air_frames_;
        const int landed_after = grounded ? air_frames_ : 0;
        if (grounded) air_frames_ = 0;
        if (landed_after >= 10) return motor(127.0f + 256.0f * static_cast<float>((landed_after - 10) / 10));
        if (st.wall_hit_count > 0) return motor(wall(st, origin));
        return motor(ground(st));
    }

private:
    static uint8_t motor(float strength) { return static_cast<uint8_t>(std::min(std::fabs(strength), 255.0f)); }

    // Newest contact first; the sign (which side of the car was hit) only takes part in the comparison.
    static float wall(const CarPhysicsState& st, const ee::V3& origin) {
        float best = 0.0f;
        for (int i = st.wall_hit_count - 1; i >= 0; --i) {
            const WallHit& h = st.wall_hits[i];
            if (h.impulse <= best) continue;
            const float side = h.normal.z.v * (origin.x.v - h.point.x.v) - h.normal.x.v * (origin.z.v - h.point.z.v);
            best = side < 0.0f ? h.impulse : -h.impulse;
        }
        return 0.4f * best;
    }

    // Rough ground, stronger with the speed up to 100 km/h and weaker again above. The last wheel on such ground decides.
    static float ground(const CarPhysicsState& st) {
        float rough = 0.0f;
        for (const uint8_t kind : st.wheel_kind) {
            if (kind == 8) rough = 0.6f;
            else if (kind == 4) rough = 1.5f;
            else if (kind == 7 || kind == 3) rough = 0.7f;
        }
        const bool grounded = std::any_of(st.wheel_load, st.wheel_load + 4, [](float f) { return f > 0.0f; });
        if (rough == 0.0f || !grounded) return 0.0f;
        const float kmh = 3.6f * st.speed_ms;
        float s = rough * (178.5f * std::min(kmh, 100.0f) / 100.0f);
        if (kmh > 100.0f) s *= 1.0f - 0.4f * ((std::min(kmh, 120.0f) - 100.0f) / 20.0f);
        // The game flips the sign of odd values and drops everything up to 8: the motor pulses while the speed changes.
        if ((static_cast<int>(s) & 1) != 0 || s <= 8.0f) return 0.0f;
        return std::min(s, 178.5f);
    }

    int air_frames_ = 0;   // C+0x18D8
};

}  // namespace game
