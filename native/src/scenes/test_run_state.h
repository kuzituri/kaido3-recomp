#pragma once
// TEST RUN (screen 0x2A) timeline: state 0 = course tiles, state 1 = START POSITION / WEATHER, state 7 = shift assist popup,
// the 40-frame black fades and the race request. Spec: native/docs/scenes/tune_up.md sections 9 and 10.
// Labels: a press label Lp (the same clock as TuneUpTimeline / GarageTimeline), and the draw label L of the frame.
// Fade rule as GARAGE CANCEL (garage_state.h): fade-out k = L - Lp, A = floor(128 k / 40), black from k = 40.
#include <cstdint>
#include <vector>

namespace garage {

enum class TestMode { kTune, kTest, kBlack };  // what the frame shows: TUNE UP path, TEST RUN screen, black

constexpr int kTestTiles = 4;               // tiles 0..3 (only tile 0 leads anywhere for now)
constexpr int64_t kTestFadeLen = 40;        // black fade length (oracle F3110..F3150 for a press at F3107)
constexpr int64_t kTestBlack = 10;          // FIT: black hold after the fade (oracle F3150..F3159), then the fade-in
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

// Screen ids of the state machine (the oracle's state numbers, tune_up.md 9.2).
constexpr int kScreenTiles = 0;
constexpr int kScreenCourse = 1;
constexpr int kScreenPopup = 7;
constexpr int kScreenTune = -1;   // back on TUNE UP (screen 0x2C)
constexpr int kScreenRace = -2;   // black, race (screen 0x34) requested

struct TestRunView {
    TestMode mode = TestMode::kTune;
    int screen = kScreenTiles;     // valid when mode == kTest
    int64_t first = 0;             // first draw label of the shown screen (its entry sequences start here)
    bool pressed = false;          // the TEST RUN press has happened (TUNE UP under the fade-out has no highlight)
    int a128 = 0;                  // black overlay alpha over the drawing (0 = none, 128 = black)
    int tile = 0;                  // state 0 cursor
    int dir = 0;                   // state 1: START POSITION direction, 0 CLOCK WISE, 1 ANTI CLOCK WISE
    int sel = 0;                   // state 1 row: 0 START POSITION, 1 WEATHER
    int popup = 1;                 // popup cursor: 0 YES, 1 NO (default NO with shift assist off, tune_up.md 9.3)
    int64_t course_first = 0;      // popup: first draw label of the state 1 screen under it
    int64_t back_first = 0;        // first draw label of the TEST RUN visit: the backdrop (19601) animations run from here across states
    int64_t exit_c = -1;           // state 0 leaving: counter of its exit sequence 0x26D (-1 = not leaving)
    bool help_next = false;        // exit gap: the next screen's help text already replaced the old one
    bool confirmed = false;        // popup answered (OK): the gold cursor bar is off during the fade (oracle F4071..)
    int64_t blink_origin = -1;     // label of the last cursor move (blink phase reset)
};

// The race request (state 7 OK): the inputs the race screen (0x34) starts with.
struct TestRaceRequest {
    int tile = 0;       // 0 = TEST COURSE (oval)
    int dir = 0;        // 0 CLOCK WISE, 1 ANTI CLOCK WISE
    int weather = 0;    // 0 FINE (the only weather of the test course in the oracle run)
    bool shift_assist = false;
};

class TestRunTimeline {
public:
    enum class Cmd { kLeft, kRight, kUp, kDown, kOk, kCancel };
    enum class Outcome { kNone, kMoved, kScreen, kBackToTune, kRaceRequested };

    // OK on TUNE UP row 4 (TEST RUN) at press label Lp: 40-frame fade out of TUNE UP, then state 0.
    void enter(int64_t Lp);
    // Applies a press with label Lp. Presses inside a transition or before the input opens are refused.
    Outcome press(int64_t Lp, Cmd cmd);
    TestRunView view(int64_t L) const;
    // True while the TEST RUN screen or its fades are on screen; false once the back fade-in has finished.
    bool active(int64_t L) const;
    // Set by the race request (state 7 OK) for the log of the race hook.
    TestRaceRequest race() const { return race_; }
    // First draw label of the TUNE UP rebuilt by CANCEL on state 0 (-1 when none).
    int64_t back_first() const;

private:
    enum Field { kFieldTile, kFieldDir, kFieldSel, kFieldPopup };
    struct Ev {
        int64_t Lp = 0;       // press label
        int to = kScreenTiles;
        bool fade = false;    // fade-out from fade_start (the previous screen) then black until first
        bool fadein = false;  // fade-in overlay of the new screen from first
        int64_t fade_start = 0;
        int64_t first = 0;    // first draw label of the new screen
        int64_t exit_at = 0;  // label where the previous screen's exit sequence starts (0 = none, the screen changes at first)
    };
    struct Move {
        int64_t Lp;
        Field f;
        int v;
    };
    int current_screen() const;
    int64_t accept_from() const;  // earliest press label accepted on the current screen
    int field(Field f, int64_t L) const;
    std::vector<Ev> ev_;
    std::vector<Move> mv_;
    TestRaceRequest race_;
};

}  // namespace garage
