#pragma once
// HOME cursor, art cross-fade, blink phase and OK-fade as a function of the reference label L (home.md section 10).
// Same rules as native/tools/home_scene.py (HomeTimeline); the Python reference scores this timeline.
//
// A pad press at vsync V has label Lp = V + 1 (the press label). Its effect starts at L = Lp: every effect is a
// function of c = L - Lp. Presses before first + 62 (input open) are ignored, and after an accepted OK on
// GARAGE (cursor 0) nothing is accepted.
#include "scenes/load_waits.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace home {

struct HomeState {
    int cursor = 0;             // item index (0..7, 8-icon variant; 0..6 for 7 icons); TIE-UP SPONSOR (3) is skipped
    int art_from = -1;          // cursor before the last move: the old art layer (cmd 48); -1 = no move yet
    int64_t art_c = -1;         // c = L - Lp of the last move (cross-fade sequence 903, alpha 0 from c = 10); -1 = none
    int64_t blink_origin = -1;  // label of the last blink phase reset (k = 0, alpha 1.0); -1 = no blink yet
    int64_t blink_L = 0;        // label at which the blink is evaluated (frozen at Lp - 1 during the OK-fade)
    bool hl_visible = true;     // gold highlight shown (hidden from Lp + 1 of the OK)
    int64_t fade_k = -1;        // OK-fade k = L - Lp (>= 0); -1 = no fade
    bool garage = false;        // GARAGE placeholder (black) from Lp + 53
};

class HomeTimeline {
public:
    static constexpr int64_t kUnlock = 62;     // input open from label first + 62
    static constexpr int64_t kFadeLen = 40;    // overlay A = floor(128 k / 40), black from k = 40
    static int64_t theater_at() { return load_waits::frames(68, kFadeLen + 1); }  // the same of KAIDO THEATER
    static int64_t option_at() { return load_waits::frames(62, kFadeLen + 1); }   // the same of OPTION
    static int64_t shop_at() { return kFadeLen + load_waits::frames(10, 1); }     // the same of MYSTERIOUS SHOP
    static int64_t day_shop_at() { return kFadeLen + load_waits::frames(24, 1); } // day HOME -> SHOP menu (0x27)
    static int64_t go_pass_at() { return kFadeLen + load_waits::frames(1, 1); }   // night HOME -> GO PASS (0x0B): 40-frame fade-out
    static int64_t end_game_at() { return kFadeLen + load_waits::frames(6, 1); }   // the mode select after END GAME
    static int64_t night_at() { return kFadeLen + load_waits::frames(6, 1); }      // GO NIGHT TIME load wait
    static int64_t garage_at() { return load_waits::frames(53, kFadeLen + 1); }   // first GARAGE draw, from Lp

    enum class Cmd { kLeft, kRight, kCancel, kOk };

    // blink_origin < 0: default origin first + 62 (the unlock label).
    void reset(int64_t first, bool n8, int cursor0 = 0, int64_t blink_origin = -1, bool night = true, bool no_car = false);
    void reset_blink(int64_t Lp) { origins_.push_back(Lp); }
    // Applies a press with label Lp (edge press, one per tick). Returns true when the press changed the state.
    bool press(int64_t Lp, Cmd cmd);
    HomeState state(int64_t L) const;

    bool fading() const { return fade_ >= 0; }
    bool night() const { return night_; }
    bool no_car() const { return no_car_; }
    uint32_t enable_mask() const;
    int64_t fade_label() const { return fade_; }                                     // -1 = no fade
    int64_t next_label() const { return fade_ >= 0 ? fade_ + (theater() ? theater_at() : option() ? option_at() : shop() ? shop_at() : tie_up() ? shop_at() : day_shop() ? day_shop_at() : go_pass() ? go_pass_at() : day_switch() ? night_at() : garage_at()) : -1; }   // first label of the item's screen, -1 = no fade
    bool shop() const { return night_ && cursor() == 1; }                              // MYSTERIOUS SHOP (night only)
    bool day_shop() const { return !night_ && cursor() == 1; }                         // SHOP menu (day only, screen 0x27)
    bool go_pass() const { return night_ && cursor() == 2; }                           // GO PASS (night only, screen 0x0B)
    bool tie_up() const { return !night_ && cursor() == 3; }                           // TIE-UP SPONSOR (day only, screen 0x2B)
    bool day_result() const { return night_ && cursor() == 4; }                        // GO DAY TIME -> TODAY'S RESULT
    bool day_switch() const { return !night_ && cursor() == 4; }                       // GO NIGHT TIME -> night HOME
    bool theater() const { return n8_ && cursor() == 6; }                              // KAIDO THEATER
    bool option() const { return cursor() == 5; }                                      // OPTION
    bool end_game() const { return cursor() == (n8_ ? 7 : 6); }                        // END GAME (last icon)
    int cursor() const { return moves_.empty() ? cur0_ : moves_.back().to; }

private:
    struct Move {
        int64_t Lp;
        int from;
        int to;
    };
    int step(int cur, int d) const;  // FUN_001ED560: next set bit of the item mask in direction d, with wrap

    int64_t first_ = 0;
    bool n8_ = true;
    bool night_ = true;
    bool no_car_ = false;
    int cur0_ = 0;
    std::vector<Move> moves_;
    std::vector<int64_t> origins_;
    int64_t fade_ = -1;
};

// Night HOME END GAME confirmation popup (screen 0x0D states 2 / 3, TOC 19307, native/docs/scenes/end_game.md).
struct EndGamePopup {
    enum class State { kNone, kAsk1, kAsk2 };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };

    State state = State::kNone;
    int cursor = 1;            // 0 = YES, 1 = NO (night scr+0x104)
    int64_t dlg_from = -1;     // label when the open sequence started
    int64_t dlg_out = -1;      // label when the close sequence started (-1 = not closing)
    State dlg_next = State::kNone;
    int next_cursor = 1;
    int64_t blink_from = 0;
    int64_t leave_at = -1;     // Q2 OK: 40-label fade to mode select (NO) or save screen (YES)
    bool save = false;         // true when Q2 answered YES (fade to save screen)
    int64_t ask_in = 26;       // 19307 seq 0xA length
    int64_t ask_out = 24;      // 19307 seq 0xB length

    void reset(int64_t in_len = 26, int64_t out_len = 24);
    void open(int64_t L);
    // Returns true when the popup finishes closing back to the icon row.
    bool update(int64_t L);
    Event tick(int64_t L, uint16_t edges);

    bool active() const { return state != State::kNone; }
    bool steady(int64_t L) const { return active() && leave_at < 0 && dlg_out < 0 && L >= dlg_from + ask_in; }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + HomeTimeline::end_game_at() : -1; }
};

// The picture is kDisplayLag labels behind the input: keep popup states of the last labels.
struct EndGameLog {
    std::array<EndGamePopup, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const EndGamePopup& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const EndGamePopup& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace home
