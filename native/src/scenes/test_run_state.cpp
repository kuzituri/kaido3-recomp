#include "scenes/test_run_state.h"

#include <algorithm>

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
    e.first = Lp + kTestFadeLen + test_black();
    ev_.push_back(e);
}

void TestRunTimeline::after_race(int64_t Lp, int64_t first) {
    enter(Lp - 2 * kTestFadeLen);   // its fade-out is over also in the pictures that come late
    ev_.back().first = first;
}

int TestRunTimeline::current_screen() const { return ev_.empty() ? kScreenTune : ev_.back().to; }

int64_t TestRunTimeline::accept_from() const {
    const Ev& e = ev_.back();
    if (e.back && is_option_page(e.to)) return e.first;
    if (e.to == kScreenOption || e.to == kScreenGymkhana) return e.first + kTestInputAfterOption;
    if (e.to != kScreenList) return e.first + kTestInputAfter;
    int64_t at = e.first + (e.back ? kTestInputAfterListBack : kTestInputAfterList);
    for (const Move& m : mv_)
        if ((m.f == kFieldLong || m.f == kFieldShort) && m.Lp >= e.first) at = std::max(at, m.Lp + kTestListMove);
    return at;
}

int TestRunTimeline::base_screen(size_t before) const {
    for (size_t i = before; i-- > 0;)
        if (is_option_page(ev_[i].to)) return ev_[i].to;
    return kScreenCourse;
}

TestRunTimeline::Outcome TestRunTimeline::open(int64_t Lp, int to, int64_t first, bool fade, int64_t exit_at) {
    Ev e;
    e.Lp = Lp;
    e.to = to;
    e.fade = e.fadein = fade;
    e.fade_start = Lp;
    e.first = first;
    e.exit_at = exit_at;
    ev_.push_back(e);
    return Outcome::kScreen;
}

TestRunTimeline::Outcome TestRunTimeline::back(int64_t Lp, int to, int64_t exit_len) {
    open(Lp, to, Lp + exit_len, false, Lp);
    ev_.back().back = true;
    return Outcome::kScreen;
}

int TestRunTimeline::step_course(bool sh, int at, int step) const {
    const uint32_t open = sh ? courses_ >> kListLong & 0xFFu : courses_ & 0x7FFu;
    const int n = sh ? kListCourses - kListLong : kListLong;
    if (open == 0 || (step == 0 && (open >> at & 1u))) return at;
    const int d = step < 0 ? n - 1 : 1;
    do at = (at + d) % n;
    while (!(open >> at & 1u));
    return at;
}

int64_t TestRunTimeline::entry_first(size_t i) const {
    const int to = ev_[i].to;
    if (is_option_page(to))
        while (i > 0 && (ev_[i].to != to || ev_[i].back)) --i;
    return ev_[i].first;
}

