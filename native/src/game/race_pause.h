#pragma once
// The menu of the START button in a race (object *0x4C97F0, FUN_001EBBA0 .. FUN_001ED820): state, input and the values it changes.
// Spec: native/docs/scenes/race_pause.md. The drawing is in scenes/race_hud.cpp.
#include <algorithm>
#include <cstdint>

#include "input/pad_repeat.h"
#include "input/pad_state.h"

namespace game {

// What the frame of one tick shows.
struct PauseView {
    enum State { kClosed, kOpening, kOpen, kClosing };
    int state = kClosed;
    int64_t c = 0;          // ticks since the state began
    int row = 0;
    int64_t row_c = 0;      // ticks since the mark of the row (or of ON / OFF) started to blink
    int64_t bar_c = 0;      // the same for the last lit square of the volume row
    int music = 15, effects = 15;
    bool vibration = true;
    int menu = 0;           // RacePause::Menu
};

class RacePause {
public:
    enum Row { kContinue, kMusic, kEffects, kVibration, kRetire, kRows, kAgain = kRows };
    enum Menu { kRace, kPractice, kReplay, kVersus, kVersusReplay };   // table 0x3D5F80: the others have the row RETRY or AGAIN under CONTINUE
    enum class Event { kNone, kMoved, kBlocked, kChanged, kOk, kCancel, kStart, kRetired, kAgainChosen };
    struct Values { int music = 15, effects = 15; bool vibration = true; };

    static constexpr int64_t kOpenLen = 30, kCloseLen = 10;   // lengths of the motion sequences 0x1F and 0x20

    static int rows(int menu) { return menu == kVersus ? 2 : menu == kVersusReplay ? 3 : menu == kRace ? kRows : kRows + 1; }
    static int row_kind(int menu, int row) { return menu == kVersusReplay ? (row == 0 ? kContinue : row == 1 ? static_cast<int>(kAgain) : kRetire) : menu == kVersus ? (row == 0 ? kContinue : kRetire) : menu == kRace || row == 0 ? row : row == 1 ? static_cast<int>(kAgain) : row - 1; }

    void open(const Values& v, Menu menu = kRace) {
        v_ = PauseView{};
        v_.menu = menu;
        v_.state = PauseView::kOpening;
        v_.c = -1;   // the first picture comes one tick later
        set(v);
        old_ = v;
        act_ = 0;
        repeat_.reset();
        close_in_ = -1;
        retire_ = again_ = false;
    }
    void reset() { v_ = PauseView{}; close_in_ = -1; }

    // The race stands still.
    bool holds() const { return v_.state == PauseView::kOpening || v_.state == PauseView::kOpen; }
    bool again() const { return again_; }   // the way out was RETRY or AGAIN
    bool shown() const { return v_.state != PauseView::kClosed; }
    const PauseView& view() const { return v_; }
    Values values() const { return {v_.music, v_.effects, v_.vibration}; }

    // One tick. START acts one tick sooner than the other buttons.
    Event step(const PadFrame& in) {
        ++v_.c;
        ++v_.row_c;
        ++v_.bar_c;
        if (close_in_ >= 0 && close_in_-- == 0) {
            if (retire_ || again_) {
                if (v_.menu == kReplay) begin(PauseView::kClosing);   // SEEN in REPLAY THEATER: this menu closes, that of a race is gone at once
                else v_.state = PauseView::kClosed;
                return again_ ? Event::kAgainChosen : Event::kRetired;
            }
            begin(PauseView::kClosing);
        }
        if (v_.state == PauseView::kClosing && v_.c > kCloseLen) v_.state = PauseView::kClosed;
        if (v_.state == PauseView::kOpening && v_.c > kOpenLen) begin(PauseView::kOpen);
        const uint16_t act = act_;
        act_ = holds() && close_in_ < 0 ? repeat_.edges(in) : 0;
        if (!holds() || close_in_ >= 0) return Event::kNone;
        if ((in.triggered & pad::kStart) != 0) return close(Event::kStart);
        const int kind = row_kind(v_.menu, v_.row);
        if ((act & pad::kCross) != 0 && (kind == kContinue || kind == kRetire || kind == kAgain)) {
            retire_ = kind == kRetire;
            again_ = kind == kAgain;
            return close(Event::kOk);
        }
        if ((act & pad::kTriangle) != 0) return close(Event::kCancel);
        if (v_.state != PauseView::kOpen) return Event::kNone;
        if ((act & (pad::kUp | pad::kDown)) != 0) {
            const int n = rows(v_.menu);
            v_.row = (v_.row + ((act & pad::kDown) != 0 ? 1 : n - 1)) % n;
            v_.row_c = v_.bar_c = 0;
            return Event::kMoved;
        }
        if ((act & (pad::kLeft | pad::kRight)) != 0) return change((act & pad::kRight) != 0 ? 1 : -1);
        return Event::kNone;
    }

    // The values from before the menu, which CANCEL brings back. The rows keep showing the changed ones until they are gone.
    const Values& before() const { return old_; }

private:
    void set(const Values& v) {
        v_.music = std::clamp(v.music, 0, 15);
        v_.effects = std::clamp(v.effects, 0, 15);
        v_.vibration = v.vibration;
    }
    void begin(PauseView::State s) {
        v_.state = s;
        v_.c = v_.row_c = v_.bar_c = 0;
    }
    Event close(Event e) {
        close_in_ = 0;
        return e;
    }
    Event change(int d) {
        const int kind = row_kind(v_.menu, v_.row);
        if (kind == kVibration) {
            v_.vibration = !v_.vibration;
            v_.row_c = 0;
            return Event::kChanged;
        }
        if (kind != kMusic && kind != kEffects) return Event::kNone;
        int& v = kind == kMusic ? v_.music : v_.effects;
        if (v + d < 0 || v + d > 15) return Event::kBlocked;
        v += d;
        v_.bar_c = 0;
        return Event::kChanged;
    }
    PauseView v_;
    Values old_;
    uint16_t act_ = 0;    // buttons of the previous tick
    PadRepeat repeat_;
    int close_in_ = -1;   // ticks until the menu starts to close, or is gone (RETIRE)
    bool retire_ = false, again_ = false;
};

}  // namespace game
