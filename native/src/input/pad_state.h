#pragma once
// PS2 DualShock 2 pad state for the native port. Same bit layout as the PS2 pad status words and as the
// oracle (PS2Recomp/ps2xRuntime/src/lib/ps2_pad_script.cpp): bit set = pressed.
#include <cstdint>
#include <string>

namespace pad {
constexpr uint16_t kSelect = 0x0001u;
constexpr uint16_t kL3 = 0x0002u;
constexpr uint16_t kR3 = 0x0004u;
constexpr uint16_t kStart = 0x0008u;
constexpr uint16_t kUp = 0x0010u;
constexpr uint16_t kRight = 0x0020u;
constexpr uint16_t kDown = 0x0040u;
constexpr uint16_t kLeft = 0x0080u;
constexpr uint16_t kL2 = 0x0100u;
constexpr uint16_t kR2 = 0x0200u;
constexpr uint16_t kL1 = 0x0400u;
constexpr uint16_t kR1 = 0x0800u;
constexpr uint16_t kTriangle = 0x1000u;
constexpr uint16_t kCircle = 0x2000u;
constexpr uint16_t kCross = 0x4000u;
constexpr uint16_t kSquare = 0x8000u;
}  // namespace pad

// Raw pad values of one sample. `pressed` is what menus use: the stick and the triggers also set their digital bits.
// The analogue values are the DualShock 2 bytes; `dpad` holds only the real d-pad (or keyboard) directions.
struct PadInput {
    uint16_t pressed = 0;
    uint16_t dpad = 0;
    uint8_t lx = 0x7F;      // left stick X, 0 = left, 0x7F = centre, 0xFF = right
    uint8_t ry = 0x7F, rx = 0x7F; // right stick, 0 = left/up, 0x7F = centre, 0xFF = right/down
    uint8_t l2 = 0, r2 = 0; // button pressure, 0xFF = fully pressed
};

// Pad state of one logic tick, as scenes read it (Scene::pad()).
struct PadFrame {
    uint64_t tick = 0;       // logic tick index (the first tick is 0)
    uint16_t pressed = 0;    // buttons held during this tick
    uint16_t triggered = 0;  // pressed in this tick and not in the previous one
    PadInput raw;            // analogue values of this tick
};

// Turns the per-tick pressed mask into a PadFrame. One instance per run.
class PadTracker {
public:
    PadFrame advance(uint64_t tick, const PadInput& raw) {
        const uint16_t pressed = raw.pressed;
        PadFrame f;
        f.tick = tick;
        f.pressed = pressed;
        f.raw = raw;
        f.triggered = static_cast<uint16_t>(pressed & ~previous_);
        previous_ = pressed;
        return f;
    }

private:
    uint16_t previous_ = 0;
};

// Human-readable names of the buttons set in mask, e.g. "start+cross" ("-" when none).
std::string pad_mask_names(uint16_t mask);
