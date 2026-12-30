#pragma once
// RECORD CHALLENGE (screen 0x1E, native/docs/scenes/record_challenge.md): its menu, the sub menu and the questions of EXIT, as a function of
// the reference label L (home_state.h).
#include <algorithm>
#include <array>
#include <cstdint>

#include "scenes/load_waits.h"

namespace record {

constexpr int64_t kFadeOut = 40, kFadeInLen = 20;

struct Record {
    enum class Page { kMenu, kSub, kLeave, kSave };   // states 0, 3 (14, 16), 1, 2
    enum Item { kTime, kCa, kGymkhana, kFactory, kExchange, kOption, kExit, kItems };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };
    enum class Goal { kNone, kSelect, kOption, kSave };
    static constexpr int64_t kFirstIn = 60;   // with the backdrop
    static constexpr int64_t kMenuIn = 37, kMenuOut = 17, kSubIn = 14, kSubOut = 14, kAskIn = 26, kAskOut = 24, kGap = 2;

    void open(int64_t from, int item);
    void update(int64_t L);
    Event tick(int64_t L, uint16_t edges);
    bool steady(int64_t L) const { return out < 0 && L > page_from + length_in(); }
    bool asking() const { return page == Page::kLeave || page == Page::kSave; }
    int64_t length_in() const { return page == Page::kMenu ? (still ? 0 : page_from == first + 1 ? kFirstIn : kMenuIn) : page == Page::kSub ? kSubIn : kAskIn; }
    int64_t length_out() const { return page == Page::kMenu ? kMenuOut : page == Page::kSub ? kSubOut : kAskOut; }

    int64_t first = 0;
    Page page = Page::kMenu, next = Page::kMenu;
    int64_t page_from = 0, out = -1;
    bool still = false;        // the menu was there all the time, under a question
    int item = 0, sub = 0, ask = 1;
    int64_t blink = 0;
    int64_t leave = -1;        // press that leaves the screen
    Goal goal = Goal::kNone;

private:
    void turn(int64_t L, Page to);
};

struct RecordLog {
    std::array<Record, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Record& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Record& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace record
