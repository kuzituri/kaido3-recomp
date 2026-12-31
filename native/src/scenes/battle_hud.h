#pragma once
// Battle HUD, CONCLUDE banner, battle result page and post-race popup (native/docs/scenes/battle_hud.md).
// Uses motion bank TOC 19077, race messages TOC 19076 (>= 709) / 19074 (< 709), and race fonts TOC 19070 / 19071.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "game/record_tour.h"
#include "game/battle.h"
#include "input/pad_state.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/mode_select_art.h"
#include "ui/gs_draw.h"
#include "ui/ui_resource.h"
#include "vfs/file_source.h"

namespace race {

class ReplaySave;

struct BattleHudState {
    int32_t sp[2] = {12000, 12000};
    int32_t trail[2] = {0, 0};
    float dist[2] = {0.0f, 0.0f};
    float race_length = 1.0f;
    int64_t warn_c[2] = {-1, -1};      // kinds 3 and 4: frames since the numbers began to flash (distance left, gap), -1 = steady
    float gap_m = 0.0f;                // player progress - rival progress (negative = rival ahead)
    int64_t clock_ticks = 0;           // 1/60 s ticks, frozen at end
    float player_pos[3] = {};
    float player_rot[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    float rival_pos[3] = {};
    float rival_rot[9] = {0, 0, -1, 0, 1, 0, 1, 0, 0};
    int rival_id = 0;
    int battle_kind = 0;               // desc+0xED0
    int course = 0;                    // desc+4
    int dir = 0;                       // desc+5
    int weather = 0;                   // desc+6
    int night = 0;                     // desc+7
    bool ended = false;
    bool player_won = false;
    bool solo = false;                 // PRACTICE: no rival, the page of TIME ATTACK
    bool gymkhana = false;             // GYMKHANA: no course map or progress bar (RaceHud draws plan and top panel)
    bool alone = false;                // no rival on the road: PRACTICE, battles of kinds 1 and 2
    bool ghost = false;                // alone, but the recorded run of the rival is shown
    int points = -1;                   // CA ATTACK: the total of the points, -1 = TIME ATTACK
    int64_t goal_ms = -1;              // solo: the time at the goal line
};

// Post-race banner (19212, section 5.2), result page (6.2) and popup (19221, 6.3) state machine.
class BattleResult {
public:
    enum class State {
        kDriving,
        kBanner,
        kResult,
        kTurn,   // RECORD TOUR: to another page behind the black
        kPopupIntro,
        kPopupInput,
        kPopupOutro,
        kFadeOut,
        kDone,
    };

    void reset(bool solo = false, bool category = false, bool no_save = false);
    bool no_save() const { return no_save_; }   // RIVAL BATTLE: REPLAY SAVE is pale
    bool icon_on(int i) const;                  // an icon of the popup that can be chosen
    void update(const PadFrame& in, bool ended, bool player_won);
    void set_replay() { replay_ = true; }   // of a replay: no banner
    bool replay() const { return replay_; }
    void reopen();                          // the popup after the replay or REPLAY SAVE, on the same item

    struct CategoryInfo {
        int table = 0;
        int event_index = 0;
        uint32_t name_msg = 0;
        int rank = 5;            // 0..4 = 1ST..5TH, 5 = OUT OF RANK, 6 = RETIRE
        int32_t prize_k = 0;     // units of 1,000 CP
        int32_t bonus_k = 0;
        int32_t c_exp = 0;       // shown C-EXP (non-zero only for 1ST)
        int kind = 1;            // 1 CA, 2 TA, 3 FL, 4 LF, 5 TAC, 7 GYM TA, 8 GYM CA
        int gym_level = 0;       // GYMKHANA level 0..9 (table == 3)
    };
    void set_category_info(const CategoryInfo& info) { cat_ = info; }
    const CategoryInfo& category_info() const { return cat_; }

