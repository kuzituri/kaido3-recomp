#include "scenes/mode_select_submenu.h"

#include <cstdint>
#include <limits>

namespace modesel {

namespace {
int64_t open0_of(int64_t op_L) { return op_L + kSubOutDelay + kSubPopLen + kSubOpenGap; }
int64_t ready_of(int64_t op_L) { return open0_of(op_L) + kSubOpenLen + kSubTextDelay; }
}  // namespace

int sub_fade_alpha(int64_t k) {
    if (k < 0) return 0;
    if (k >= kSubFadeLen) return 128;
    return static_cast<int>(128 * k / kSubFadeLen);
}

const SubmenuState::Ev* SubmenuState::last(Kind kind, int64_t L) const {
    const Ev* out = nullptr;
    for (const Ev& e : ev_)
        if (e.kind == kind && L >= e.L) out = &e;
    return out;
}

int SubmenuState::step_cursor(int cur, int d) const {
    // Prev / next over the enabled items with wrap-around (GUESS: wrap; FUN_00216270 / FUN_00216370 follow the mask).
    for (int i = 0; i < items_; ++i) {
        cur = ((cur + d) % items_ + items_) % items_;
        if ((mask_ >> cur) & 1u) return cur;
    }
    return cur;
}

bool SubmenuState::key(SubKey k, int64_t L) {
    if (L < lock_until_) return false;
    switch (state_) {
    case 0:
        if (k != SubKey::kOk) return false;
        state_ = 1;
        cur_ = (mask_ & 1u) != 0 ? 0 : 1;
        ev_.push_back(Ev{kOpen, L, cur_, 0});
        lock_until_ = open0_of(L) + kSubOpenLen + 1;  // open sequence + 1 (GUESS from home.md 2.3)
        return true;
    case 1:
        if (k == SubKey::kUp || k == SubKey::kDown) {
            cur_ = step_cursor(cur_, k == SubKey::kDown ? +1 : -1);
            ev_.push_back(Ev{kMove, L, cur_, 0});
            return true;
        }
        if (k == SubKey::kCancel) {
            const int64_t reenter = L + kSubCloseLen + kSubOpenGap;
            ev_.push_back(Ev{kClose, L, 0, reenter});
            state_ = 0;
            lock_until_ = reenter + kSubCancelLock;
            return true;
        }
        if (k == SubKey::kOk) {
            ev_.push_back(Ev{kSelect, L, cur_, 0});
            state_ = 2;
            lock_until_ = std::numeric_limits<int64_t>::max();
            return true;
        }
        return false;
    default:
        return false;  // item selected: the fade runs, input stays locked
    }
}

SubView SubmenuState::view(int64_t L) const {
    SubView v;
    v.items = items_;
    v.mask = mask_;
    const Ev* op = last(kOpen, L);
    if (!op) return v;  // icon row only
    const Ev* sel = last(kSelect, L);
    if (sel) {
        v.selected = true;
        v.sel_L = sel->L;
    }
    const Ev* cl = last(kClose, L);
    if (cl && cl->L > op->L) {
        if (L >= cl->aux) {  // state 0 re-entered: sequence 4 replays on the icon row
            v.reenter = true;
            v.reenter_L = cl->aux;
            return v;
        }
        // closing (sequence 6): texts hidden, no gold, open sequence held at its end
        v.state1 = true;
        v.c_open = kSubOpenLen + 1;
        v.c_close = static_cast<int>(L - cl->L);
        v.c_pop = kSubPopLen + 1;
        v.hl_hide = L >= op->L + kSubHlHide;
        return v;
    }
    v.state1 = true;
    v.c_pop = static_cast<int>(L - (op->L + kSubOutDelay));
    v.c_open = static_cast<int>(L - open0_of(op->L));
    v.hl_hide = L >= op->L + kSubHlHide;
    v.text = L >= ready_of(op->L);
    int cursor = op->cursor;
    int64_t blink0 = ready_of(op->L);
    const Ev* mv = last(kMove, L);
    if (mv && mv->L > op->L) {
        cursor = mv->cursor;
        blink0 = mv->L;
    }
    const bool hidden = sel && L >= sel->L + kSubSelHide;
    v.cursor = cursor;
    v.blink0 = blink0;
    v.blink_on = !hidden;
    return v;
}

}  // namespace modesel
