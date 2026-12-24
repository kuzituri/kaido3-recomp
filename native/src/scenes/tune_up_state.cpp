#include "scenes/tune_up_state.h"

namespace garage {

void TuneUpTimeline::reset(int64_t build, int cursor0) {
    build_ = build;
    cur0_ = cursor0;
    moves_.clear();
    sub_active_ = false;
    sub_return_ = false;
    sub_row_ = 0;
    sub_from_ = -1;
    sub_exit_from_ = -1;
    sub_blink_ = -1;
    icons_back_at_ = -1;
    popup_from_ = -1;
    popup_out_ = -1;
    popup_msg_ = 0;
    icon_popup_ = false;
}

void TuneUpTimeline::reset_sub(int64_t build, int sub_row) {
    reset(build, 2);
    sub_active_ = true;
    sub_return_ = true;
    sub_row_ = sub_row;
    sub_from_ = build;
    sub_blink_ = build + kTuneSubPlatesIn;
}

void TuneUpTimeline::open_sub_popup(int64_t Lp, uint32_t msg) {
    popup_from_ = Lp;
    popup_out_ = -1;
    popup_msg_ = msg;
    icon_popup_ = false;
}

void TuneUpTimeline::open_icon_popup(int64_t Lp, uint32_t msg) {
    popup_from_ = Lp;
    popup_out_ = -1;
    popup_msg_ = msg;
    icon_popup_ = true;
}

bool TuneUpTimeline::press(int64_t Lp, Cmd cmd) {
    const TuneUpState s = state(Lp);

    if (s.sub_mode == TuneUpSub::kPopup || s.icon_popup) {
        if (popup_out_ >= 0 || Lp < popup_from_ + kTunePopupIn) return false;
        if (cmd == Cmd::kOk || cmd == Cmd::kCancel) {
            popup_out_ = Lp;
            return true;
        }
        return false;
    }

    if (s.sub_mode == TuneUpSub::kEnter || s.sub_mode == TuneUpSub::kExit) return false;

    if (s.sub_mode == TuneUpSub::kMenu) {
        switch (cmd) {
        case Cmd::kUp:
        case Cmd::kDown: {
            const int d = cmd == Cmd::kDown ? 1 : -1;
            sub_row_ = (sub_row_ + d + kTuneSubItems) % kTuneSubItems;
            sub_blink_ = Lp;
            return true;
        }
        case Cmd::kOk:
            return true;   // rows 0, 1, 2 open PARTS LIBRARY (or refusal popup)
        case Cmd::kCancel:
            sub_exit_from_ = Lp;
            icons_back_at_ = Lp + kTuneSubPlatesOut + 1;
            sub_active_ = false;
            sub_return_ = false;
            popup_from_ = popup_out_ = -1;
            return true;
        default:
            return false;
        }
    }

    // Icon row (state 0)
    if (!s.ui_visible) return false;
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
        // Row 0 (SETTING) opens 0x26; row 1 (ROM SETTING) opens 0x25; row 2 opens sub menu (state 1); row 3 (NUMBER PLATE) opens 0x15; row 4 (TEST RUN) opens 0x2A.
        if (cur == 2) {
            sub_active_ = true;
            sub_return_ = false;
            sub_row_ = 0;
            sub_from_ = Lp;
            sub_exit_from_ = -1;
            sub_blink_ = Lp + kTuneSubInputC;
            popup_from_ = popup_out_ = -1;
            return true;
        }
        return cur == 0 || cur == 1 || cur == 3 || cur == kTuneItems - 1;
    case Cmd::kCancel:
        return true;  // the scene returns to GARAGE with the cursor on TUNE UP (garage_scene.cpp)
    default:
        return false;
    }
}

TuneUpState TuneUpTimeline::state(int64_t L) const {
    TuneUpState s;
    s.cursor = cur0_;
    if (L < build_) return s;
    for (const Move& m : moves_) {
        if (m.Lp <= L) s.cursor = m.to;
    }
    s.blink_L = L;
    s.sub_row = sub_row_;
    s.sub_return = sub_return_;
    s.sub_from = sub_from_;
    s.sub_exit_from = sub_exit_from_;
    s.sub_blink = sub_blink_;
    s.popup_from = popup_from_;
    s.popup_out = popup_out_;
    s.popup_msg = popup_msg_;

    if (sub_active_) {
        const int64_t ready = sub_from_ + (sub_return_ ? kTuneSubPlatesIn : kTuneSubInputC);
        if (popup_from_ >= 0 && L >= popup_from_ && (popup_out_ < 0 || L <= popup_out_ + kTunePopupOut)) {
            s.sub_mode = TuneUpSub::kPopup;
        } else if (L < ready) {
            s.sub_mode = TuneUpSub::kEnter;
        } else {
            s.sub_mode = TuneUpSub::kMenu;
        }
        s.ui_visible = false;
        return s;
    }

    if (sub_exit_from_ >= 0 && L >= sub_exit_from_) {
        const int64_t back_end = icons_back_at_ + kTuneInputC;
        if (L < back_end) {
            s.sub_mode = TuneUpSub::kExit;
            s.ui_visible = false;
            return s;
        }
        s.ui_visible = true;
        s.blink_origin = back_end + kTuneBlinkDelay;
        for (const Move& m : moves_) {
            if (m.Lp <= L && m.Lp > s.blink_origin) s.blink_origin = m.Lp;
        }
        return s;
    }

    s.ui_visible = L >= build_ + kTuneInputC;
    if (icon_popup_ && popup_from_ >= 0 && L >= popup_from_ && (popup_out_ < 0 || L <= popup_out_ + kTunePopupOut)) {
        s.icon_popup = true;
    }
    if (s.ui_visible) s.blink_origin = build_ + kTuneInputC + kTuneBlinkDelay;
    for (const Move& m : moves_) {
        if (m.Lp <= L && s.ui_visible && m.Lp > s.blink_origin) s.blink_origin = m.Lp;
    }
    return s;
}

}  // namespace garage
