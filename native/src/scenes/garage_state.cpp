#include "scenes/garage_state.h"

namespace garage {

void GarageTimeline::reset(int64_t enter, int cursor0, uint32_t mask) {
    enter_ = enter;
    cur0_ = cursor0;
    mask_ = mask;
    moves_.clear();
    cancel_ = -1;
    ok_ = -1;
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
    if (Lp < enter_ + kInputC || cancel_ >= 0 || ok_ >= 0) return false;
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
    case Cmd::kOk:
        if (cursor() != kPlayersCarItem && cursor() != kTuneUpItem && cursor() != kDollItem && !opens_info(cursor())) return false;   // the other items are not ported yet
        ok_ = Lp;
        return true;
    case Cmd::kUp:
    case Cmd::kDown:
        return false;  // no-op for now (garage.md 11.3)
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
    const int64_t freeze = ok_ >= 0 ? ok_ : cancel_;  // the OK exit freezes the highlight as CANCEL does (garage.md 11.5)
    s.blink_L = (freeze >= 0 && L >= freeze) ? freeze - 1 : L;
    s.ok_label = (ok_ >= 0 && L >= ok_) ? ok_ : -1;
    if (s.ui_visible) s.blink_origin = enter_ + kVisualC;
    for (const Move& m : moves_) {
        if (m.Lp <= s.blink_L && s.ui_visible && m.Lp > s.blink_origin) s.blink_origin = m.Lp;
    }
    const int64_t fade = ok_ >= 0 && opens_info(cursor()) ? ok_ : cancel_;
    s.fade_k = (fade >= 0 && L >= fade) ? L - fade : -1;
    if (fade == ok_) s.ok_label = -1;   // no exit animation
    if (fade >= 0 && fade == ok_ && L > ok_) s.blink_origin = -1;   // the highlight goes at once
    return s;
}

}  // namespace garage
