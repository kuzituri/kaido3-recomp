#include "scenes/home_state.h"

#include "input/pad_state.h"

namespace home {

void HomeTimeline::reset(int64_t first, bool n8, int cursor0, int64_t blink_origin, bool night, bool no_car) {
    first_ = first;
    n8_ = n8;
    night_ = night;
    no_car_ = no_car;
    cur0_ = cursor0;
    moves_.clear();
    origins_.assign(1, blink_origin >= 0 ? blink_origin : first + kUnlock);
    fade_ = -1;
}

uint32_t HomeTimeline::enable_mask() const {
    if (!night_ && no_car_) return n8_ ? 0xA2u : 0x62u;  // no car yet: only SHOP, OPTION, END GAME
    return night_ ? (n8_ ? 0xF7u : 0x77u) : (n8_ ? 0xFFu : 0x7Fu);  // night clears bit 3 (TIE-UP SPONSOR)
}

int HomeTimeline::step(int cur, int d) const {
    const uint32_t mask = enable_mask();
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
        if (cur == 0 || shop() || day_shop() || go_pass() || tie_up() || day_switch() || theater() || option()) {
            fade_ = Lp;  // GARAGE, MYSTERIOUS SHOP, SHOP, GO PASS, TIE-UP SPONSOR, GO NIGHT TIME, OPTION, KAIDO THEATER: 40-frame fade-out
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

void EndGamePopup::reset(int64_t in_len, int64_t out_len) {
    *this = EndGamePopup{};
    ask_in = in_len;
    ask_out = out_len;
}

void EndGamePopup::open(int64_t L) {
    const int64_t in_len = ask_in;
    const int64_t out_len = ask_out;
    reset(in_len, out_len);
    state = State::kAsk1;
    cursor = 1;  // Q1 opens with the cursor on NO
    dlg_from = L;
    blink_from = L + ask_in;
}

bool EndGamePopup::update(int64_t L) {
    if (dlg_out < 0 || L <= dlg_out + ask_out) return false;
    dlg_out = -1;
    if (dlg_next == State::kNone) {
        state = State::kNone;
        dlg_from = -1;
        return true;
    }
    state = dlg_next;
    cursor = next_cursor;
    dlg_from = L;
    blink_from = L + ask_in;
    return false;
}

EndGamePopup::Event EndGamePopup::tick(int64_t L, uint16_t edges) {
    if (!steady(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool ud = pressed(pad::kUp) || pressed(pad::kDown);
    if (ud) {
        cursor ^= 1;
        blink_from = L;
        return Event::kMove;
    }
    if (state == State::kAsk1) {
        if (ok) {
            dlg_out = L;
            if (cursor == 0) {
                dlg_next = State::kAsk2;
                next_cursor = 0;  // Q2 opens with the cursor on YES
            } else {
                dlg_next = State::kNone;
            }
            return Event::kOk;
        }
        if (cancel) {
            // CANCEL only moves the cursor to NO and stays in Q1.
            if (cursor != 1) blink_from = L;
            cursor = 1;
            return Event::kCancel;
        }
        return Event::kNone;
    }
    // State::kAsk2 ("save?")
    if (ok) {
        save = (cursor == 0);
        leave_at = L;  // Q2 YES: 40-label fade to save screen; Q2 NO: 40-label fade to mode select
        return Event::kOk;
    }
    if (cancel) {
        dlg_out = L;
        dlg_next = State::kAsk1;
        next_cursor = 0;  // Q2 CANCEL reopens Q1 with the cursor on YES (night scr+0x104 was cleared entering Q2)
        return Event::kCancel;
    }
    return Event::kNone;
}

}  // namespace home
