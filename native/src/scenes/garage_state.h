#pragma once
// GARAGE (screen 0x0A) timeline, cursor and CANCEL fade as a function of the reference label L (garage_render.md 11).
// Same label convention as HOME (home_state.h): a pad press at vsync V has label Lp = V + 1, and every effect is a
// function of L. E = the first GARAGE draw label = ctor + 1, where ctor is the oracle's state-enter tick (= HOME OK
// label + 53, garage_render.md 11.2). So the oracle's c = tick - ctor equals L - E + 1.
//
// Timing (garage_render.md 11.2, FACT on frames_garage_menu and frames_garage_reenter):
//   E .. E+17  (c = 1..18)  fade-in overlay, A = int(128 (20 - c) / 20); no overlay from c = 19 (E+18).
//   E+36       (c = 37)     label 983 + cursor and the highlight (blink from alpha 1.0) appear; input accepted
//                           (first entry tick 2130 = label 2130 in the native log).
//   CANCEL     at label Lp: 40-frame fade-out (A = floor(128 k / 40), k = L - Lp), then HOME is rebuilt at
//              exit = Lp + 40 + rebuild_delay() (garage_render.md 11.4: 40-frame fade + 14 black frames).
// LEFT / RIGHT step over the 9 items with wrap (8 -> 0, 0 -> 8); OK works on PLAYER'S CAR and TUNE UP.

#include "scenes/load_waits.h"

#include <cstdint>
#include <vector>

namespace garage {

constexpr int kItems = 9;                 // icon row: PLAYER'S CAR .. DOLL (garage.md 11.2)
constexpr uint32_t kMaskAll = 0x1FF;      // all 9 enabled (oracle save: sys+0xCDC & 0xF != 0)
constexpr int64_t kFadeInLen = 20;        // fade-in overlay length (mgr+0x48 = 0x14)
constexpr int64_t kVisualC = 36;          // label and highlight from E + 36 (oracle c = 37, garage_render.md 11.2)
constexpr int64_t kInputC = 36;           // input accepted from E + 36 (oracle c = 37: P[0] = 1 at tick ctor + 37)
constexpr int64_t kCancelFade = 40;       // CANCEL fade-out length (target HOME 0x0D, a2 = 1)
// HOME first draw label = CANCEL press + 40 (fade end) + rebuild_delay(): the oracle's 40-frame fade-out is followed by
// 14 black frames (F 3990..4003 for the press at tick 3960, garage_render.md 11.4).
inline int64_t rebuild_delay() { return load_waits::frames(14, 1); }
constexpr int kBlinkPeriod = 31;          // highlight blink period (home.md 10.4, garage_render.md 6)
constexpr uint32_t kLabelMsg0 = 983;      // item label message = 983 + cursor (garage.md 11.2)
constexpr uint32_t kHelpMsg0 = 2827;      // item help message = 2827 + cursor
constexpr int kPlayersCarItem = 0;        // item 0 = PLAYER'S CAR: OK opens screen 0x19 (car_select.md)
constexpr int kPrizeInfoItem = 6;         // item 6 = PRIZE INFO: OK opens screen 0x1B (info_screens.md)
constexpr int kCourseInfoItem = 7;        // item 7 = COURSE INFO: OK opens screen 0x04 (info_screens.md)
constexpr int kRivalInfoItem = 4;         // item 4 = RIVAL INFO: OK opens screen 0x24 (info_screens.md)
constexpr int kSponsorInfoItem = 5;       // item 5 = SPONSOR INFO: OK opens screen 0x28
constexpr int kStatePlayerItem = 3;       // item 3 = STATE PLAYER: OK opens screen 0x29 (info_screens.md)
constexpr int kTuneUpItem = 1;            // item 1 = TUNE UP: OK opens screen 0x2C (garage.md 11.7, tune_up.md 8)
constexpr int kDollItem = 8;              // item 8 = DOLL: OK opens screen 0x05 (garage_doll.md)

struct GarageState {
    int cursor = 0;
    bool ui_visible = false;    // label and highlight shown (L >= E + 35)
    int64_t blink_origin = -1;  // label of the last blink phase reset (-1 = none yet)
    int64_t blink_L = 0;        // label the blink is evaluated at (frozen during the CANCEL fade or the OK exit)
    int64_t fade_k = -1;        // CANCEL fade k = L - Lp (>= 0), -1 = no fade
    int64_t ok_label = -1;      // OK on an item: label of the press once L >= it (exit seq 387 runs from here), else -1
};

class GarageTimeline {
public:
    enum class Cmd { kLeft, kRight, kUp, kDown, kOk, kCancel };

    // E = first draw label; cursor0 = the cursor on entry (0 when coming from HOME, garage.md 11.2).
    void reset(int64_t enter, int cursor0 = 0, uint32_t mask = kMaskAll);
    // Applies a press with label Lp. Returns true when the state changed. Presses before E + 36 and after CANCEL
    // are ignored.
    bool press(int64_t Lp, Cmd cmd);
    GarageState state(int64_t L) const;

    int cursor() const { return moves_.empty() ? cur0_ : moves_.back().to; }
    bool cancelled() const { return cancel_ >= 0; }
    int64_t cancel_label() const { return cancel_; }                          // -1 = no CANCEL
    int64_t exit_label() const { return cancel_ >= 0 ? cancel_ + kCancelFade + rebuild_delay() : -1; }
    int64_t enter() const { return enter_; }
    // OK on PLAYER'S CAR or TUNE UP: the label of the press (-1 = none). After it the timeline takes no input.
    int64_t ok_label() const { return ok_; }
    static bool opens_info(int item) { return item == kStatePlayerItem || item == kPrizeInfoItem || item == kCourseInfoItem || item == kRivalInfoItem || item == kSponsorInfoItem; }   // fades to one of info_screens.h
    // Back from TUNE UP (CANCEL there): GARAGE takes input again, the cursor stays on TUNE UP.
    void resume() { ok_ = -1; }

private:
    struct Move {
        int64_t Lp;
        int to;
    };
    int step(int cur, int d) const;  // next enabled item in direction d, with wrap

    int64_t enter_ = 0;
    int cur0_ = 0;
    uint32_t mask_ = kMaskAll;
    std::vector<Move> moves_;
    int64_t cancel_ = -1;
    int64_t ok_ = -1;
};

}  // namespace garage
