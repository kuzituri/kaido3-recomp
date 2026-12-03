#include "scenes/boot_timeline.h"

#include <algorithm>

// TODO(screen A, FORMATS.md section 4a/5): screen A (frames 52-168) is not reconstructed yet. Its
// draw recipe (PSMT4 atlas at tbp 10688-10752, CLUTs at cbp 10656/10660) and its fade formula are
// being solved; until then it is drawn as black (toc_left = toc_right = -1, empty fade windows).
// When it lands, fill in the TOC entries and windows here and nothing else changes.
//
// Fade windows and pictures are those of native/tools/compose_boot.py (FADE_IN, STATIC, FADE_OUT,
// FADE_IN_START, FADE_OUT_END). If compose_boot.py's fade model changes, change fade_level() below.
const std::array<BootScreen, kBootScreenCount> kBootScreens = {{
    //  id  L   R   first last  fadeIn   static   fadeOut   inStart outEnd
    {'A', -1, -1,  52, 168,   1, 0,    0, -1,    0, -1,    0.0f, 0.0f},
    {'B',  1,  2, 183, 270, 183, 210, 211, 240, 241, 270, 179.5f, 270.5f},
    {'C',  3,  4, 276, 362, 276, 303, 303, 332, 333, 362, 271.5f, 362.5f},
    {'D',  5,  6, 366, 515, 366, 396, 396, 485, 486, 515, 364.5f, 515.5f},
    {'E',  7,  8, 519, 669, 519, 549, 549, 638, 639, 669, 517.5f, 668.5f},
    {'F',  9, 10, 672, 822, 672, 702, 702, 791, 792, 822, 670.5f, 821.5f},
}};

int boot_screen_at_frame(int frame) {
    for (int i = 0; i < kBootScreenCount; ++i) {
        const BootScreen& s = kBootScreens[i];
        if (frame >= s.first_frame && frame <= s.last_frame) return i;
    }
    return -1;
}

float fade_level(int screen, int frame) {
    if (screen < 0 || screen >= kBootScreenCount) return 0.0f;
    const BootScreen& s = kBootScreens[screen];
    // Same order as compose_boot.py fade_factor(): fade-in, fade-out, static.
    if (frame >= s.fade_in_lo && frame <= s.fade_in_hi) {
        const float k = (static_cast<float>(frame) - s.fade_in_start) / static_cast<float>(kBootFadePeriod);
        return std::clamp(k, 0.0f, 1.0f);
    }
    if (frame >= s.fade_out_lo && frame <= s.fade_out_hi) {
        const float k = (s.fade_out_end - static_cast<float>(frame)) / static_cast<float>(kBootFadePeriod);
        return std::clamp(k, 0.0f, 1.0f);
    }
    if (frame >= s.static_lo && frame <= s.static_hi) return 1.0f;
    return 0.0f;
}
