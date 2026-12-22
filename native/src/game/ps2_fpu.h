#pragma once
// Float -> int conversion of the EE FPU (cvt.w.s). The PS2 truncates toward zero. The oracle (PS2Recomp,
// FPU_CVT_W_S in ps2_runtime_macros.h) rounds to nearest instead, which changes the game's results (for example the
// engine torque table index). The native port follows the PS2; KAIDO_ORACLE_ROUNDING=1 reproduces the oracle so that
// the physics can be compared with its traces.
#include <cmath>
#include <cstdlib>

namespace game {

inline bool oracle_rounding() {
    static const bool on = [] {
        const char* e = std::getenv("KAIDO_ORACLE_ROUNDING");
        return e && e[0] == '1';
    }();
    return on;
}

// EE FPU add / sub / mul: the result is chopped toward zero (host floats round to nearest). It matters only where the game
// tests the sign of a value that is mathematically zero. Products of two floats are exact in double.
inline float chop(double d) {
    const float f = static_cast<float>(d);
    if (oracle_rounding()) return f;
    return (std::fabs(static_cast<double>(f)) > std::fabs(d)) ? std::nextafterf(f, 0.0f) : f;
}
inline float ee_mul(float a, float b) { return chop(static_cast<double>(a) * b); }
inline float ee_add(float a, float b) { return chop(static_cast<double>(a) + b); }
inline float ee_sub(float a, float b) { return chop(static_cast<double>(a) - b); }

inline int cvt_w(float f) { return oracle_rounding() ? static_cast<int>(std::nearbyintf(f)) : static_cast<int>(f); }

}  // namespace game
