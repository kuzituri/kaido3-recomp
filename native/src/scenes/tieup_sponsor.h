#pragma once
// TIE-UP SPONSOR (screen 0x2B, day HOME icon 3, native/docs/scenes/tieup_sponsor.md):
// part 1: list of known sponsors, cancel contract, result pages after the test, full-contracts replace flow.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "input/pad_state.h"
#include "render/renderer.h"
#include "scenes/home_art.h"
#include "scenes/sponsor_info.h"
#include "ui/gs_draw.h"
#include "vfs/file_source.h"

namespace tieup {

// Sequence lengths read from the motion bank (19297); defaults are fallbacks only.
struct SeqLens {
    int64_t back_in = 50;       // 19449 seq 0x15B
    int64_t panel_in = 50;      // 19450 seq 0x134
    int64_t panel_out = 20;     // 19450 seq 0x135
    int64_t logos_in = 50;      // 19451 seq 0x136
    int64_t logos_out = 20;     // 19451 seq 0x137
    int64_t logos_turn = 6;     // 19451 seq 0x138 / 0x139
    int64_t names_turn = 11;    // 19450 seq 0x14B / 0x14C
    int64_t logo_in = 30;       // 19458 seq 0x145
    int64_t logo_out = 20;      // 19458 seq 0x146
    int64_t success_in = 30;    // 19454 seq 0x13F
    int64_t success_out = 20;   // 19454 seq 0x140
    int64_t success_loop = 60;  // 19454 seq 0x14F
    int64_t failure_in = 30;    // 19455 seq 0x141
    int64_t failure_out = 20;   // 19455 seq 0x142
    int64_t notmade_in = 30;    // 19459 seq 8
    int64_t notmade_out = 20;   // 19459 seq 9
    int64_t full_in = 30;       // 19460 seq 0x150
    int64_t full_out = 20;      // 19460 seq 0x151
    int64_t notice_in = 17;     // 19306 seq 0x8
    int64_t notice_out = 15;    // 19306 seq 0x9
    int64_t ask_in = 26;        // 19307 seq 0xA
    int64_t ask_out = 24;       // 19307 seq 0xB
};

struct TieUp {
    enum class State {
        kList = 0,
        kNone = 1,
        kRefused = 2,
        kAskEnd = 3,
        kEnded = 4,
        kBattle = 5,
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
    void update(int64_t L, saveio::SaveData* save);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save);

    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFadeOut : -1; }
    int64_t battle_label() const { return battle_out >= 0 ? battle_out + kFadeOut : -1; }

    int64_t list_in_len() const { return std::max(lens.panel_in, lens.logos_in); }
    int64_t page_in_len(State s) const;
    int64_t page_out_len(State s) const;
    bool list_open_at(int64_t L) const { return !list_enter || L > list_from + list_in_len(); }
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

    void refresh_known(const saveio::SaveData& s);
    void refresh_contracts(const saveio::SaveData& s);

    SeqLens lens;
    bool battle_built = false;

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
    int written = 0;

    bool list_enter = false;
    int64_t first = 0;
    int64_t fade_in_from = -1;
    int64_t leave_at = -1;
    int64_t battle_out = -1;
    int64_t list_from = 0;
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

private:
    struct Parts;
    static inline garage::SponsorTable sponsors_;
};

}  // namespace tieup