    // TIME ATTACK of RECORD CHALLENGE: a page of its own, another one for the circuits, and a popup with five icons.
    struct RecordInfo {
        bool ca = false;                               // CA ATTACK: the sections are points
        int64_t time_ms = 0;                           // CA ATTACK: the whole time
        bool circuit = false;                          // one time instead of nine sections
        uint32_t car_kind = 0, maker = 0, model = 0;   // car_kind: 0 NORMAL, 1 PLAYER'S, 2 CUSTOM CAR
        std::vector<int64_t> sections, best;           // best: the sections of the record, empty = none
        int64_t loss_ms = 0, best_loss_ms = 0;
        int hits = 0, points = 0;
        std::string password;                          // 20 characters, empty = dashes
    };
    // RECORD TOUR: four pages one after the other and a popup with three icons.
    enum class TourPage { kPlayer, kStage, kTotal, kPlace };
    static constexpr int kTourRows = 6;   // of the tables
    struct TourInfo {
        int group = 0, stage = 0, place = 0, points = 0;
        uint32_t maker = 0, model = 0;
        std::vector<int64_t> sections, reference;
        int64_t loss_ms = 0;
        int hits = 0;
        bool retired = false;
        std::vector<game::TourEntry> order;    // of the stage
        std::vector<game::TourTotal> totals;   // with this stage
    };
    // VS BATTLE: a page that names the winner and a popup with three icons.
    struct VersusInfo {
        int winner = 0;          // 1, 2; 3 = nobody
        uint32_t mode_msg = 0;
    };
    void set_versus(const VersusInfo& info) { versus_on_ = true, versus_ = info; }
    bool versus() const { return versus_on_; }
    const VersusInfo& versus_info() const { return versus_; }
    void set_tour(const TourInfo& info);
    bool tour() const { return tour_on_; }
    const TourInfo& tour_info() const { return tour_; }
    TourPage tour_page() const { return tour_page_; }
    int tour_top() const { return tour_top_; }   // first row of the table
    void set_record(const RecordInfo& info) { record_on_ = true, record_ = info; }
    bool record() const { return record_on_; }
    const RecordInfo& record_info() const { return record_; }

    State state() const { return state_; }
    bool banner_active() const { return state_ == State::kBanner; }
    bool result_active() const {
        return state_ == State::kResult || state_ == State::kTurn || state_ == State::kPopupIntro || state_ == State::kPopupInput ||
               state_ == State::kPopupOutro || state_ == State::kFadeOut;
    }
    bool popup_active() const {
        return state_ == State::kPopupIntro || state_ == State::kPopupInput || state_ == State::kPopupOutro || popup_stays();
    }
    bool popup_stays() const { return state_ == State::kFadeOut && item() != 0; }   // RETRY, EXIT: it gets dark with the page
    bool popup_closes() const { return closing_; }   // back to the page
    bool done() const { return state_ == State::kDone; }
    bool player_won() const { return player_won_; }
    int64_t counter() const { return c_; }
    int64_t win_blink_c() const { return win_blink_c_; }
    int64_t popup_blink_c() const { return popup_blink_c_; }   // starts anew with every step of the cursor
    int popup_cursor() const { return popup_cursor_; }
    bool solo() const { return solo_; }
    bool category() const { return category_; }
    int item() const { return versus_on_ ? kVersusItems[popup_cursor_] : tour_on_ ? kTourItems[popup_cursor_] : record_on_ ? kRecordItems[popup_cursor_] : category_ ? (popup_cursor_ == 0 ? 0 : 2) : solo_ ? popup_cursor_ + 1 : popup_cursor_ == 0 ? 0 : popup_cursor_ + 1; }   // 0 CONTINUE, 1 RETRY, 2 REPLAY, 3 REPLAY SAVE, 4 EXIT
    int fade_a128() const;
    void open_retired();   // the page right after the race went dark, without a banner
    bool retired() const { return retired_; }   // REPLAY and REPLAY SAVE are dark

private:
    State state_ = State::kDriving;
    bool player_won_ = false;
    int64_t c_ = 0;
    int64_t win_blink_c_ = 0;
    int64_t popup_blink_c_ = 0;
    bool closing_ = false;
    bool replay_ = false;
    bool retired_ = false;
    int64_t fade_in_ = 0;   // ticks until the page has its full brightness
    int popup_cursor_ = 0;
    bool solo_ = false;                // popup type 1 (RETRY, REPLAY, REPLAY SAVE, EXIT) in place of 2 (CONTINUE, REPLAY, REPLAY SAVE)
    bool no_save_ = false;
    bool category_ = false;            // category race: CONTINUE and REPLAY only (no RETRY)
    CategoryInfo cat_{};
    static constexpr int kRecordItems[5] = {1, 2, 3, 5, 4};   // 5 = save the ghost
    bool record_on_ = false;
    static constexpr int kTourItems[3] = {2, 3, 6};   // 6 = NEXT STAGE
    bool tour_on_ = false;
    static constexpr int kVersusItems[3] = {1, 2, 4};
    bool versus_on_ = false;
    VersusInfo versus_;
    TourInfo tour_;
    TourPage tour_page_ = TourPage::kPlayer, tour_next_ = TourPage::kPlayer;
    int tour_top_ = 0;
    void open_tour_page(TourPage page);
    RecordInfo record_;
};

class BattleHud {
public:
    static uint32_t weather_name(int weather);   // message
    bool load(Renderer& r, const IFileSource& game, home::HomeArt& kit, int course, std::string& err);
    void unload(Renderer& r);

