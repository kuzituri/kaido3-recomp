#pragma once
// TEST RUN (screen 0x2A) timeline: state 0 = course tiles, state 1 = START POSITION / WEATHER of the TEST COURSE, states 2 / 3 = the
// LONG / SHORT COURSE list, states 4 / 5 = START POSITION / WEATHER / TIME of the listed course, state 6 = WEATHER / TIME of the
// GYMKHANA, states 7 / 8 / 9 = shift assist popup, the 40-frame black fades and the race request. Spec: native/docs/scenes/tune_up.md sections 9 and 10.
// Labels: a press label Lp (the same clock as TuneUpTimeline / GarageTimeline), and the draw label L of the frame.
// Fade rule as GARAGE CANCEL (garage_state.h): fade-out k = L - Lp, A = floor(128 k / 40), black from k = 40.
#include "scenes/load_waits.h"

#include <cstdint>
#include <vector>

namespace garage {

enum class TestMode { kTune, kTest, kBlack };  // what the frame shows: TUNE UP path, TEST RUN screen, black

constexpr int kTileGymkhana = 3;
constexpr int kGymkhanaWeathers = 6;
constexpr int kTestTiles = 4;               // tiles 0..3: TEST COURSE, LONG COURSE, SHORT COURSE, GYMKHANA
constexpr int64_t kTestFadeLen = 40;        // black fade length (oracle F3110..F3150 for a press at F3107)
inline int64_t test_black() { return load_waits::frames(10, 1); }   // FIT: black hold after the fade (oracle F3150..F3159), then the fade-in
constexpr int64_t kTestFadeInLen = 20;      // fade-in overlay, as GARAGE: A = 128 (20 - c) / 20, c = L - first + 1
constexpr int64_t kTestEnter1 = 19;         // FIT: tile 0 OK -> state 1 drawn from press + 19 (its entry 0x272 starts at oracle F3426)
constexpr int64_t kTestShow1 = 36;          // FIT: state 1 selection markers and cursor frame shown from first + 36 (hard step between the two fields of oracle F3465)
constexpr int64_t kTestShowText1 = 38;      // FIT: state 1 texts from first + 38
constexpr int64_t kTestInputAfter1 = 44;    // FIT: state 1 markers / gold frame blink / texts at first + 44 (oracle gold frame first seen F3470; 0x272 is 35 f long)
constexpr int64_t kTestHelpLead = 0;        // the state 1 help text replaces state 0's when state 1 is first drawn (oracle F3426..3429)
constexpr int64_t kTestExit0 = 1;           // FIT: state 0 exit sequence 0x26D (17 f) starts at press + 1 (45 dB on F3411..3426; 0 and 2 give 28..35 dB)
constexpr int64_t kTestPopupDelay = 1;      // FIT: state 1 OK -> popup drawn from press + 1 (opening seq 0xa; 40 dB on F3771..3798, delay 2 gives 25 dB at F3783)
constexpr int64_t kTestInputAfterPopup = 26; // FIT: popup cursor blink origin = popup first + 25 (oracle resets F3797, 3828, 3859: period 31)
constexpr int64_t kTestInputAfter = 40;     // input / caption / highlight at the first draw label + 40 (= length of 0x26A, slot 0 of the screen; FIT on F3199..3201)

constexpr int64_t kTestInputAfterList = 70;    // length of 0x90, the last entry sequence of the list
constexpr int64_t kTestInputAfterListBack = 50;  // length of 0x96: coming back from the option page only the map enters
constexpr int64_t kTestPageExit = 20;          // length of 0x271 / 0x273, the exit sequences of the option pages (CANCEL)
constexpr int64_t kTestPopupExit = 24;         // length of 0xb, the closing of the popup (CANCEL)
constexpr int64_t kTestInputAfterOption = 46;  // length of 0x270
constexpr int64_t kTestPulseOption = 48;       // FIT: start of the row pulse on the option page
constexpr int64_t kTestPulse1 = 40;            // FIT: the same on state 1
constexpr int64_t kTestListMove = 11;          // length of 0x92 / 0x93
constexpr int kListCourses = 19;               // courses of the lists: 0..10 LONG, 11..18 SHORT (FUN_0022A0C0 order)
constexpr int kListLong = 11;

// Screen ids of the state machine (the oracle's state numbers, tune_up.md 9.2).
constexpr int kScreenTiles = 0;
constexpr int kScreenCourse = 1;
constexpr int kScreenList = 2;      // states 2 / 3
constexpr int kScreenOption = 4;    // states 4 / 5
constexpr int kScreenGymkhana = 6;  // state 6
constexpr int kScreenPopup = 7;     // states 7 / 8 / 9
constexpr int kScreenTune = -1;   // back on TUNE UP (screen 0x2C)
constexpr int kScreenRace = -2;   // black, race (screen 0x34) requested
inline bool is_option_page(int screen) { return screen == kScreenCourse || screen == kScreenOption || screen == kScreenGymkhana; }

struct TestRunView {
    TestMode mode = TestMode::kTune;
    int screen = kScreenTiles;     // valid when mode == kTest
    int64_t first = 0;             // first draw label of the shown screen (its entry sequences start here)
    bool pressed = false;          // the TEST RUN press has happened (TUNE UP under the fade-out has no highlight)
    int a128 = 0;                  // black overlay alpha over the drawing (0 = none, 128 = black)
    int tile = 0;                  // state 0 cursor
    bool demo = false;             // opened from a CAR DEALER
    int dir = 0;                   // START POSITION: state 1 0 CLOCK WISE, 1 ANTI CLOCK WISE; state 4 0 DOWNHILL, 1 HILLCLIMB
    int sel = 0;                   // state 1 / 4 row: 0 START POSITION, 1 WEATHER, 2 TIME; state 6: 0 WEATHER, 1 TIME
    int list = 0;                  // course of the list, 0..18
    int list_prev = 0;             // the course before the last move
    int list_step = 0;             // direction of the last move, 0 = none on this visit
    bool list_single = false;      // at most one SHORT COURSE is open: no arrows (the LONG list keeps them, FUN_00350220)
    bool short_open = true;        // the SHORT COURSE tile can be chosen
    int64_t list_move = -1;        // its label
    int64_t list_first = 0;        // first draw label of the list visit: the backdrop (19603) animations run from here
    int weather = 0;               // state 4 weather icon: 0 fine, 1 cloudy, 2 rain or snow, 3 storm; state 6: fine, cloudy, rain, snow, storm, snowstorm
    int night = 0;                 // state 4 / 6 time icon
    int base = kScreenCourse;      // popup: the screen under it
    int popup = 1;                 // popup cursor: 0 YES, 1 NO (default NO with shift assist off, tune_up.md 9.3)
    int64_t course_first = 0;      // popup: first draw label of the state 1 screen under it
    int64_t back_first = 0;        // first draw label of the TEST RUN visit: the backdrop (19601) animations run from here across states
    int64_t exit_c = -1;           // the shown screen is leaving: counter of its exit sequence (-1 = not leaving)
    bool back = false;             // list: entered by CANCEL on the option page (the names are there at once)
    bool help_next = false;        // exit gap: the next screen's help text already replaced the old one
    bool confirmed = false;        // popup answered (OK): the gold cursor bar is off during the fade (oracle F4071..)
    bool leaving = false;          // the shown screen is under the fade-out to another one
    int64_t pulse = -1;            // age of the cursor row's plate pulse (-1 = not started)
    int64_t blink_origin = -1;     // label of the last cursor move (blink phase reset)
};

// The race request (state 7 OK): the inputs the race screen (0x34) starts with.
struct TestRaceRequest {
    int tile = 0;       // 0 = TEST COURSE (oval), 3 = GYMKHANA
    int dir = 0;        // 0 CLOCK WISE, 1 ANTI CLOCK WISE
    int weather = 0;    // weather icon (0 FINE)
    int night = 0;      // 1 NIGHTTIME
    int list = 0;       // tiles 1 / 2: course of the list
    bool shift_assist = false;
};

class TestRunTimeline {
public:
    enum class Cmd { kLeft, kRight, kUp, kDown, kOk, kCancel };
    enum class Outcome { kNone, kMoved, kScreen, kBackToTune, kRaceRequested };

