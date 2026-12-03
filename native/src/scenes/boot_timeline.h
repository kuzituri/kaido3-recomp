#pragma once
// Boot-screen timeline (copyright / logo screens A-F, frames 0-991 at 60 Hz).
// Frame numbers are oracle frame indices (native/docs/FORMATS.md section 5); one logic tick = one frame.
#include <array>

constexpr int kBootScreenCount = 6;
constexpr int kLoadScreenIndex = 0;  // kBootScreens[0] = screen A, drawn by LoadScene (GS-model passes)
constexpr int kBootMovieFrame = 992;  // the opening movie (00_OP.PSS) starts here; not part of this scene
constexpr int kBootFadeSteps = 30;    // fade steps n in 0..30 (FORMATS.md section 4a)
constexpr int kBootModulateUnfaded = 128;  // GS MODULATE factor M for "no change"

// One screen of the timeline. The model is compose_boot.py's (FORMATS.md section 4a): the picture
// pair is drawn at x=0 and x=320 with a GS MODULATE out = min(255, (c*M) >> 7) per interlace field.
struct BootScreen {
    char id;              // 'A'..'F'
    int toc_left;         // BUILD.TOC index of the left 320x448 TIM2 picture; -1 = nothing drawn
    int toc_right;        // BUILD.TOC index of the right picture
    int first_frame;      // fade-in start S (first frame shown, inclusive)
    int fade_out_start;   // fade-out start T
    int last_frame;       // last frame shown (inclusive): T + 31
    int col_last;         // last frame on which column x=639 is drawn unfaded (then black)
};

// The single screen table (FORMATS.md section 4a window table). Screen A is a placeholder: nothing
// is drawn until its recipe is known (see boot_timeline.cpp).
extern const std::array<BootScreen, kBootScreenCount> kBootScreens;

// Index into kBootScreens of the screen shown at `frame`, or -1 for black. Where two windows overlap
// (frame 272: B's last frame and C's first) the later screen wins, as in compose_boot.py.
int boot_screen_at_frame(int frame);

// Modulate factors of one frame: `even` and `odd` are the GS MODULATE factors M (0..128) of the
// even and odd output rows (interlace fields); `last_col` is the factor of column x=639.
struct BootModulate {
    int even;
    int odd;
    int last_col;
};

// The one fade function (compose_boot.py field_steps / field_m / compose). `screen` is an index into
// kBootScreens; returns {0, 0, 0} outside the screen's window.
BootModulate boot_modulate(int screen, int frame);
