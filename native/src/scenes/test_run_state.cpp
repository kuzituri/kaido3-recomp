#include "scenes/test_run_state.h"

namespace garage {

void TestRunTimeline::enter(int64_t Lp) {
    ev_.clear();
    mv_.clear();
    Ev e;
    e.Lp = Lp;
    e.to = kScreenTiles;
    e.fade = true;
    e.fadein = true;
    e.fade_start = Lp;
    e.first = Lp + kTestFadeLen + kTestBlack;
    ev_.push_back(e);
}

int TestRunTimeline::current_screen() const { return ev_.empty() ? kScreenTune : ev_.back().to; }

int64_t TestRunTimeline::accept_from() const {
    const Ev& e = ev_.back();
    return e.first + kTestInputAfter;
}

int TestRunTimeline::field(Field f, int64_t L) const {
    // Defaults: tile 0, CLOCK WISE, START POSITION row, popup NO (default with shift assist off).
    int v = f == kFieldPopup ? 1 : 0;
    for (const Move& m : mv_) {
        if (m.Lp <= L && m.f == f) v = m.v;
    }
    return v;
}

TestRunTimeline::Outcome TestRunTimeline::press(int64_t Lp, Cmd cmd) {
    if (ev_.empty()) return Outcome::kNone;
    const int cur = current_screen();
    if (cur == kScreenTune || cur == kScreenRace) return Outcome::kNone;
    if (Lp < accept_from()) return Outcome::kNone;
    const int64_t L = Lp;
    switch (cur) {
    case kScreenTiles:
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight) {
            const int t = field(kFieldTile, L);
            const int next = cmd == Cmd::kRight ? (t + 1) % kTestTiles : (t + kTestTiles - 1) % kTestTiles;
            mv_.push_back(Move{Lp, kFieldTile, next});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            // Tile 0 (TEST COURSE) opens state 1; tiles 1..3 do nothing yet (tune_up.md 9: out of scope).
            if (field(kFieldTile, L) != 0) return Outcome::kNone;
            Ev e;
            e.Lp = Lp;
            e.to = kScreenCourse;
            e.first = Lp + kTestEnter1;
            e.exit_at = Lp + kTestExit0;
            ev_.push_back(e);
            return Outcome::kScreen;
        }
        if (cmd == Cmd::kCancel) {
            // State 0 pops to TUNE UP with the 40-frame fade (tune_up.md 9.2 CANCEL).
            Ev e;
            e.Lp = Lp;
            e.to = kScreenTune;
            e.fade = true;
            e.fadein = true;
            e.fade_start = Lp;
            e.first = Lp + kTestFadeLen + kTestBlack;
            ev_.push_back(e);
            return Outcome::kBackToTune;
        }
        return Outcome::kNone;
    case kScreenCourse:
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight) {
            const int d = field(kFieldDir, L);
            mv_.push_back(Move{Lp, kFieldDir, 1 - d});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kUp || cmd == Cmd::kDown) {
            const int s = field(kFieldSel, L);
            mv_.push_back(Move{Lp, kFieldSel, 1 - s});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            Ev e;
            e.Lp = Lp;
            e.to = kScreenPopup;
            e.first = Lp + kTestPopupDelay;
            ev_.push_back(e);
            mv_.push_back(Move{Lp, kFieldPopup, 1});  // the popup opens on NO
            return Outcome::kScreen;
        }
        if (cmd == Cmd::kCancel) {
            Ev e;
            e.Lp = Lp;
            e.to = kScreenTiles;
            e.first = Lp;
            ev_.push_back(e);
            return Outcome::kScreen;
        }
        return Outcome::kNone;
    case kScreenPopup:
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight || cmd == Cmd::kUp || cmd == Cmd::kDown) {
            mv_.push_back(Move{Lp, kFieldPopup, 1 - field(kFieldPopup, L)});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            // The popup answer is the shift assist flag of the race (YES = 0 on the cursor).
            race_.tile = field(kFieldTile, L);
            race_.dir = field(kFieldDir, L);
            race_.weather = 0;
            race_.shift_assist = field(kFieldPopup, L) == 0;
            Ev e;
            e.Lp = Lp;
            e.to = kScreenRace;
            e.fade = true;
            e.fadein = false;
            e.fade_start = Lp;
            e.first = Lp + kTestFadeLen + kTestBlack;
            ev_.push_back(e);
            return Outcome::kRaceRequested;
        }
        if (cmd == Cmd::kCancel) {
            Ev e;
            e.Lp = Lp;
            e.to = kScreenCourse;
            e.first = Lp;
            ev_.push_back(e);
            return Outcome::kScreen;
        }
        return Outcome::kNone;
    }
    return Outcome::kNone;
}

