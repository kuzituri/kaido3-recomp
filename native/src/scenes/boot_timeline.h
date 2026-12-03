#pragma once
// Boot-screen timeline (copyright / logo screens A-F, frames 0-991 at 60 Hz).
// Frame numbers are oracle frame indices (native/docs/FORMATS.md section 5); one logic tick = one frame.
#include <array>

constexpr int kBootScreenCount = 6;
constexpr int kBootMovieFrame = 992;  // the opening movie (00_OP.PSS) starts here; not part of this scene
constexpr int kBootFadePeriod = 30;   // frames per fade ramp (FORMATS.md section 4a)

// One screen of the timeline. The model is compose_boot.py's: the picture pair is drawn at x=0 and
// x=320 and scaled by k(f) in the fade windows (linear ramp), 1 in the static window, 0 elsewhere.
struct BootScreen {
    char id;              // 'A'..'F'
    int toc_left;         // BUILD.TOC index of the left 320x448 TIM2 picture; -1 = nothing drawn
    int toc_right;        // BUILD.TOC index of the right picture
    int first_frame;      // first frame the screen is shown (inclusive)
    int last_frame;       // last frame the screen is shown (inclusive)
    int fade_in_lo, fade_in_hi;    // inclusive frame windows of the model; empty (lo > hi) = none
    int static_lo, static_hi;
    int fade_out_lo, fade_out_hi;
    float fade_in_start;  // k = (f - fade_in_start) / kBootFadePeriod in the fade-in window
    float fade_out_end;   // k = (fade_out_end - f) / kBootFadePeriod in the fade-out window
};

// The single screen table: frame ranges, TOC entries and fade parameters (fitted, FORMATS.md 4a).
// Screen A is a placeholder: nothing is drawn until its recipe is known (see boot_timeline.cpp).
extern const std::array<BootScreen, kBootScreenCount> kBootScreens;

// Index into kBootScreens of the screen shown at `frame`, or -1 for black.
int boot_screen_at_frame(int frame);

// The one fade function: brightness multiplier k in [0, 1] applied to every colour of the screen
// `screen` (an index into kBootScreens) at `frame`. Returns 0 outside the screen's windows.
float fade_level(int screen, int frame);
