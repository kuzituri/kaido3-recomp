#include "scenes/record_state.h"

#include "input/pad_state.h"

namespace record {

void Record::open(int64_t from, int at) {
    *this = Record{};
    first = from;
    item = at;
    page_from = from + 1;   // the fade is one label ahead
    blink = page_from + length_in() + 1;
}

void Record::back(int64_t from, bool cancelled) {
    first = from;
    page = cancelled ? Page::kCategory : Page::kConfirm;
    page_from = confirm_from = from + 1;
    out = leave = -1;
    still = false;
    goal = Goal::kNone;
    blink = page_from + length_in() + 1;
}

void Record::after_exchange(int64_t from) {
    back(from, false);
    page = Page::kSub;
    blink = page_from + length_in() + 1;
}

void Record::after_race(int64_t from) {
    back(from, false);
    page = Page::kSub;   // state 3 (FUN_002CDD70)
    sub = go = 0;
    ghost = 2;
    blink = page_from + length_in() + 1;
}

void Record::turn(int64_t L, Page to) {
    next = to;
    out = L;
}

void Record::update(int64_t L) {
    // A question opens over the menu, which stays.
    const bool over = (page == Page::kMenu && next == Page::kLeave) || (page == Page::kConfirm && next == Page::kNotice) || (page == Page::kSub && next == Page::kSold);
    const int64_t wait = over ? kGap - 1 : length_out();
    if (out < 0 || L <= out + wait) return;
    const Page before = page;
    page_from = out + wait + 1;
    out = -1;
    page = next;
    still = (page == Page::kMenu && before != Page::kSub) || (page == Page::kConfirm && before == Page::kNotice) || (page == Page::kSub && before == Page::kSold);
    if (page == Page::kConfirm && before == Page::kSub) {
        confirm_from = page_from;
        go = 0;
    }
    if (page == Page::kCategory) category_was = category;
    if (page == Page::kSub && before == Page::kMenu) {
        sub = course = dir = weather = night = category = 0;
        ghost = 2;
        car = -1;
    }
    if (page == Page::kSave) ask = 0;
    if (page == Page::kLeave) ask = 1;
    blink = page_from + length_in() + 1;
}

Record::Event Record::tick(int64_t L, uint16_t edges) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool aside = page == Page::kMenu || page == Page::kConfirm || page == Page::kCategory;
    const int step = pressed(aside ? pad::kRight : pad::kDown) ? 1 : pressed(aside ? pad::kLeft : pad::kUp) ? -1 : 0;
    if (page == Page::kNotice || page == Page::kSold) {   // any of the two buttons
        if (!ok && !cancel) return Event::kNone;
        turn(L, page == Page::kSold ? Page::kSub : Page::kConfirm);
        return ok ? Event::kOk : Event::kCancel;
    }
    int& cursor = page == Page::kMenu ? item : page == Page::kSub ? sub : page == Page::kConfirm ? go : page == Page::kCategory ? category : ask;
    const int n = page == Page::kMenu ? kItems : page == Page::kConfirm || page == Page::kCategory ? 3 : 2;
    if (cancel) {
        if (page == Page::kMenu || page == Page::kLeave) {   // only the cursor goes to EXIT, or to NO
            cursor = n - 1;
            blink = L;
        } else {
            if (page == Page::kCategory) category = category_was;
            turn(L, page == Page::kSub ? Page::kMenu : page == Page::kConfirm ? Page::kSub : page == Page::kCategory ? Page::kConfirm : Page::kLeave);
        }
        return Event::kCancel;
    }
    if (ok) {
        switch (page) {
        case Page::kMenu:
            if (item == kOption) {
                leave = L;
                goal = Goal::kOption;
            } else if (item == kExit) {
                turn(L, Page::kLeave);
            } else if (item <= kGymkhana || item == kExchange) {
                turn(L, Page::kSub);
            } else {
                return Event::kBlocked;   // not ported yet
            }
            return Event::kOk;
        case Page::kSub:
            if (item == kExchange) {
                if (!left_to_buy[sub]) {
                    turn(L, Page::kSold);
                    return Event::kOk;
                }
                if (sub == 0) return Event::kBlocked;   // EXCHANGE CAR is not ported yet
                leave = L;
                goal = Goal::kCourse;
                return Event::kOk;
            }
            if (item != kTime || sub != 0) return Event::kBlocked;   // not ported yet
            turn(L, Page::kConfirm);
            return Event::kOk;
        case Page::kConfirm:
            if (go == 0 && car >= 0) {
                leave = L;
                goal = Goal::kRace;
                return Event::kOk;
            }
            if (go == 1) {
                leave = L;
                goal = Goal::kCourse;
                return Event::kOk;
            }
            turn(L, go == 0 ? Page::kNotice : Page::kCategory);
            return Event::kOk;
        case Page::kCategory:
            if (category == 2) return Event::kBlocked;   // CUSTOM FACTORY is not ported yet
            leave = L;
            goal = Goal::kCars;
            return Event::kOk;
        case Page::kNotice:
        case Page::kSold: break;
        case Page::kLeave: turn(L, ask == 0 ? Page::kSave : Page::kMenu); return Event::kOk;
        case Page::kSave:
            leave = L;
            goal = ask == 0 ? Goal::kSave : Goal::kSelect;
            return Event::kOk;
        }
    }
    if (step == 0) return Event::kNone;
    cursor = (cursor + step + n) % n;
    blink = L;
    return Event::kMove;
}

}  // namespace record