TestRunView TestRunTimeline::view(int64_t L) const {
    TestRunView v;
    if (ev_.empty()) return v;  // TUNE UP path, nothing shown here
    // The last event whose transition has started.
    int idx = -1;
    for (size_t i = 0; i < ev_.size(); ++i) {
        const Ev& e = ev_[i];
        const int64_t t0 = e.fade ? e.fade_start : (e.exit_at > 0 ? e.Lp : e.first);
        if (t0 <= L) idx = static_cast<int>(i);
    }
    const int prev_to = idx > 0 ? ev_[idx - 1].to : kScreenTune;
    const int64_t prev_first = idx > 0 ? ev_[idx - 1].first : 0;
    // Before the first event, the frame is TUNE UP (screen 0x2C) with no overlay.
    if (idx < 0) return v;
    const Ev& e = ev_[idx];
    v.pressed = true;
    v.back_first = ev_.front().first;
    int shown = prev_to;
    int64_t shown_first = prev_first;
    if (e.fade) {
        const int64_t k = L - e.fade_start;
        if (k < kTestFadeLen) {
            v.a128 = static_cast<int>(128 * k / kTestFadeLen);  // previous screen under the fade-out
        } else if (L < e.first) {
            shown = kScreenRace;  // black hold between the fade-out and the new screen
            v.a128 = 128;
        } else {
            shown = e.to;
            shown_first = e.first;
            if (e.fadein) {
                const int64_t c = L - e.first + 1;
                if (c >= 1 && c < kTestFadeInLen - 1) v.a128 = static_cast<int>(128 * (kTestFadeInLen - c) / kTestFadeInLen);
            }
        }
    } else if (L >= e.first) {
        shown = e.to;
        shown_first = e.first;
    } else if (e.exit_at > 0 && L >= e.exit_at) {
        v.exit_c = L - e.exit_at;  // the previous screen (state 0) plays its exit sequence
        v.help_next = L >= e.first - kTestHelpLead;
    }
    // A previous-screen frame during a fade-out must keep the previous screen's own first label.
    if (shown == kScreenRace) {
        v.mode = TestMode::kBlack;
        v.a128 = 128;
        return v;
    }
    v.first = shown_first;
    v.course_first = shown_first;
    if (shown == kScreenPopup) {
        for (int i = idx; i >= 0; --i) {
            if (ev_[i].to == kScreenCourse) { v.course_first = ev_[i].first; break; }
        }
    }
    if (shown == kScreenTune) {
        v.mode = TestMode::kTune;
        return v;
    }
    v.mode = TestMode::kTest;
    v.confirmed = e.fade && e.to == kScreenRace;
    v.screen = shown;
    v.tile = field(kFieldTile, L);
    v.dir = field(kFieldDir, L);
    v.sel = field(kFieldSel, L);
    v.popup = field(kFieldPopup, L);
    // Blink phase: last cursor move on this screen, else the screen's input opening.
    v.blink_origin = shown_first + (shown == kScreenTiles ? kTestInputAfter : shown == kScreenPopup ? kTestInputAfterPopup : kTestInputAfter1);
    for (const Move& m : mv_) {
        if (m.Lp <= L && m.Lp > v.blink_origin) v.blink_origin = m.Lp;
    }
    return v;
}

bool TestRunTimeline::active(int64_t L) const {
    if (ev_.empty()) return false;
    const Ev& e = ev_.back();
    if (e.to == kScreenTune) return L < e.first + kTestFadeInLen;
    return true;
}

int64_t TestRunTimeline::back_first() const {
    if (ev_.empty() || ev_.back().to != kScreenTune) return -1;
    return ev_.back().first;
}

}  // namespace garage
