#pragma once
#include <cstdint>

// Average frame rate and frame interval over consecutive windows of 0.5 s. Call frame() once per
// rendered frame with SDL_GetTicksNS(). value() is false until the first window has closed.
class FpsCounter {
public:
    static constexpr uint64_t kWindowNs = 500000000ull;

    void frame(uint64_t now_ns) {
        if (!started_) {
            started_ = true;
            window_start_ = now_ns;
            return;
        }
        ++frames_;
        const uint64_t span = now_ns - window_start_;
        if (span < kWindowNs) return;
        // frames_ intervals took span ns: fps = frames / seconds, frame time = span / frames.
        fps_ = static_cast<double>(frames_) * 1e9 / static_cast<double>(span);
        frame_ms_ = static_cast<double>(span) / 1e6 / static_cast<double>(frames_);
        valid_ = true;
        window_start_ = now_ns;
        frames_ = 0;
    }

    bool value() const { return valid_; }
    double fps() const { return fps_; }
    double frame_ms() const { return frame_ms_; }

private:
    bool started_ = false;
    bool valid_ = false;
    uint64_t window_start_ = 0;
    uint64_t frames_ = 0;
    double fps_ = 0.0;
    double frame_ms_ = 0.0;
};
