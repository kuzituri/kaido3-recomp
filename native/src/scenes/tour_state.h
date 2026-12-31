#pragma once
// RECORD TOUR (screen 0x21, native/docs/scenes/record_tour.md 3): the choice of the group and of the car, the menu of a stage and its
// questions, as a function of the reference label L (home_state.h).
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "scenes/load_waits.h"

namespace tour {

constexpr int64_t kFadeOut = 40, kFadeInLen = 20;

struct Tour {
    enum class Page { kGroup, kCar, kColour, kMenu, kRanking, kShift, kEnd, kSave };   // states 0 to 7
    enum Item { kSetting, kResult, kCourse, kRace, kOption, kExit, kItems };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLoadCar, kSwapColour, kNewTour };
    enum class Goal { kNone, kSelect, kSetting, kCourse, kRace, kOption, kSave };
    static constexpr int kGroups = 4, kColoursShown = 14;
    static constexpr int64_t kGroupIn = 60, kDotsIn = 25, kDotsOut = 24, kMenuWait = 3, kMenuIn = 41 + kMenuWait, kMenuOut = 17, kColourIn = 25, kColourOut = 24, kAskIn = 26, kAskOut = 24, kGap = 2;

    void open_groups(int64_t from);
    void open_menu(int64_t from, int cursor, int stage);
    void update(int64_t L);
    Event tick(int64_t L, uint16_t edges);

    int64_t length_in() const;
    int64_t length_out() const;
    bool steady(int64_t L) const { return out < 0 && fade < 0 && leave < 0 && L > page_from + length_in(); }
    bool asking() const { return page == Page::kShift || page == Page::kEnd || page == Page::kSave; }
    bool with_car() const { return page != Page::kGroup && page != Page::kRanking; }
    int car() const { return cars.empty() ? 0 : cars[static_cast<size_t>(cursor)]; }
    // First label of the next screen, -1 = stays.
    int64_t exit_label() const;

    int64_t first = 0;              // the fade in
    Page page = Page::kGroup, next = Page::kGroup;
    int64_t page_from = 0, out = -1;
    int64_t fade = -1;              // press that changes the page behind a black screen
    int64_t leave = -1;
    Goal goal = Goal::kNone;
    bool still = false;             // the page was there all the time, under a question
    int group = 0, item = 0, ask = 1;
    int cursor = 0;                 // of the car
    std::vector<int> cars;          // of the group
    int colour = 0, colours = 1, colour_win = 0;
    int stage = 0;
    bool assist = false;            // of the save; the first answer
    bool manual_ok = true;          // the car can be driven without the assist
    bool car_ready = false;
    int64_t blink = 0, name_from = 0;

    // Set by the owner: the cars of a group and the colours of a car.
    std::array<std::vector<int>, kGroups> cars_of;
    std::vector<int> colours_of;    // by car

private:
    void enter(int64_t L, Page to);
    void turn(int64_t L, Page to);
    void take_car(int at);
};

struct TourLog {
    std::array<Tour, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Tour& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Tour& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace tour
