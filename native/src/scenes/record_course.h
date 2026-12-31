#pragma once
// RECORD CHALLENGE, course and ghost (screen 0x1D, native/docs/scenes/record_challenge.md 6), as a function of the reference label L.
#include <algorithm>
#include <array>
#include <cstdint>

#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/load_waits.h"
#include "ui/gs_draw.h"

namespace record {

struct Course {
    enum class Page { kCourse, kOption, kGhost };   // states 0, 1, 2
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };
    enum class Dialog { kNone, kAsk, kDone, kShort };   // of EXCHANGE COURSE: states 6, 7, 8 of screen 0x20
    enum class Left { kNo, kCancel, kChosen, kGhosts };   // kGhosts: the page of the saved ghosts (0x23)
    static constexpr int kCourses = 19, kLong = 11;   // the icons: 0..10 LONG COURSE, 11..18 SHORT COURSE
    static constexpr int64_t kFadeOut = 40, kFadeIn = 20, kMoveLen = 11, kGap = 1, kOutVersus = 22;
    static constexpr int64_t kIn[3] = {70, 45, 25}, kOut[3] = {20, 20, 17}, kDialogIn = 26, kDialogOut = 24;

    void open(int64_t from, uint32_t courses);
    // EXCHANGE COURSE of RECORD POINT EXCHANGE (screen 0x20): `courses` can be bought for `prices`.
    void open_exchange(int64_t from, uint32_t courses, const std::array<int, 19>& prices, int points);
    void reopen_ghost(int64_t from);   // the page of the saved ghosts was cancelled
    void reopen_option(int64_t from);  // VS BATTLE: back from the rules
    void update(int64_t L);
    Event tick(int64_t L, uint16_t edges);
    bool steady(int64_t L) const { return left == Left::kNo && out < 0 && dialog == Dialog::kNone && sold < 0 && L > shown_from && L > page_from + length_in() && (step == 0 || L >= move + kMoveLen); }
    int64_t length_in() const { return page == Page::kGhost && reopened ? 60 : kIn[static_cast<int>(page)]; }   // reopened: with the backdrop (FIT)
    int64_t length_out() const { return versus && page == Page::kCourse ? kOutVersus : kOut[static_cast<int>(page)]; }
    bool circuit() const { return course >= kLong; }   // neither weather nor night
    int64_t exit_label() const { return left != Left::kNo ? leave + kFadeOut + load_waits::frames(left == Left::kGhosts ? 32 : exchange ? 45 : 35, 1) : -1; }

    int64_t first = 0;
    Page page = Page::kCourse, next = Page::kCourse;
    int64_t page_from = 0, out = -1;
    int64_t backdrop_from = 0, blink = 0;
    uint32_t mask = 0;            // courses that can be chosen
    int course = 0, course_was = 0, step = 0;
    int64_t move = -1;            // label of the last change of the course
    int row = 0, dir = 0, weather = 0, night = 0;
    int ghost = 2;                // 0 load ghost data, 1 the last run, 2 NOT INDICATION
    int last[4] = {-1, -1, -1, -1};   // course, direction, weather and night of the last run (FUN_002CC0A0)
    bool ghost_on(int i) const { return i == 0 || (last[0] == course && last[1] == dir && last[2] == weather && last[3] == night); }
    Left left = Left::kNo;
    int64_t leave = -1;
    int kind = 0;            // 1 = CA ATTACK (the word at the top)
    bool exchange = false;
    bool versus = false;          // the course pages of VS BATTLE (vs_battle.md): no ghost
    std::array<int, 19> prices{};
    int points = 0;               // RP left
    Dialog dialog = Dialog::kNone, dialog_next = Dialog::kNone;
    int64_t dialog_from = 0, dialog_out = -1;
    int ask = 0;                  // 0 YES, 1 NO
    int64_t sold = -1;            // OK on "added": the picture goes black, then the next course is shown
    int64_t shown_from = -1;      // .. from this label
    int bought = -1;              // for the scene: this course has been paid
    bool reopened = false;        // on the ghost page, by reopen_ghost
    int film_wait = 18;           // frames up to the film (FIT)

private:
    void turn(int64_t L, Page to);
    Event tick_dialog(int64_t L, uint16_t edges);
    void take();
};

struct CourseLog {
    std::array<Course, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Course& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Course& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace record
