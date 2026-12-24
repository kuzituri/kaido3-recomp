#pragma once
// TUNE UP (screen 0x2C) timeline: the cursor over the five icons, LEFT / RIGHT with wrap, the PARTS LIBRARY sub menu
// (state 1, package 19568), CANCEL back to GARAGE, OK. Spec: native/docs/scenes/tune_up.md (sections 8 and 10).
// Same label convention as garage_state.h (press label Lp, draw label L).
// Rows: 0 SETTING, 1 ROM SETTING, 2 PARTS LIBRARY, 3 NUMBER PLATE, 4 TEST RUN.

#include <cstdint>
#include <vector>

namespace garage {

constexpr int kTuneItems = 5;
constexpr int kTuneSubItems = 3;   // 0 EQUIPMENT, 1 SCRAP PARTS, 2 TAKE OFF PARTS
// First TUNE UP draw label = GARAGE OK label + kTuneBuildAfterOk (FIT, not read from the game): the GARAGE stats block and the
// title bar switch at oracle state F2410 (L 2421 = OK 2401 + 20); icons, bar and blink are timed from this label.
constexpr int64_t kTuneBuildAfterOk = 20;
// Input open at build + 33 (tune_up.md 8.5: entry seq 0x1E5 is 33 labels long; the input follows the entry).
constexpr int64_t kTuneInputC = 33;
constexpr int kTuneBlinkPeriod = 31;  // highlight blink period, as the GARAGE / HOME kit (garage_state.h)
// The first blink phase reset is kTuneBlinkDelay labels after the input opens. FIT on the oracle (SETTING icon
// brightness, per-parity rows of F2445..2565 folded on the 31-label period); not read from the game.
constexpr int64_t kTuneBlinkDelay = 1;

// Sub menu (state 1) sequence lengths (tune_up.md 8.5).
constexpr int64_t kTuneSubIconsOut = 18;   // 0x1E7 (17), the plates start one label later
constexpr int64_t kTuneSubSlide = 10;      // 0x1E8 / 0x1E9
constexpr int64_t kTuneSubPlatesIn = 18;   // 0x216
constexpr int64_t kTuneSubPlatesOut = 18;  // 0x217
constexpr int64_t kTuneSubInputC = kTuneSubIconsOut + kTuneSubPlatesIn;
constexpr int64_t kTunePopupIn = 17;       // 19306 seq 0x8
constexpr int64_t kTunePopupOut = 15;      // 19306 seq 0x9

enum class TuneUpSub { kIcons, kEnter, kMenu, kExit, kPopup };

struct TuneUpState {
    int cursor = 0;
    bool ui_visible = false;    // highlight shown (L >= build + kTuneInputC)
    int64_t blink_origin = -1;  // label of the last blink phase reset (-1 = none)
    bool hl_off = false;        // highlight hidden (OK on TEST RUN: the screen fades out without it)
    int64_t blink_L = 0;        // label the blink is evaluated at

    // Sub menu (state 1, PARTS LIBRARY).
    TuneUpSub sub_mode = TuneUpSub::kIcons;
    bool icon_popup = false;    // OK-only popup over state 0 (e.g. rival car refusal on NUMBER PLATE)
    bool sub_return = false;    // true when TUNE UP was re-entered straight into the sub menu
    int sub_row = 0;            // 0..2
    int64_t sub_from = -1;      // label of OK on icon 2 (or build label on return)
    int64_t sub_exit_from = -1; // label of CANCEL in state 1
    int64_t sub_blink = -1;     // highlight blink origin for state 1
    int64_t popup_from = -1;
    int64_t popup_out = -1;
    uint32_t popup_msg = 0;
};

class TuneUpTimeline {
public:
    enum class Cmd { kLeft, kRight, kUp, kDown, kOk, kCancel };

    // build = first TUNE UP draw label; cursor0 = cursor on entry (0 = SETTING, oracle F2445).
    void reset(int64_t build, int cursor0 = 0);
    // Re-enter TUNE UP directly in the PARTS LIBRARY sub menu (back from screen 0x17).
    void reset_sub(int64_t build, int sub_row);
    // Show an OK-only popup (19306) over the sub menu.
    void open_sub_popup(int64_t Lp, uint32_t msg);
    // Show an OK-only popup (19306) over the icon row (state 0).
    void open_icon_popup(int64_t Lp, uint32_t msg);
    // Applies a press with label Lp. Returns true when the press is accepted.
    bool press(int64_t Lp, Cmd cmd);
    TuneUpState state(int64_t L) const;
    int cursor() const { return moves_.empty() ? cur0_ : moves_.back().to; }
    int sub_row() const { return sub_row_; }
    bool in_sub(int64_t L) const { return state(L).sub_mode != TuneUpSub::kIcons; }
    bool sub_popup_open(int64_t L) const { return state(L).sub_mode == TuneUpSub::kPopup; }
    int64_t build() const { return build_; }

private:
    struct Move {
        int64_t Lp;
        int to;
    };
    int64_t build_ = 0;
    int cur0_ = 0;
    std::vector<Move> moves_;

    bool sub_active_ = false;
    bool sub_return_ = false;
    int sub_row_ = 0;
    int64_t sub_from_ = -1;
    int64_t sub_exit_from_ = -1;
    int64_t sub_blink_ = -1;
    int64_t icons_back_at_ = -1;
    int64_t popup_from_ = -1;
    int64_t popup_out_ = -1;
    uint32_t popup_msg_ = 0;
    bool icon_popup_ = false;
};

}  // namespace garage
