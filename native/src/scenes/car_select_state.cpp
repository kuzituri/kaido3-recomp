#include "scenes/car_select_state.h"

#include <algorithm>

namespace garage {
namespace {
constexpr uint32_t kHelpCars = 0xE3A, kHelpMenu = 0xE3B, kHelpNone = 0x32E;
}

void CarSelectTimeline::open(int64_t build, int current, int count) {
    steps_.clear();
    current_ = current;
    count_ = count;
    lowest_ = std::min(current, 0);
    end_ = -1;
    CarSelectView v;
    v.index = current;
    v.logo = build;
    show_cars(build, v);
}

void CarSelectTimeline::resume(int64_t from, int index) {
    CarSelectView v;
    v.index = index;
    v.logo = v.fade_in = from;
    show_cars(from, v);
}

void CarSelectTimeline::resume_menu(int64_t from) {
    CarSelectView v = steps_.back().v;
    v.logo = v.fade_in = v.menu = from;
    v.menu_out = v.fade_out = -1;
    v.menu_cursor = 1;
    show_menu(from, v);
}

void CarSelectTimeline::show_cars(int64_t from, CarSelectView v) {
    v.cars = from;
    v.cars_out = v.menu = v.menu_out = v.popup = v.popup_out = -1;
    v.input = v.blink = from + kCarSelMoveIn;
    v.is_current = v.index == current_;
    v.help = kHelpCars;
    put(from, v);
}

void CarSelectTimeline::show_menu(int64_t from, CarSelectView v) {
    v.cars = v.cars_out = v.popup = v.popup_out = -1;
    v.blink = v.input = std::max(from, v.menu + kCarSelMenuIn);
    v.help = kHelpMenu + static_cast<uint32_t>(v.menu_cursor);
    put(from, v);
}

CarSelectView CarSelectTimeline::view(int64_t L) const {
    size_t i = steps_.size() - 1;
    while (i > 0 && steps_[i].from > L) --i;
    return steps_[i].v;
}

CarSelectTimeline::Outcome CarSelectTimeline::press(int64_t Lp, Cmd cmd) {
    if (end_ >= 0 || Lp < steps_.back().from || Lp < steps_.back().v.input) return Outcome::kNone;
    // Long ago steps are never drawn again.
    if (steps_.size() > 32) steps_.erase(steps_.begin(), steps_.end() - 16);
    CarSelectView v = steps_.back().v;
    const bool left = cmd == Cmd::kLeft, right = cmd == Cmd::kRight;
    const int64_t La = Lp + 1;   // the parts open and close one label after the press; cursor and car changes show at once
    if (v.popup >= 0) {
        if (cmd == Cmd::kUp || cmd == Cmd::kDown) {
            v.popup_cursor ^= 1;
            v.blink = Lp;
            put(Lp, v);
            return Outcome::kMove;
        }
        const bool ok = cmd == Cmd::kOk;
        if (!ok && cmd != Cmd::kCancel) return Outcome::kNone;
        if (ok && v.popup_cursor == 0) {
            v.blink = Lp;   // YES is fully lit for the one label of the press
            put(Lp, v);
            v.popup_out = v.menu_out = La;
            put(La, v);
            current_ = v.index;
            lowest_ = 0;
            show_cars(La + kCarSelPopupOut, v);
            return Outcome::kChange;
        }
        v.popup_out = La;
        put(La, v);
        show_menu(La + kCarSelPopupOut, v);
        return ok ? Outcome::kOk : Outcome::kCancel;
    }
    if (v.menu >= 0) {
        if (left || right) {
            if (!v.can_change) return Outcome::kNone;
            v.menu_cursor ^= 1;
            v.blink = Lp;
            v.help = kHelpMenu + static_cast<uint32_t>(v.menu_cursor);
            put(Lp, v);
            return Outcome::kMove;
        }
        if (cmd == Cmd::kCancel) {
            v.menu_out = La;
            put(La, v);
            show_cars(La + kCarSelMenuOut, v);
            return Outcome::kCancel;
        }
        if (cmd != Cmd::kOk) return Outcome::kNone;
        if (v.menu_cursor != 0) {
            v.fade_out = Lp;
            v.input = INT64_MAX;
            put(Lp, v);
            return Outcome::kState;
        }
        v.popup = La;
        v.popup_cursor = 0;
        v.blink = v.input = La + kCarSelPopupIn;
        v.help = kHelpNone;
        put(La, v);
        return Outcome::kOk;
    }
    if (left || right) {
        const int n = count_ - lowest_;
        if (n < 2) return Outcome::kNone;
        v.index = lowest_ + (v.index - lowest_ + (right ? 1 : n - 1)) % n;
        v.is_current = v.index == current_;
        v.logo = v.blink = Lp;
        put(Lp, v);
        return Outcome::kCar;
    }
    if (cmd == Cmd::kList) {
        v.fade_out = Lp;
        v.input = INT64_MAX;
        put(Lp, v);
        return Outcome::kList;
    }
    if (cmd != Cmd::kOk && cmd != Cmd::kCancel) return Outcome::kNone;
    if (cmd == Cmd::kCancel) {
        v.cars_out = Lp;
        put(Lp, v);
        end_ = Lp + kCarSelMoveOut;
        return Outcome::kLeave;
    }
    v.cars_out = La;
    put(La, v);
    v.menu = La + kCarSelMenuFrom;
    v.menu_out = -1;
    v.can_change = !v.is_current;
    v.menu_cursor = v.can_change ? 0 : 1;
    show_menu(v.menu, v);
    return Outcome::kOk;
}

}  // namespace garage
