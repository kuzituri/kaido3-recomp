#pragma once
// TUNE UP (screen 0x2C) timeline: the cursor over the five icons, LEFT / RIGHT with wrap, CANCEL back to GARAGE, OK.
// Spec: native/docs/scenes/tune_up.md (sections 8 and 10). Same label convention as garage_state.h (press label Lp,
// draw label L). Rows: 0 SETTING, 1 ROM SETTING, 2 PARTS LIBRARY, 3 NUMBER PLATE, 4 TEST RUN.

#include <cstdint>
#include <vector>

namespace garage {

constexpr int kTuneItems = 5;
// First TUNE UP draw label = GARAGE OK label + kTuneBuildAfterOk (FIT, not read from the game): the GARAGE stats block and the
// title bar switch at oracle state F2410 (L 2421 = OK 2401 + 20); icons, bar and blink are timed from this label.
constexpr int64_t kTuneBuildAfterOk = 20;
// Input open at build + 33 (tune_up.md 8.5: entry seq 0x1E5 is 33 labels long; the input follows the entry).
constexpr int64_t kTuneInputC = 33;
constexpr int kTuneBlinkPeriod = 31;  // highlight blink period, as the GARAGE / HOME kit (garage_state.h)
// The first blink phase reset is kTuneBlinkDelay labels after the input opens. FIT on the oracle (SETTING icon
// brightness, per-parity rows of F2445..2565 folded on the 31-label period); not read from the game.
constexpr int64_t kTuneBlinkDelay = 1;

struct TuneUpState {
    int cursor = 0;
    bool ui_visible = false;    // highlight shown (L >= build + kTuneInputC)
    int64_t blink_origin = -1;  // label of the last blink phase reset (-1 = none)
    bool hl_off = false;        // highlight hidden (OK on TEST RUN: the screen fades out without it)
    int64_t blink_L = 0;        // label the blink is evaluated at
};

class TuneUpTimeline {
public:
    enum class Cmd { kLeft, kRight, kOk, kCancel };

    // build = first TUNE UP draw label; cursor0 = cursor on entry (0 = SETTING, oracle F2445).
    void reset(int64_t build, int cursor0 = 0);
    // Applies a press with label Lp. Returns true when the press is accepted: a cursor move, or CANCEL (the scene
    // then returns to GARAGE). OK returns false for every row for now (see the TODO in the .cpp).
    bool press(int64_t Lp, Cmd cmd);
    TuneUpState state(int64_t L) const;
    int cursor() const { return moves_.empty() ? cur0_ : moves_.back().to; }
    int64_t build() const { return build_; }

private:
    struct Move {
        int64_t Lp;
        int to;
    };
    int64_t build_ = 0;
    int cur0_ = 0;
    std::vector<Move> moves_;
};

}  // namespace garage
