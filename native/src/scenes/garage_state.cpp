#include "scenes/garage_state.h"

namespace garage {

void GarageTimeline::reset(int64_t enter, int cursor0, uint32_t mask) {
    enter_ = enter;
    cur0_ = cursor0;
    mask_ = mask;
    moves_.clear();
    cancel_ = -1;
}

// FUN_001ED560: repeat cur += d (mod 9) until the bit of an enabled item is found; wraps 8 -> 0 and 0 -> 8.
int GarageTimeline::step(int cur, int d) const {
    int n = cur;
    for (int i = 0; i < kItems; ++i) {
        n = (n + d + kItems) % kItems;
        if ((mask_ >> n) & 1u) return n;
    }
    return cur;
}

bool GarageTimeline::press(int64_t Lp, Cmd cmd) {
    if (Lp < enter_ + kInputC || cancel_ >= 0) return false;
    const int cur = cursor();
    switch (cmd) {
    case Cmd::kLeft:
    case Cmd::kRight: {
        const int next = step(cur, cmd == Cmd::kRight ? +1 : -1);
        if (next == cur) return false;
        moves_.push_back(Move{Lp, next});  // blink phase restarts at c = 0 (garage.md 11.5)
        return true;
    }
    case Cmd::kCancel:
        cancel_ = Lp;
        return true;
    case Cmd::kUp:
    case Cmd::kDown:
    case Cmd::kOk:
        return false;  // no-op for now (garage.md 11.3, 11.7: OK is not ported yet)
    }
    return false;
}

GarageState GarageTimeline::state(int64_t L) const {
    GarageState s;
    s.cursor = cur0_;
    if (L < enter_) return s;
    for (const Move& m : moves_) {
        if (m.Lp <= L) s.cursor = m.to;
    }
    s.ui_visible = L >= enter_ + kVisualC;
    // Blink origins: the first visible vsync, then every move. Frozen at the CANCEL press (as HOME, home_state.cpp).
    s.blink_L = (cancel_ >= 0 && L >= cancel_) ? cancel_ - 1 : L;
    if (s.ui_visible) s.blink_origin = enter_ + kVisualC;
    for (const Move& m : moves_) {
        if (m.Lp <= s.blink_L && s.ui_visible && m.Lp > s.blink_origin) s.blink_origin = m.Lp;
    }
    s.fade_k = (cancel_ >= 0 && L >= cancel_) ? L - cancel_ : -1;
    return s;
}

}  // namespace garage
