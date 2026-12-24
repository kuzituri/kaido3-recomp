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

enum { kThrottle, kBrake, kAux, kDpad, kRightUp, kRightDown, kStick, kCurves };
constexpr uint32_t kCurveVa[kCurves] = {0x3D5450, 0x3D545C, 0x3D5468, 0x3D5474, 0x3D5480, 0x3D548C, 0x3D54A4};
Curve g_curve[kCurves];

constexpr uint16_t kSlotBit[16] = {
    pad::kSelect, pad::kStart, pad::kUp, pad::kDown, pad::kLeft, pad::kRight,
    pad::kTriangle, pad::kCircle, pad::kCross, pad::kSquare,
    pad::kL1, pad::kR1, pad::kL2, pad::kR2, pad::kL3, pad::kR3,
};

int curve_of(int fn) {
    switch (fn) {
    case 4:
    case 5: return kDpad;
    case 8: return kThrottle;
    case 9: return kBrake;
    case 13: return kAux;
    case 0x12: return kRightUp;
    case 0x13: return kRightDown;
    case 0x14:
    case 0x15: return kStick;
    default: return -1;
    }
}

float apply(int curve, float x) {
    const Curve& c = g_curve[curve];
    if (x < c.lo) return 0.0f;
    const float y = x < c.mid ? 0.5f * ((x - c.lo) / (c.mid - c.lo)) : 0.5f + 0.5f * ((x - c.mid) / (c.hi - c.mid));
    return std::clamp(y, 0.0f, 1.0f);
}

// Half axis of the stick (FUN_0014BD40): twice the distance from 127, over 255.
float half_axis(int d) { return d > 0 ? std::min(static_cast<float>(2 * d) / 255.0f, 1.0f) : 0.0f; }

// Analogue value of one physical input slot (0..23).
float slot_value(const PadFrame& pad, int slot) {
    const PadInput& r = pad.raw;
    if (slot == 12) return r.l2 / 255.0f;
    if (slot == 13) return r.r2 / 255.0f;
    if (slot >= 2 && slot <= 5) return (r.dpad & kSlotBit[slot]) ? 1.0f : 0.0f;
    if (slot >= 0 && slot < 16) return (pad.pressed & kSlotBit[slot]) ? 1.0f : 0.0f;
    switch (slot) {
    case 16: return half_axis(127 - r.rx);
    case 17: return half_axis(r.rx - 127);
    case 18: return half_axis(127 - r.ry);
    case 19: return half_axis(r.ry - 127);
    case 20: return half_axis(127 - r.lx);
    case 21: return half_axis(r.lx - 127);
    default: return 0.0f;
    }
}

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

bool held(const PadFrame& pad, const DriveSetup& setup, int function) {
    for (int s = 0; s < 16; ++s) {
        if (setup.map.slot[static_cast<size_t>(s)] != function) continue;
        const uint16_t src = (s >= 2 && s <= 5) ? pad.raw.dpad : pad.pressed;
        if ((src & kSlotBit[s]) != 0) return true;
    }
    return false;
}

bool edge(const PadFrame& pad, const DriveSetup& setup, int function) {
    for (int s = 0; s < 16; ++s) {
        if (setup.map.slot[static_cast<size_t>(s)] != function) continue;
        if ((pad.triggered & kSlotBit[s]) != 0) return true;
    }
    return false;
}

CarInput drive_input(const PadFrame& pad, const DriveSetup& setup) {
    const auto raw_fn = [&](int fn) {
        float m = 0.0f;
        for (int s = 0; s < keymap::kSlots; ++s) {
            if (setup.map.slot[static_cast<size_t>(s)] != fn) continue;
            m = std::max(m, slot_value(pad, s));
        }
        return m;
    };
    const auto curved = [&](int fn) {
        const float v = raw_fn(fn);
        const int c = curve_of(fn);
        return c >= 0 ? apply(c, v) : v;
    };
    float thr = curved(8);
    float brk = curved(9);
    float hbrk = curved(13);
    if (setup.right_stick) {
        thr = std::max(thr, curved(0x12));
        brk = std::max(brk, curved(0x13));
    }
    if (!setup.ramp) {
        thr = thr > 0.0f ? 1.0f : 0.0f;
        brk = brk > 0.0f ? 1.0f : 0.0f;
        hbrk = hbrk > 0.0f ? 1.0f : 0.0f;
    }
    CarInput in;
    in.throttle = thr;
    in.brake = brk;
    in.handbrake = hbrk;
    in.no_ramp = !setup.ramp;
    in.reverse = held(pad, setup, 7);
    // Each side takes the stronger of the d-pad and the stick; the two sides are subtracted.
    const float left = std::max(curved(4), curved(0x14));
    const float right = std::max(curved(5), curved(0x15));
    // The input struct stores the axis as a byte (0x80 = centre, FUN_001BD620).
    const float axis = std::clamp(right - left, -1.0f, 1.0f);
    const int byte = static_cast<int>(axis / 2.0f * 255.0f + 128.0f);
    const float value = 2.0f * static_cast<float>(byte - (byte > 0x80 ? 0x7F : 0x80)) / 255.0f;
    in.steer = -std::clamp(value, -1.0f, 1.0f);
    return in;
}

}  // namespace game