    void reset_trails();
    // FUN_001DAC50: update lost-SP trails once per race tick.
    void step_trails(const game::Battle& battle, bool hold);
    int32_t trail(int i) const { return (i >= 0 && i < 2) ? trail_[i] : 0; }

    // FUN_001DA700: the numbers that flash in a gap battle.
    static void step_warnings(BattleHudState& st);

    // Draws S..G bar (19190 parts 40..44), SP panel (19198; gap battles 19197) and course map (19194 + line/markers).
    void draw(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    // Draws CONCLUDE banner (19212), fade, result page (19214/19240/19225/19229) and popup (19221).
    void draw_overlay(const home::HomeArt& kit, const BattleHudState& st, const BattleResult& res,
                      const GpuTexture& fb, std::vector<GsDraw>& out) const;

    // The big word that comes over the race when it is over (19212); the value is its first frame.
    enum class Banner { kCleared = 0, kConclude = 2, kFailure = 4, kRetire = 6 };
    void draw_banner(const home::HomeArt& kit, int64_t c, Banner which, const GpuTexture& fb, std::vector<GsDraw>& out) const;

    // The pages of REPLAY SAVE (replay_save.cpp).
    void draw_replay_save(const home::HomeArt& kit, int64_t L, const ReplaySave& v, const GpuTexture& fb, std::vector<GsDraw>& out,
                          const BattleResult* record = nullptr) const;   // record: the look of RECORD CHALLENGE

private:
    struct MapTri {
        float x[3], z[3];
    };

    void draw_gap_panel(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_sp_panel(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_sg_bar(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_map(const home::HomeArt& kit, const BattleHudState& st, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_page_fade(const home::HomeArt& kit, const BattleResult& res, const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_record_result(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const BattleHudState& st, const BattleResult& res) const;
    void draw_tour_result(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const BattleHudState& st, const BattleResult& res) const;
    void draw_result(const home::HomeArt& kit, const BattleHudState& st, const BattleResult& res,
                     const GpuTexture& fb, std::vector<GsDraw>& out) const;
    void draw_popup(const home::HomeArt& kit, const BattleResult& res, const GpuTexture& fb, std::vector<GsDraw>& out) const;

    void draw_replay_panel(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplaySave& v) const;
    void draw_replay_list(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const ReplaySave& v) const;

    std::vector<uint16_t> raw_msg(const home::HomeArt& kit, uint32_t mid) const;
    std::vector<uint32_t> plain_msg(const home::HomeArt& kit, uint32_t mid) const;
    std::vector<uint32_t> format_msg(const home::HomeArt& kit, uint32_t mid,
                                     const std::vector<std::vector<uint32_t>>& sargs,
                                     const std::vector<int>& iargs = {}) const;
    const GpuTexture* cell_tex(int big, uint32_t code, int bank) const;
    // The last tail glyphs take tail_bank.
    void draw_text_box(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, uint32_t part,
                       double gx, double gy, const std::vector<uint32_t>& codes, int bank, int force_big = -1, size_t tail = 0, int tail_bank = 0) const;
    void play_seq(const home::HomeArt& kit, home::HomeArt::Ctx& cx, uint32_t pkid, int seq_id, int64_t cc, bool loop) const;

    bool loaded_ = false;
    int course_ = -1;
    uint32_t course_name_toc_ = 0;
    Renderer* r_ = nullptr;
    UiMessages msgs_race_;             // TOC 19076 (ids >= 709)
    std::vector<uint8_t> f70_, f71_;   // TOC 19070 (22 px), TOC 19071 (16 px)
    std::map<int, modesel::MotionSeq> seqs_;
    std::vector<MapTri> map_line_;
    GpuTexture map_rt_;   // the lines of the map, at their place on the screen
    std::vector<MapTri> map_arrow_;
    mutable std::map<std::tuple<int, uint32_t, int>, GpuTexture> cell_cache_;

    int32_t prev_sp_[2] = {12000, 12000};
    int32_t trail_[2] = {0, 0};
    bool trail_flag_[2] = {false, false};
};

}  // namespace race
