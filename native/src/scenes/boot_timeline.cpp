#include "scenes/boot_timeline.h"

#include <algorithm>

// TODO(screen A, FORMATS.md section 4a/5): screen A (frames 52-168) is not reconstructed yet. Its
// draw recipe (PSMT4 atlas at tbp 10688-10752, CLUTs at cbp 10656/10660) and its fade formula are
// being solved; until then it is drawn as black (toc_left = toc_right = -1).
// When it lands, fill in the TOC entries and windows here and nothing else changes.
//
// Windows are those of native/tools/compose_boot.py (FADE_IN_START, FADE_OUT_START, COL_LAST):
// the screen is shown on [S, T + 31]; fade-in is S..S+29, static is S+30..T-1, fade-out T..T+30.
const std::array<BootScreen, kBootScreenCount> kBootScreens = {{
    //  id  L   R   S    T    last  colLast
    {'A', -1, -1,  52,  83, 168, -1},  // placeholder: no fade model yet, nothing drawn
    {'B',  1,  2, 180, 241, 272, 271},
    {'C',  3,  4, 272, 333, 364, 363},
    {'D',  5,  6, 365, 486, 517, 517},
    {'E',  7,  8, 518, 639, 670, 670},
    {'F',  9, 10, 671, 792, 823, 822},
}};

int boot_screen_at_frame(int frame) {
    // Reverse order: a later screen wins where windows overlap (compose_boot.py screen_of()).
    for (int i = kBootScreenCount - 1; i >= 0; --i) {
        const BootScreen& s = kBootScreens[i];
        if (frame >= s.first_frame && frame <= s.last_frame) return i;
    }
    return -1;
}

namespace {

// round(128 * n / 30) in integer form, n in 0..30.
int field_m(int n) { return (256 * n + 30) / 60; }

int ceil_half(int d) { return (d + 1) / 2; }  // ceil(d / 2) for d >= 0

}  // namespace

BootModulate boot_modulate(int screen, int frame) {
    if (screen < 0 || screen >= kBootScreenCount) return {0, 0, 0};
    const BootScreen& s = kBootScreens[screen];
    if (frame < s.first_frame || frame > s.last_frame) return {0, 0, 0};

    int n_even = kBootFadeSteps, n_odd = kBootFadeSteps;
    if (frame < s.first_frame + kBootFadeSteps && frame < s.fade_out_start) {
        // Fade-in from S: Q1 = min(30, 2*floor(d/2)+1), Q0 = min(30, 2*ceil(d/2)).
        const int d = frame - s.first_frame;
        const int q1 = std::min(kBootFadeSteps, 2 * (d / 2) + 1);
        const int q0 = std::min(kBootFadeSteps, 2 * ceil_half(d));
        const bool even_is_q1 = (s.first_frame % 2 == 0);
        n_even = even_is_q1 ? q1 : q0;
        n_odd = even_is_q1 ? q0 : q1;
    } else if (frame >= s.fade_out_start) {
        // Fade-out from T: R0 = max(0, 30 - 2*ceil(d/2)), R1 = max(0, 29 - 2*floor(d/2)).
        const int d = frame - s.fade_out_start;
        const int r0 = std::max(0, kBootFadeSteps - 2 * ceil_half(d));
        const int r1 = std::max(0, kBootFadeSteps - 1 - 2 * (d / 2));
        const bool even_is_r0 = (s.fade_out_start % 2 == 1);
        n_even = even_is_r0 ? r0 : r1;
        n_odd = even_is_r0 ? r1 : r0;
    }

    BootModulate m{};
    m.even = field_m(n_even);
    m.odd = field_m(n_odd);
    m.last_col = frame <= s.col_last ? kBootModulateUnfaded : 0;
    return m;
}
