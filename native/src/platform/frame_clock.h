#pragma once
#include <cstdint>

// Fixed 60 Hz logic clock. advance() returns how many logic ticks are due for this frame.
// Rendering is not tied to it: the caller renders once per iteration.
class FrameClock {
public:
    static constexpr uint64_t kTickNs = 1000000000ull / 60;  // 16,666,666 ns
    static constexpr uint64_t kMaxFrameNs = 250000000ull;    // after a stall, drop time instead of catching up
    static constexpr int kMaxTicksPerFrame = 4;

    // now_ns from SDL_GetTicksNS(). fixed_step: exactly one tick per call.
    int advance(uint64_t now_ns, bool fixed_step) {
        if (fixed_step) {
            started_ = true;
            return 1;
        }
        if (!started_) {
            started_ = true;
            last_ = now_ns;
            return 0;
        }
        uint64_t dt = now_ns - last_;
        last_ = now_ns;
        if (dt > kMaxFrameNs) dt = kMaxFrameNs;
        accum_ += dt;
        int n = 0;
        while (accum_ >= kTickNs && n < kMaxTicksPerFrame) {
            accum_ -= kTickNs;
            ++n;
        }
        if (accum_ >= kTickNs) accum_ %= kTickNs;
        return n;
    }

private:
    bool started_ = false;
    uint64_t last_ = 0;
    uint64_t accum_ = 0;
};
