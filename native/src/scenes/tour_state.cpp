#include "scenes/tour_state.h"

#include "input/pad_state.h"

namespace tour {

int64_t Tour::length_in() const {
    if (still) return 0;
    switch (page) {
    case Page::kGroup: return kGroupIn;
    case Page::kCar: return kDotsIn;
    case Page::kColour: return kColourIn;
    case Page::kMenu: return kMenuIn;
    case Page::kRanking: return kFadeInLen;
    default: return kAskIn;
    }
}

int64_t Tour::length_out() const {
    switch (page) {
    case Page::kCar: return kDotsOut;
    case Page::kColour: return kColourOut;
    case Page::kMenu: return kMenuOut;
    default: return kAskOut;
    }
}

int64_t Tour::exit_label() const {
    if (leave < 0 || goal == Goal::kSetting || goal == Goal::kCourse || goal == Goal::kRace) return -1;   // those come back here
    return leave + kFadeOut + load_waits::frames(14, 1);
}

void Tour::open_groups(int64_t from) {
    first = from;
    page = Page::kGroup;
    still = false;
    out = fade = leave = -1;
    goal = Goal::kNone;
    page_from = from + 1;   // the fade is one label ahead
    blink = page_from + length_in() + 1;
}

void Tour::open_menu(int64_t from, int at, int of_stage) {
    open_groups(from);
    page = Page::kMenu;
    item = at;
    stage = of_stage;
    name_from = from;
    blink = page_from + length_in() + 1;
}

void Tour::take_car(int at) {
    cursor = at;
    colour = colour_win = 0;
    const size_t c = static_cast<size_t>(car());
    colours = c < colours_of.size() ? std::max(colours_of[c], 1) : 1;
    car_ready = false;
}

void Tour::turn(int64_t L, Page to) {
    next = to;
    // Between the groups or the table and the pages with the car the screen goes black.
    const bool black = page == Page::kGroup || to == Page::kGroup || page == Page::kRanking || to == Page::kRanking;
    (black ? fade : out) = L;
}

void Tour::enter(int64_t L, Page to) {
    const Page before = page;
    page = to;
    page_from = L;
    still = to == Page::kMenu && (before == Page::kShift || before == Page::kEnd);
    if (to == Page::kShift) ask = assist || !manual_ok ? 0 : 1;
    if (to == Page::kEnd) ask = 1;
    if (to == Page::kSave) ask = 0;
    if (to == Page::kMenu && (before == Page::kCar || before == Page::kColour)) item = 0;
    blink = page_from + length_in() + 1;
}

void Tour::update(int64_t L) {
    if (fade >= 0) {
        const int64_t at = fade + kFadeOut + load_waits::frames(next == Page::kRanking ? 12 : 4, 1);
        if (L < at) return;
        fade = -1;
        first = at;
        if (next == Page::kMenu || next == Page::kCar) name_from = at;
        enter(at + 1, next);
        return;
    }
    if (out < 0) return;
    const bool over = page == Page::kMenu && (next == Page::kShift || next == Page::kEnd);   // the question opens over the menu
    const int64_t at = out + (over ? kGap : length_out() + 1);
    if (L < at) return;
    out = -1;
    enter(at, next);
}

Tour::Event Tour::tick(int64_t L, uint16_t edges) {
    if (!steady(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int side = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0, down = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
    const auto go = [&](Goal to) {
        goal = to;
        leave = L;
        return Event::kOk;
    };
    if (cancel) {
        switch (page) {
        case Page::kGroup: group = kGroups; blink = L; break;
        case Page::kMenu: item = kExit; blink = L; break;
        case Page::kEnd: ask = 1; blink = L; break;
        case Page::kCar: turn(L, Page::kGroup); break;
        case Page::kColour: turn(L, Page::kCar); break;
        case Page::kSave: turn(L, Page::kEnd); break;
        default: turn(L, Page::kMenu); break;
        }
        return Event::kCancel;
    }
    if (ok) {
        switch (page) {
        case Page::kGroup:
            if (group == kGroups) return go(Goal::kSelect);
            cars = cars_of[static_cast<size_t>(group)];
            if (cars.empty()) return Event::kBlocked;
            take_car(0);
            turn(L, Page::kCar);
            return Event::kOk;
        case Page::kCar:
            if (!car_ready) return Event::kBlocked;
            turn(L, group >= 2 ? Page::kColour : Page::kMenu);
            return group >= 2 ? Event::kOk : Event::kNewTour;
        case Page::kColour:
            if (!car_ready) return Event::kBlocked;
            turn(L, Page::kMenu);
            return Event::kNewTour;
        case Page::kMenu:
            switch (item) {
            case kSetting: return go(Goal::kSetting);
            case kResult: turn(L, Page::kRanking); break;
            case kCourse: return go(Goal::kCourse);
            case kRace: turn(L, Page::kShift); break;
            case kOption: return go(Goal::kOption);
            default: turn(L, Page::kEnd); break;
            }
            return Event::kOk;
        case Page::kRanking: turn(L, Page::kMenu); return Event::kOk;
        case Page::kShift:
            assist = ask == 0;
            return go(Goal::kRace);
        case Page::kEnd: turn(L, ask == 0 ? Page::kSave : Page::kMenu); return Event::kOk;
        case Page::kSave: return go(ask == 0 ? Goal::kSave : Goal::kSelect);
        }
    }
    if (page == Page::kGroup && side != 0) group = (group + side + kGroups + 1) % (kGroups + 1);
    else if (page == Page::kMenu && side != 0) item = (item + side + kItems) % kItems;
    else if (asking() && down != 0) {
        if (page == Page::kShift && !manual_ok) return Event::kBlocked;
        ask ^= 1;
    } else if (page == Page::kCar && side != 0) {
        const int n = static_cast<int>(cars.size());
        if (n < 2) return Event::kBlocked;
        take_car((cursor + side + n) % n);
        name_from = blink = L;
        return Event::kLoadCar;
    } else if (page == Page::kColour && side != 0) {
        if (colours < 2) return Event::kBlocked;
        colour = (colour + side + colours) % colours;
        colour_win = std::clamp(colour_win, std::max(colour - kColoursShown + 1, 0), colour);
        blink = L;
        return Event::kSwapColour;
    } else {
        return Event::kNone;
    }
    blink = L;
    return Event::kMove;
}

}  // namespace tour
