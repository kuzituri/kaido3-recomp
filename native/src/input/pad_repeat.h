#pragma once
// Repeat of a held direction in the menus of the original (measured in PCSX2_ref).
#include <cstdint>

#include "input/pad_state.h"

class PadRepeat {
public:
    static constexpr int kFirst = 27, kNext = 7;   // ticks until a held direction acts again

    // Buttons that act in this tick: pressed now, or a direction that is held. Call once per tick.
    uint16_t edges(const PadFrame& in) {
        constexpr uint16_t kDirs = pad::kUp | pad::kDown | pad::kLeft | pad::kRight;
        const uint16_t dirs = in.pressed & kDirs;
        uint16_t out = in.triggered;
        if (dirs == 0 || dirs != held_) {
            hold_ = 0;
        } else if (++hold_ >= kFirst && (hold_ - kFirst) % kNext == 0) {
            out |= dirs;
        }
        held_ = dirs;
        return out;
    }
    void reset() { held_ = 0, hold_ = 0; }

private:
    uint16_t held_ = 0;
    int hold_ = 0;
};
