#pragma once
// TIE-UP SPONSOR (screen 0x2B, day HOME icon 3, native/docs/scenes/tieup_sponsor.md):
// list of known sponsors, cancel contract, battle page, HELP, shift assist, result pages, full-contracts replace flow.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "input/pad_state.h"
#include "render/gs_batch.h"
#include "render/renderer.h"
#include "scenes/garage3d.h"
#include "scenes/home_art.h"
#include "scenes/rival_info.h"
#include "scenes/sponsor_info.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace tieup {

// Result of a sponsor test (FUN_0022C2F0 case 3): returns 0 (success), 1 (failure), or 2 (16 contracts already).
int apply_sponsor_result(saveio::SaveData& save, int sponsor, int rival_id, bool won);

// Sequence lengths read from the motion bank (19297); defaults are fallbacks only.
struct SeqLens {
    int64_t back_in = 50;           // 19449 seq 0x15B
    int64_t panel_in = 50;          // 19450 seq 0x134
    int64_t panel_out = 20;         // 19450 seq 0x135
    int64_t logos_in = 50;          // 19451 seq 0x136
    int64_t logos_out = 20;         // 19451 seq 0x137
    int64_t logos_turn = 6;         // 19451 seq 0x138 / 0x139
    int64_t names_turn = 11;        // 19450 seq 0x14B / 0x14C
    int64_t battle_bg_in = 30;      // 19456 seq 0x13E
    int64_t battle_bg_loop = 60;    // 19456 seq 0x15A
    int64_t battle_icons_in = 30;   // 19452 seq 0x13A
    int64_t battle_icons_out = 20;  // 19452 seq 0x13B
    int64_t battle_data_in = 30;    // 19453 seq 0x13C
    int64_t battle_data_out = 20;   // 19453 seq 0x13D
    int64_t help_in = 26;           // 19457 seq 0x143
    int64_t help_out = 20;          // 19457 seq 0x144
    int64_t logo_in = 30;           // 19458 seq 0x145
    int64_t logo_out = 20;          // 19458 seq 0x146
    int64_t success_in = 30;        // 19454 seq 0x13F
    int64_t success_out = 20;       // 19454 seq 0x140
    int64_t success_loop = 60;      // 19454 seq 0x14F
    int64_t failure_in = 30;        // 19455 seq 0x141
    int64_t failure_out = 20;       // 19455 seq 0x142
    int64_t notmade_in = 30;        // 19459 seq 8
    int64_t notmade_out = 20;       // 19459 seq 9
    int64_t full_in = 30;           // 19460 seq 0x150
    int64_t full_out = 20;          // 19460 seq 0x151
    int64_t notice_in = 17;         // 19306 seq 0x8
    int64_t notice_out = 15;        // 19306 seq 0x9
    int64_t ask_in = 26;            // 19307 seq 0xA
    int64_t ask_out = 24;           // 19307 seq 0xB
};

struct TieUp {
    enum class State {
        kList = 0,
        kNone = 1,
        kRefused = 2,
        kAskEnd = 3,
        kEnded = 4,
        kBattle = 5,
        kAssist = 6,
        kHelp = 7,
        kFailure = 8,
        kFull = 9,
        kNotMade = 0xA,
        kChoose = 0xB,
        kAskReplace = 0xC,
        kReplaced = 0xD,
        kSuccess = 0xE,
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel };

    static constexpr int kMaxKnown = 40;
    static constexpr int kMaxContracts = 16;
    static constexpr int64_t kFadeOut = 40, kFadeIn = 20;

    static bool is_known(const saveio::SaveData& s, int id);
    static bool is_contracted(const saveio::SaveData& s, int id);