    // OK on TUNE UP row 4 (TEST RUN) at press label Lp: 40-frame fade out of TUNE UP, then state 0.
    void enter(int64_t Lp);
    // Courses the player has opened (save +0x49C4): bits 0..10 LONG COURSE, 11..18 SHORT COURSE.
    void set_courses(uint32_t mask) { courses_ = mask; }
    // OPTION, MISSION = AT: the shift assist question opens on YES.
    void set_assist(bool on) { popup_default_ = on ? 0 : 1; }
    // Back from a race at label Lp, when the screen is already black: state 0 as on a first visit, drawn from label `first` on.
    void after_race(int64_t Lp, int64_t first);
    // Applies a press with label Lp. Presses inside a transition or before the input opens are refused.
    Outcome press(int64_t Lp, Cmd cmd);
    TestRunView view(int64_t L) const;
    // True while the TEST RUN screen or its fades are on screen; false once the back fade-in has finished.
    bool active(int64_t L) const;
    // The last screen change leads to a course list.
    bool opens_list() const { return !ev_.empty() && ev_.back().to == kScreenList; }
    // Set by the race request (state 7 OK) for the log of the race hook.
    TestRaceRequest race() const { return race_; }
    // First draw label of the TUNE UP rebuilt by CANCEL on state 0 (-1 when none).
    int64_t back_first() const;

private:
    uint32_t courses_ = 0x7FFFF;
    int step_course(bool sh, int at, int step) const;   // the next open course of the list in this direction (FUN_00212B40)
    bool tile_open(int tile) const { return !is_short(tile) || (courses_ & 0x7F800u) != 0; }
    enum Field { kFieldTile, kFieldDir, kFieldSel, kFieldPopup, kFieldLong, kFieldShort, kFieldWeather, kFieldNight };
    static bool is_long(int tile) { return tile == 1; }
    static bool is_short(int tile) { return tile == 2; }
    Outcome open(int64_t Lp, int to, int64_t first, bool fade, int64_t exit_at);
    int base_screen(size_t before) const;   // the screen under the popup
    int64_t entry_first(size_t i) const;    // first draw label of the entry sequences of event i's screen
    Outcome back(int64_t Lp, int to, int64_t exit_len);
    struct Ev {
        int64_t Lp = 0;       // press label
        int to = kScreenTiles;
        bool fade = false;    // fade-out from fade_start (the previous screen) then black until first
        bool fadein = false;  // fade-in overlay of the new screen from first
        int64_t fade_start = 0;
        int64_t first = 0;    // first draw label of the new screen
        int64_t exit_at = 0;  // label where the previous screen's exit sequence starts (0 = none, the screen changes at first)
        bool back = false;    // CANCEL to this screen: the option pages under the popup do not enter again
    };
    struct Move {
        int64_t Lp;
        Field f;
        int v;
        int step = 0;   // course lists: direction
    };
    int current_screen() const;
    int64_t accept_from() const;  // earliest press label accepted on the current screen
    int field(Field f, int64_t L) const;
    std::vector<Ev> ev_;
    std::vector<Move> mv_;
    TestRaceRequest race_;
    int popup_default_ = 1;    // cursor of the shift assist question: 0 = YES, 1 = NO
};

}  // namespace garage
