#pragma once
// PLAYER'S CAR (screen 0x19): the owned cars one by one, the CHANGE CAR / STATE CAR menu and the YES / NO popup.
// Spec: native/docs/scenes/car_select.md. Labels as in garage_state.h (press label Lp, draw label L).
#include <cstdint>
#include <vector>

namespace garage {

constexpr int64_t kCarSelBuild = 20;       // GARAGE OK label -> first label of this screen
constexpr int64_t kCarSelMoveIn = 25;      // the dots appear one by one, then the input opens
constexpr int64_t kCarSelMenuFrom = 26;    // OK on the cars -> first label of the menu
constexpr int64_t kCarSelMoveOut = 28;     // CANCEL on the cars -> first label of GARAGE
constexpr int64_t kCarSelMenuIn = 21, kCarSelMenuOut = 19;
constexpr int64_t kCarSelPopupIn = 28, kCarSelPopupOut = 26;

// What is on screen. A start label of -1 = not shown; `*_out` = first label of the exit animation.
struct CarSelectView {
    int index = -1;            // the car on show, -1 = the special record (a rival car)
    int64_t logo = 0;          // the name picture fades in from here
    int64_t cars = -1, cars_out = -1;
    int64_t menu = -1, menu_out = -1;
    int64_t popup = -1, popup_out = -1;
    int64_t blink = 0;         // phase of the highlight of the open part
    int64_t input = 0;         // presses count from here on
    int menu_cursor = 0;       // 0 CHANGE CAR, 1 STATE CAR
    int popup_cursor = 0;      // 0 YES, 1 NO
    bool can_change = true;    // false on the current car
    bool is_current = false;
    uint32_t help = 0;         // message of the help bar
    int64_t fade_out = -1;     // the press that opened a page behind this screen (car_pages.h)
    int64_t fade_in = -1;      // the first label after such a page
};

class CarSelectTimeline {
public:
    enum class Cmd { kLeft, kRight, kUp, kDown, kOk, kCancel, kList };
    enum class Outcome { kNone, kMove, kCar, kOk, kCancel, kChange, kLeave, kList, kState };

    // `current` = the car in use, `count` = owned cars.
    void open(int64_t build, int current, int count);
    // kCar = another car is on show, kChange = the car on show becomes the current one, kLeave = back to GARAGE at end(),
    // kList = the car list opens with a black fade: resume() brings this screen back. kState = the pages of STATE CAR do, and then resume_menu().
    Outcome press(int64_t Lp, Cmd cmd);
    void resume(int64_t from, int index);
    void resume_menu(int64_t from);
    void set_current(int index) { current_ = index; }   // the cars have been sorted
    CarSelectView view(int64_t L) const;
    int index() const { return steps_.back().v.index; }
    int64_t end() const { return end_; }

private:
    struct Step {
        int64_t from;
        CarSelectView v;
    };
    void show_cars(int64_t from, CarSelectView v);
    void show_menu(int64_t from, CarSelectView v);
    void put(int64_t from, const CarSelectView& v) { steps_.push_back({from, v}); }

    std::vector<Step> steps_;
    int current_ = -1, count_ = 0;
    int lowest_ = 0;           // -1 while the rival car is the current one: it is on the list until another car is chosen
    int64_t end_ = -1;
};

}  // namespace garage
