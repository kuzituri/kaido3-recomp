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

void Record::turn(int64_t L, Page to) {
    next = to;
    out = L;
}

void Record::update(int64_t L) {
    // A question opens over the menu, which stays.
    const bool over = page == Page::kMenu && (next == Page::kLeave || next == Page::kSave);
    const int64_t wait = over ? kGap - 1 : length_out();
    if (out < 0 || L <= out + wait) return;
    const Page before = page;
    page_from = out + wait + 1;
    out = -1;
    page = next;
    still = page == Page::kMenu && before != Page::kSub;
    if (page == Page::kSub && before == Page::kMenu) sub = 0;
    if (page == Page::kSave) ask = 0;
    if (page == Page::kLeave) ask = 1;
    blink = page_from + length_in() + 1;
}

Record::Event Record::tick(int64_t L, uint16_t edges) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool aside = page == Page::kMenu;
    const int step = pressed(aside ? pad::kRight : pad::kDown) ? 1 : pressed(aside ? pad::kLeft : pad::kUp) ? -1 : 0;
    int& cursor = page == Page::kMenu ? item : page == Page::kSub ? sub : ask;
    const int n = page == Page::kMenu ? kItems : 2;
    if (cancel) {
        if (page == Page::kMenu || page == Page::kLeave) {   // only the cursor goes to EXIT, or to NO
            cursor = n - 1;
            blink = L;
        } else {
            turn(L, page == Page::kSub ? Page::kMenu : Page::kLeave);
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
            } else if (item <= kGymkhana) {
                turn(L, Page::kSub);
            } else {
                return Event::kBlocked;   // not ported yet
            }
            return Event::kOk;
        case Page::kSub: return Event::kBlocked;   // not ported yet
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