    void open(int64_t first, const saveio::SaveData& save, int cursor_sponsor = 0);
    // kind: 0 -> kSuccess, 1 -> kFailure, 2 -> kFull.
    void open_result(int64_t first, const saveio::SaveData& save, int kind, int sponsor);
    // Re-enter the battle page after COURSE DATA with cursor on icon 1 and entry sequences playing.
    void return_from_course(int64_t first, const saveio::SaveData& save);
    void update(int64_t L, saveio::SaveData* save);
    Event tick(int64_t L, uint16_t edges, uint16_t pressed, saveio::SaveData* save,
               const garage::SponsorTable* sponsors = nullptr, const garage::RivalTable* rivals = nullptr);

    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFadeOut : -1; }
    int64_t battle_label() const { return battle_out >= 0 ? battle_out + kFadeOut : -1; }
    int64_t course_label() const { return course_out >= 0 ? course_out + kFadeOut : -1; }
    int64_t race_label() const { return race_out >= 0 ? race_out + kFadeOut : -1; }

    int64_t list_in_len() const { return std::max(lens.panel_in, lens.logos_in); }
    int64_t battle_in_len() const { return std::max(lens.battle_icons_in, lens.battle_data_in); }
    int64_t page_in_len(State s) const;
    int64_t page_out_len(State s) const;
    bool list_open_at(int64_t L) const { return !list_enter || L > list_from + list_in_len(); }
    bool battle_open_at(int64_t L) const { return !battle_enter || L > battle_from + battle_in_len(); }
    bool turning(int64_t L, int64_t length) const { return turn >= 0 && L >= turn && L < turn + length; }
    int active_count() const { return is_choose_group() ? contract_count : known_count; }
    int active_cursor() const { return is_choose_group() ? choose_cursor : cursor; }
    int shown_index(int64_t L, int64_t length) const { return turning(L, length) ? before : active_cursor(); }
    int sponsor_at_list(int idx) const;
    int current_sponsor() const { return sponsor_at_list(active_cursor()); }
    bool display_contracted(int id) const { return id >= 0 && id < kMaxKnown && ((display_mask >> id) & 1ull) != 0; }
    bool is_list_group() const { return state == State::kList || state == State::kRefused || state == State::kAskEnd || state == State::kEnded; }
    bool is_choose_group() const { return state == State::kChoose || state == State::kAskReplace || state == State::kReplaced; }
    bool list_visible() const { return is_list_group() || is_choose_group(); }
    bool battle_visible() const { return state == State::kBattle || state == State::kAssist || state == State::kHelp; }

    void refresh_known(const saveio::SaveData& s);
    void refresh_contracts(const saveio::SaveData& s);
    void fill_battle_data(const garage::RivalTable* rivals);

    SeqLens lens;
    bool battle_built = true;

    State state = State::kList;
    State dlg_next = State::kList;
    State page_next = State::kList;

    std::array<uint8_t, kMaxKnown> known{};           // scr+0x220[40], 0xFF = none
    std::array<uint8_t, kMaxContracts> contracts{};   // scr+0x248[16], 0xFF = none
    int known_count = 0;                              // scr+0x200
    int contract_count = 0;                           // count shown as n/16 (refreshed on list re-entry)
    uint64_t display_mask = 0;                        // contracted bits snapshot for badge/help on list
    int cursor = 0;                                   // scr+0x1EC (index in known)
    int choose_cursor = 0;                            // scr+0x1F4 (index in contracts)
    int result_sponsor = 0;                           // sponsor id of kSuccess / kFailure / kFull / kNotMade
    int before = 0;                                   // index before the last turn
    int dir = 0;                                      // -1 left, +1 right
    int ask = 0;                                      // scr+0x1F2: 0 = YES, 1 = NO
    int assist = 0;                                   // scr+0x1F1: 1 = shift assist ON (YES), 0 = OFF (NO)
    int written = 0;

    // Battle page fields (states 5, 6, 7)
    int battle_sponsor = -1;
    int battle_rival = -1;                            // 0x18D + n (sponsor +0x22)
    int battle_car = -1;                              // 0x165 + m (sponsor +0x20)
    int battle_cursor = 0;                            // scr+0x1F0: 0 GO BATTLE, 1 COURSE DATA
    int battle_kind = 0;                              // raw_row(rival)[0x30]
    int battle_course = 0;                            // raw_row(rival)[0x48]
    bool battle_uphill = false;
    int32_t battle_target_frames = 0;                 // raw_row(rival)+0x18 (60 Hz frames)
    int32_t battle_target_pts = 0;                    // raw_row(rival)+0x20 (kind 1)
    bool battle_enter = false;
    bool battle_car_changed = false;                  // set when entering kBattle, cleared by owner after opening 3D car

    bool list_enter = false;
    int64_t first = 0;
    int64_t fade_in_from = -1;
    int64_t leave_at = -1;
    int64_t battle_out = -1;
    int64_t list_back_out = -1;
    int64_t course_out = -1;
    int64_t race_out = -1;
    int64_t list_from = 0;
    int64_t battle_from = 0;
    int64_t turn = -1;
    int64_t arrows = 0;
    int64_t page_from = -1;
    int64_t page_out = -1;
    int64_t dlg_from = -1;
    int64_t dlg_out = -1;
    int64_t blink_from = 0;
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct TieUpLog {
    std::array<TieUp, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const TieUp& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const TieUp& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

class TieUpArt {
public:
    static bool load(home::HomeArt& kit, const IFileSource& game, std::string& err);
    static void fill_lengths(const home::HomeArt& kit, SeqLens& lens);
    static void draw(const home::HomeArt& kit, int64_t L, const TieUp& v, const GpuTexture& fb, std::vector<GsDraw>& out);

    void open_battle_car(Renderer& r, const IFileSource& game, const saveio::SaveData& save, int car_id);
    void close_battle_car(Renderer& r);
    void draw_frame(const home::HomeArt& kit, GsBatch& gs, int64_t L, const TieUp& v, const GpuTexture& fb);

    static const garage::SponsorTable& sponsors() { return sponsors_; }
    static const garage::RivalTable& rivals() { return rivals_; }

private:
    struct Parts;
    garage::Garage3D battle_g3d_;
    bool battle_car_ok_ = false;
    int battle_car_id_ = -1;
    uint32_t battle_car_model_ = 0;
    std::array<uint8_t, game::kSaveCarBytes> battle_car_rec_{};
    static inline garage::SponsorTable sponsors_;
    static inline std::array<int, 40> cap_sums_{};   // test of kind 6: sum of the marks of the caps
    static inline garage::RivalTable rivals_;
};

}  // namespace tieup
