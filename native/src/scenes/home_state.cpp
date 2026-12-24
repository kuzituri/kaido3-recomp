#include "scenes/home_state.h"

namespace home {

void HomeTimeline::reset(int64_t first, bool n8, int cursor0, int64_t blink_origin) {
    first_ = first;
    n8_ = n8;
    cur0_ = cursor0;
    moves_.clear();
    origins_.assign(1, blink_origin >= 0 ? blink_origin : first + kUnlock);
    fade_ = -1;
}

int HomeTimeline::step(int cur, int d) const {
    const uint32_t mask = n8_ ? 0xF7u : 0x77u;  // bits of the item mask (TIE-UP SPONSOR, bit 3, is clear)
    int n = cur;
    for (int i = 0; i < 32; ++i) {
        n = (n + d + 32) % 32;
        if ((mask >> n) & 1u) return n;
    }
    return cur;
}

bool HomeTimeline::press(int64_t Lp, Cmd cmd) {
    if (Lp < first_ + kUnlock || fade_ >= 0) return false;
    const int cur = cursor();
    int next = cur;
    switch (cmd) {
    case Cmd::kLeft: next = step(cur, -1); break;
    case Cmd::kRight: next = step(cur, +1); break;
    case Cmd::kCancel: next = n8_ ? 7 : 6; break;  // jumps to END GAME
    case Cmd::kOk:
        if (cur == 0 || shop() || theater() || option()) {
            fade_ = Lp;  // GARAGE, MYSTERIOUS SHOP, OPTION, KAIDO THEATER: 40-frame fade-out, then their screen (other items: nothing)
            return true;
        }
        return false;
    }
    if (next == cur) return false;
    moves_.push_back(Move{Lp, cur, next});
    origins_.push_back(Lp);  // blink phase restarts at c = 0 (home.md 10.4)
    return true;
}

HomeState HomeTimeline::state(int64_t L) const {
    HomeState s;
    s.cursor = cur0_;
    for (const Move& m : moves_) {
        if (m.Lp <= L) {
            s.cursor = m.to;
            s.art_from = m.from;
            s.art_c = L - m.Lp;
        }
    }
    // Blink is not stepped from the OK label on: evaluated at Lp - 1 (home.md 10.7).
    s.blink_L = fade_ >= 0 ? (L < fade_ ? L : fade_ - 1) : L;
    for (int64_t o : origins_) {
        if (o <= s.blink_L && o > s.blink_origin) s.blink_origin = o;
    }
    s.hl_visible = !(fade_ >= 0 && L >= fade_ + 1);
    s.fade_k = (fade_ >= 0 && L >= fade_) ? L - fade_ : -1;
    s.garage = fade_ >= 0 && L >= fade_ + garage_at();
    return s;
}

}  // namespace home
