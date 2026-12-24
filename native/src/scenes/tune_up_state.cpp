#include "scenes/tune_up_state.h"

namespace garage {

void TuneUpTimeline::reset(int64_t build, int cursor0) {
    build_ = build;
    cur0_ = cursor0;
    moves_.clear();
}

bool TuneUpTimeline::press(int64_t Lp, Cmd cmd) {
    if (Lp < build_ + kTuneInputC) return false;  // input opens 33 labels after the build
    const int cur = cursor();
    switch (cmd) {
    case Cmd::kLeft:
    case Cmd::kRight: {
        // Row cursor with wrap: 4 -> 0 and 0 -> 4 (oracle).
        const int next = cmd == Cmd::kRight ? (cur + 1) % kTuneItems : (cur + kTuneItems - 1) % kTuneItems;
        moves_.push_back(Move{Lp, next});  // blink phase restarts at the move
        return true;
    }
    case Cmd::kOk:
        // Row 0 (SETTING) opens screen 0x26; row 1 (ROM SETTING) opens screen 0x25; row 4 (TEST RUN) opens screen 0x2A (test_run_state.h).
        return cur == 0 || cur == 1 || cur == kTuneItems - 1;
    case Cmd::kCancel:
        return true;  // the scene returns to GARAGE with the cursor on TUNE UP (garage_scene.cpp)
    }
    return false;
}

TuneUpState TuneUpTimeline::state(int64_t L) const {
    TuneUpState s;
    s.cursor = cur0_;
    if (L < build_) return s;
    for (const Move& m : moves_) {
        if (m.Lp <= L) s.cursor = m.to;
    }
    s.ui_visible = L >= build_ + kTuneInputC;
    s.blink_L = L;
    if (s.ui_visible) s.blink_origin = build_ + kTuneInputC + kTuneBlinkDelay;
    for (const Move& m : moves_) {
        if (m.Lp <= L && s.ui_visible && m.Lp > s.blink_origin) s.blink_origin = m.Lp;
    }
    return s;
}

}  // namespace garage