int TestRunTimeline::field(Field f, int64_t L) const {
    // Defaults: tile 0, CLOCK WISE, START POSITION row, popup NO (default with shift assist off).
    int v = f == kFieldPopup ? 1 : f == kFieldLong || f == kFieldShort ? step_course(f == kFieldShort, 0, 0) : 0;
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
            int next = t;
            do next = (next + (cmd == Cmd::kRight ? 1 : kTestTiles - 1)) % kTestTiles;
            while (!tile_open(next));
            mv_.push_back(Move{Lp, kFieldTile, next});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            // Tile 0 (TEST COURSE) opens state 1, tiles 1 / 2 the course list, tile 3 (GYMKHANA) state 6.
            const int tile = field(kFieldTile, L);
            for (Field f : {kFieldDir, kFieldSel, kFieldWeather, kFieldNight}) mv_.push_back(Move{Lp, f, 0});
            if (is_long(tile) || is_short(tile)) return open(Lp, kScreenList, Lp + kTestFadeLen + test_black(), true, 0);
            Ev e;
            e.Lp = Lp;
            e.to = tile == kTileGymkhana ? kScreenGymkhana : kScreenCourse;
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
            e.first = Lp + kTestFadeLen + test_black();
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
            return back(Lp, kScreenTiles, kTestPageExit);
        }
        return Outcome::kNone;
    case kScreenList: {
        const bool sh = is_short(field(kFieldTile, L));
        const Field f = sh ? kFieldShort : kFieldLong;
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight) {
            const int step = cmd == Cmd::kRight ? 1 : -1, at = field(f, L), next = step_course(sh, at, step);
            if (next == at) return Outcome::kNone;
            mv_.push_back(Move{Lp, f, next, step});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            mv_.push_back(Move{Lp, kFieldSel, 0});
            if (sh) {
                mv_.push_back(Move{Lp, kFieldWeather, 0});
                mv_.push_back(Move{Lp, kFieldNight, 0});
            }
            return open(Lp, kScreenOption, Lp, false, 0);   // PCSX2_ref: at once, without the exit sequences of the list
        }
        if (cmd == Cmd::kCancel) return open(Lp, kScreenTiles, Lp + kTestFadeLen + test_black(), true, 0);
        return Outcome::kNone;
    }
    case kScreenOption: {
        if (cmd == Cmd::kUp || cmd == Cmd::kDown) {
            mv_.push_back(Move{Lp, kFieldSel, (field(kFieldSel, L) + (cmd == Cmd::kDown ? 1 : 2)) % 3});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight) {
            // The SHORT COURSE has one weather and one time.
            const int s = field(kFieldSel, L);
            const Field f = s == 0 ? kFieldDir : s == 1 ? kFieldWeather : kFieldNight;
            const int n = s == 0 ? 2 : is_short(field(kFieldTile, L)) ? 1 : s == 1 ? 4 : 2;
            if (n == 1) return Outcome::kNone;
            mv_.push_back(Move{Lp, f, (field(f, L) + (cmd == Cmd::kRight ? 1 : n - 1)) % n});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            mv_.push_back(Move{Lp, kFieldPopup, 1});
            return open(Lp, kScreenPopup, Lp + kTestPopupDelay, false, 0);
        }
        if (cmd == Cmd::kCancel) return back(Lp, kScreenList, kTestPageExit);
        return Outcome::kNone;
    }
    case kScreenGymkhana: {
        const int s = field(kFieldSel, L);
        if (cmd == Cmd::kUp || cmd == Cmd::kDown) {
            mv_.push_back(Move{Lp, kFieldSel, 1 - s});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight) {
            if (s != 0) return Outcome::kNone;   // DAYTIME only
            const int n = kGymkhanaWeathers;
            mv_.push_back(Move{Lp, kFieldWeather, (field(kFieldWeather, L) + (cmd == Cmd::kRight ? 1 : n - 1)) % n});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            mv_.push_back(Move{Lp, kFieldPopup, 1});
            return open(Lp, kScreenPopup, Lp + kTestPopupDelay, false, 0);
        }
        if (cmd == Cmd::kCancel) return back(Lp, kScreenTiles, kTestPageExit);
        return Outcome::kNone;
    }
    case kScreenPopup:
        if (cmd == Cmd::kLeft || cmd == Cmd::kRight || cmd == Cmd::kUp || cmd == Cmd::kDown) {
            mv_.push_back(Move{Lp, kFieldPopup, 1 - field(kFieldPopup, L)});
            return Outcome::kMoved;
        }
        if (cmd == Cmd::kOk) {
            // The popup answer is the shift assist flag of the race (YES = 0 on the cursor).
            race_.tile = field(kFieldTile, L);
            race_.dir = field(kFieldDir, L);
            race_.weather = field(kFieldWeather, L);
            race_.night = field(kFieldNight, L);
            race_.list = is_short(race_.tile) ? kListLong + field(kFieldShort, L) : field(kFieldLong, L);
            race_.shift_assist = field(kFieldPopup, L) == 0;
            Ev e;
            e.Lp = Lp;
            e.to = kScreenRace;
            e.fade = true;
            e.fadein = false;
            e.fade_start = Lp;
            e.first = Lp + kTestFadeLen + test_black();
            ev_.push_back(e);
            return Outcome::kRaceRequested;
        }
        if (cmd == Cmd::kCancel) {
            return back(Lp, base_screen(ev_.size()), kTestPopupExit);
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
    const int64_t prev_first = idx > 0 ? entry_first(static_cast<size_t>(idx) - 1) : 0;
    // Before the first event, the frame is TUNE UP (screen 0x2C) with no overlay.
    if (idx < 0) return v;
    const Ev& e = ev_[idx];
    v.pressed = true;
    v.back_first = ev_.front().first;
    int shown = prev_to;
    int at = idx - 1;   // event of the shown screen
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
            at = idx;
            if (e.fadein) {
                const int64_t c = L - e.first + 1;
                if (c >= 1 && c < kTestFadeInLen - 1) v.a128 = static_cast<int>(128 * (kTestFadeInLen - c) / kTestFadeInLen);
            }
        }
    } else if (L >= e.first) {
        shown = e.to;
        shown_first = entry_first(static_cast<size_t>(idx));
        at = idx;
    } else if (e.exit_at > 0 && L >= e.exit_at) {
        v.exit_c = L - e.exit_at;  // the previous screen plays its exit sequence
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
        for (int i = at; i >= 0; --i) {
            if (is_option_page(ev_[i].to)) { v.course_first = entry_first(static_cast<size_t>(i)); v.base = ev_[i].to; break; }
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
    v.weather = field(kFieldWeather, L);
    v.night = field(kFieldNight, L);
    const Field lf = is_short(v.tile) ? kFieldShort : kFieldLong;
    const int off = is_short(v.tile) ? kListLong : 0;
    v.list = v.list_prev = off + field(lf, L);
    const uint32_t open = courses_ & 0x7F800u;
    v.list_single = is_short(v.tile) && (open & (open - 1u)) == 0;
    v.short_open = tile_open(2);
    for (const Move& m : mv_) {
        if (m.f != lf || m.Lp > L || m.Lp < shown_first) continue;
        v.list_prev = off + field(lf, m.Lp - 1);
        v.list_step = m.step;
        v.list_move = m.Lp;
    }
    for (int i = idx; i >= 0; --i)
        if (ev_[i].to == kScreenList && ev_[i].fade && ev_[i].first <= L) { v.list_first = ev_[i].first; break; }
    // The tiles' backdrop starts again after the list.
    for (int i = idx; i >= 0; --i)
        if (ev_[i].to == kScreenTiles && ev_[i].fade && ev_[i].first <= L) { v.back_first = ev_[i].first; break; }
    v.leaving = e.fade && at == idx - 1;
    // The row pulse starts again when the cursor changes rows and stands still while the popup is up.
    if (v.course_first >= 0 && (is_option_page(shown) || shown == kScreenPopup)) {
        const int64_t start = v.course_first + ((shown == kScreenPopup ? v.base : shown) == kScreenCourse ? kTestPulse1 : kTestPulseOption);
        int64_t from = start;
        for (const Move& m : mv_)
            if (m.f == kFieldSel && m.Lp <= L && m.Lp >= v.course_first + 1) from = std::max(from, m.Lp);
        int64_t held = 0;
        for (int i = 0; i <= idx; ++i) {
            if (ev_[i].to != kScreenPopup || ev_[i].Lp < from) continue;
            const int64_t end = i + 1 <= idx && ev_[i + 1].back ? std::min(L, ev_[i + 1].first) : L;
            held += end - ev_[i].Lp;
        }
        v.pulse = L >= from ? L - from - held : -1;
    }
    // Blink phase: last cursor move on this screen, else the screen's input opening.
    v.back = at >= 0 && ev_[at].back;
    v.blink_origin = v.back && is_option_page(shown) ? ev_[at].first : shown_first + (shown == kScreenTiles ? kTestInputAfter : shown == kScreenPopup ? kTestInputAfterPopup :
                                    shown == kScreenList ? (v.back ? kTestInputAfterListBack : kTestInputAfterList) : shown == kScreenOption || shown == kScreenGymkhana ? kTestInputAfterOption : kTestInputAfter1);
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
