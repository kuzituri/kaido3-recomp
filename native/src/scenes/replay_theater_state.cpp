#include "scenes/replay_theater_state.h"

#include "input/pad_state.h"

namespace theater {

namespace {
constexpr int kCheckWait = 27, kLoadWait = 30;   // frames in PCSX2_ref (SEEN th7, th8)
constexpr int kGhostCheckWait = 15, kGhostLoadWait = 37;   // (rgy)
}

void ReplayTheater::open(int64_t L, int on_item) {
    *this = ReplayTheater{};
    first = L;
    item = on_item;
    enter(L, Page::kMenu);
}

void ReplayTheater::open_ghosts(int64_t L, bool ca) {
    *this = ReplayTheater{};
    ghost = true;
    first = L;
    item = ca ? kChallengeCa : kChallengeTa;
    enter(L, Page::kCheck);
}

void ReplayTheater::quit(int64_t L) {
    if (!ghost) {
        go(L, Page::kMenu);
        return;
    }
    leave = out = L;   // the page closes while the picture fades
}

void ReplayTheater::enter(int64_t L, Page to) {
    const bool inside = panel() && to != Page::kMenu && to != Page::kList && out < 0;   // the panel stays open
    page = to;
    out = -1;
    if (!inside) from = L;
    state_from = inside ? L : L + length_in();
    blink = state_from;
    asked_ = answered_ = false;
    if (to == Page::kAsk) cursor = 1;
    if (to == Page::kList) list.open(static_cast<int>(rows.size()), kLines, state_from);
}

void ReplayTheater::go(int64_t L, Page to) {
    if (panel() && to != Page::kMenu && to != Page::kList) {
        enter(L, to);
        return;
    }
    next = to;
    out = L;
}

void ReplayTheater::set_list(const std::array<replayio::Slot, replayio::kSlots>& s) {
    want_list_ = false;
    answered_ = true;
    slots = s;
    rows.clear();
    list = {};
    for (int i = 0; i < replayio::kSlots; ++i)
        if (slots[static_cast<size_t>(i)].state != replayio::Slot::State::kFree) rows.push_back(i);
}

void ReplayTheater::loaded(bool ok) {
    want_replay_ = false;
    answered_ = true;
    ok_ = ok;
}

void ReplayTheater::update(int64_t L) {
    if (leave >= 0) return;
    if (out >= 0) {
        if (L >= out + length_out()) enter(out + length_out(), next);
        return;
    }
    if (!steady(L)) return;
    if (page == Page::kCheck) {
        if (!asked_) asked_ = want_list_ = true;
        else if (answered_ && L >= state_from + load_waits::frames(ghost ? kGhostCheckWait : kCheckWait, 1)) go(L, rows.empty() ? Page::kNone : Page::kList);
    } else if (page == Page::kLoading) {
        if (!asked_) asked_ = want_replay_ = true;
        else if (answered_ && L >= state_from + load_waits::frames(ghost ? kGhostLoadWait : kLoadWait, 1)) go(L, ok_ ? Page::kDone : Page::kFail);
    }
}

ReplayTheater::Event ReplayTheater::tick(int64_t L, uint16_t edges) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int down = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
    switch (page) {
    case Page::kMenu: {
        if (cancel) {
            leave = L;
            return Event::kCancel;
        }
        if (ok) {
            go(L, Page::kCheck);
            return Event::kOk;
        }
        const int step = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
        if (step == 0) return Event::kNone;
        item = (item + step + kItems) % kItems;
        blink = L;
        return Event::kMove;
    }
    case Page::kList:
        if (list.scrolled(L) >= 0) return Event::kNone;
        if (cancel) {
            quit(L);
            return Event::kCancel;
        }
        if (ok) {
            const replayio::Slot* s = entry(list.cursor);
            if (s == nullptr || s->state != replayio::Slot::State::kValid) return Event::kBlocked;
            go(L, Page::kAsk);
            return Event::kOk;
        }
        if (down == 0) return Event::kNone;
        return list.step(down, L) ? Event::kMove : Event::kBlocked;
    case Page::kAsk:
        if (cancel || (ok && cursor == 1)) {
            go(L, Page::kList);
            return Event::kCancel;
        }
        if (ok) {
            go(L, Page::kLoading);
            return Event::kOk;
        }
        if (down == 0 || cursor == (down > 0 ? 1 : 0)) return Event::kNone;
        cursor = 1 - cursor;
        blink = L;
        return Event::kMove;
    case Page::kDone:
        if (!ok) return Event::kNone;
        to_replay = true;
        if (ghost) quit(L);
        else leave = L;
        return Event::kOk;
    case Page::kFail:
    case Page::kNone:
        if (!ok) return Event::kNone;
        if (page == Page::kFail) go(L, Page::kList);
        else quit(L);
        return Event::kOk;
    default: return Event::kNone;
    }
}

}  // namespace theater
