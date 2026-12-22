#include "game/drive_input.h"

#include <algorithm>
#include <cstring>

#include "formats/car_db.h"

namespace game {
namespace {

// Response curve of one control: 0 below lo, 0.5 at mid, 1 from hi on, linear in between.
struct Curve {
    float lo = 0.0f, mid = 0.5f, hi = 1.0f;
};

enum { kThrottle, kBrake, kAux, kDpad, kStick, kCurves };
constexpr uint32_t kCurveVa[kCurves] = {0x3D5450, 0x3D545C, 0x3D5468, 0x3D5474, 0x3D54A4};
Curve g_curve[kCurves];

float apply(int curve, float x) {
    const Curve& c = g_curve[curve];
    if (x < c.lo) return 0.0f;
    const float y = x < c.mid ? 0.5f * ((x - c.lo) / (c.mid - c.lo)) : 0.5f + 0.5f * ((x - c.mid) / (c.hi - c.mid));
    return std::clamp(y, 0.0f, 1.0f);
}

// Half axis of the stick (FUN_0014BD40): twice the distance from 127, over 255.
float half_axis(int d) { return d > 0 ? std::min(static_cast<float>(2 * d) / 255.0f, 1.0f) : 0.0f; }

}  // namespace

bool load_drive_curves(const IFileSource& game, std::string& err) {
    Curve c[kCurves];
    for (int i = 0; i < kCurves; ++i) {
        uint8_t b[12];
        if (!cardb::elf_read(game, kCurveVa[i], b, sizeof b, err)) return false;
        std::memcpy(&c[i], b, sizeof b);
        if (!(c[i].lo < c[i].mid && c[i].mid < c[i].hi)) {
            err = "drive input: bad response curve";
            return false;
        }
    }
    std::copy(c, c + kCurves, g_curve);
    return true;
}

CarInput drive_input(const PadFrame& pad) {
    const PadInput& r = pad.raw;
    CarInput in;
    in.throttle = apply(kThrottle, r.r2 / 255.0f);
    in.brake = apply(kBrake, r.l2 / 255.0f);
    in.handbrake = apply(kAux, (pad.pressed & pad::kCircle) ? 1.0f : 0.0f);
    in.reverse = (pad.pressed & pad::kL1) != 0;
    // Each side takes the stronger of the d-pad and the stick; the two sides are subtracted.
    const float left = std::max(apply(kDpad, (r.dpad & pad::kLeft) ? 1.0f : 0.0f), apply(kStick, half_axis(127 - r.lx)));
    const float right = std::max(apply(kDpad, (r.dpad & pad::kRight) ? 1.0f : 0.0f), apply(kStick, half_axis(r.lx - 127)));
    // The input struct stores the axis as a byte (0x80 = centre, FUN_001BD620).
    const float axis = std::clamp(right - left, -1.0f, 1.0f);
    const int byte = static_cast<int>(axis / 2.0f * 255.0f + 128.0f);
    const float value = 2.0f * static_cast<float>(byte - (byte > 0x80 ? 0x7F : 0x80)) / 255.0f;
    in.steer = -std::clamp(value, -1.0f, 1.0f);
    return in;
}

}  // namespace game
