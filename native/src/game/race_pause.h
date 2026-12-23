#pragma once
// The menu of the START button in a race (object *0x4C97F0, FUN_001EBBA0 .. FUN_001ED820): state, input and the values it changes.
// Spec: native/docs/scenes/race_pause.md. The drawing is in scenes/race_hud.cpp.
#include <algorithm>
#include <cstdint>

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
};

class RacePause {
public:
    enum Row { kContinue, kMusic, kEffects, kVibration, kRetire, kRows };
    enum class Event { kNone, kMoved, kBlocked, kChanged, kOk, kCancel, kStart, kRetired };
    struct Values { int music = 15, effects = 15; bool vibration = true; };

    static constexpr int64_t kOpenLen = 30, kCloseLen = 10;   // lengths of the motion sequences 0x1F and 0x20
    static constexpr int kRepeatFirst = 27, kRepeatNext = 7;  // ticks until a held direction acts again (measured in PCSX2_ref)

    void open(const Values& v) {
        v_ = PauseView{};
        v_.state = PauseView::kOpening;
        v_.c = -1;   // the first picture comes one tick later
        set(v);
        old_ = v;
        act_ = held_ = 0;
        hold_ = 0;
        close_in_ = -1;
        retire_ = false;
    }
    void reset() { v_ = PauseView{}; close_in_ = -1; }

    // The race stands still.
    bool holds() const { return v_.state == PauseView::kOpening || v_.state == PauseView::kOpen; }
    bool shown() const { return v_.state != PauseView::kClosed; }
    const PauseView& view() const { return v_; }
    Values values() const { return {v_.music, v_.effects, v_.vibration}; }

    // One tick. START acts one tick sooner than the other buttons.
    Event step(const PadFrame& in) {
        ++v_.c;
        ++v_.row_c;
        ++v_.bar_c;
        if (close_in_ >= 0 && close_in_-- == 0) {
            if (retire_) {
                v_.state = PauseView::kClosed;
                return Event::kRetired;
            }
            begin(PauseView::kClosing);
        }
        if (v_.state == PauseView::kClosing && v_.c > kCloseLen) v_.state = PauseView::kClosed;
        if (v_.state == PauseView::kOpening && v_.c > kOpenLen) begin(PauseView::kOpen);
        const uint16_t act = act_;
        act_ = holds() && close_in_ < 0 ? edges(in) : 0;
        if (!holds() || close_in_ >= 0) return Event::kNone;
        if ((in.triggered & pad::kStart) != 0) return close(Event::kStart);
        if ((act & pad::kCross) != 0 && (v_.row == kContinue || v_.row == kRetire)) {
            retire_ = v_.row == kRetire;
            return close(Event::kOk);
        }
        if ((act & pad::kTriangle) != 0) return close(Event::kCancel);
        if (v_.state != PauseView::kOpen) return Event::kNone;
        if ((act & (pad::kUp | pad::kDown)) != 0) {
            v_.row = (v_.row + ((act & pad::kDown) != 0 ? 1 : kRows - 1)) % kRows;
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
        if (v_.row == kVibration) {
            v_.vibration = !v_.vibration;
            v_.row_c = 0;
            return Event::kChanged;
        }
        if (v_.row != kMusic && v_.row != kEffects) return Event::kNone;
        int& v = v_.row == kMusic ? v_.music : v_.effects;
        if (v + d < 0 || v + d > 15) return Event::kBlocked;
        v += d;
        v_.bar_c = 0;
        return Event::kChanged;
    }
    // Buttons that act: pressed now, or a direction that is held.
    uint16_t edges(const PadFrame& in) {
        constexpr uint16_t kDirs = pad::kUp | pad::kDown | pad::kLeft | pad::kRight;
        const uint16_t dirs = in.pressed & kDirs;
        uint16_t out = in.triggered;
        if (dirs == 0 || dirs != held_) {
            hold_ = 0;
        } else if (++hold_ >= kRepeatFirst && (hold_ - kRepeatFirst) % kRepeatNext == 0) {
            out |= dirs;
        }
        held_ = dirs;
        return out;
    }

    PauseView v_;
    Values old_;
    uint16_t act_ = 0;    // buttons of the previous tick
    uint16_t held_ = 0;
    int hold_ = 0;
    int close_in_ = -1;   // ticks until the menu starts to close, or is gone (RETIRE)
    bool retire_ = false;
};

}  // namespace game
