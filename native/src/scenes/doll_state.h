#pragma once
// GARAGE: DOLL (screen 0x05, native/docs/scenes/garage_doll.md): weather charm selection.
// Opened from GARAGE item 8 with no fade; writes sys+0xCE0 in RAM only when leaving state 1.
#include <algorithm>
#include <array>
#include <cstdint>

#include "formats/save_data.h"

namespace doll {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int64_t kDollBuildAfterOk = 20;   // same delay after GARAGE OK as TUNE UP
constexpr int kNoneDoll = 4;

struct SeqLens {
    int64_t entry = 40;       // 0x195
    int64_t exit = 17;        // 0x196
    int64_t art_a = 15;       // 0x197
    int64_t art_b = 15;       // 0x3B4
    int64_t notice_in = 17;   // 19306 seq 0x8
    int64_t notice_out = 15;  // 19306 seq 0x9
};

struct Doll {
    enum class State { kList, kPopup };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    void open(int64_t from, const saveio::SaveData* save, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens);

    bool active(int64_t L, const SeqLens& lens) const {
        return L >= first && (leave_at < 0 || L < leave_at + lens.exit + 1);
    }
    int64_t exit_end(const SeqLens& lens) const {
        return leave_at >= 0 ? leave_at + lens.exit + 3 : -1;
    }
    bool entry_done(int64_t L, const SeqLens& lens) const {
        return L >= entry_from + lens.entry;
    }
    bool popup_steady(int64_t L, const SeqLens& lens) const {
        return state == State::kPopup && dlg_out < 0 && L >= dlg_from + lens.notice_in;
    }
    bool steady(int64_t L, const SeqLens& lens) const {
        if (leave_at >= 0 || fade_out_at >= 0 || dlg_out >= 0) return false;
        if (state == State::kPopup) return popup_steady(L, lens);
        return entry_done(L, lens);
    }

    int cursor_doll() const { return items[std::clamp(cursor, 0, std::max(0, count - 1))]; }
    int placed_pos() const;
    uint32_t help_msg() const;
    uint32_t popup_msg() const;
    int popup_arg_doll() const;   // doll name arg for 0xE70 / 0xE71, -1 when not used

    // List of owned dolls in index order, then NONE (4).
    std::array<int, 5> items = {4, 4, 4, 4, 4};
    int count = 1;
    int cursor = 0;
    int placed = kNoneDoll;       // sys+0xCE0
    int prev_doll = kNoneDoll;    // doll shown before the last cursor move (crossfade)

    State state = State::kList;
    int64_t first = 0;
    int64_t entry_from = 0;
    int64_t fade_in_from = -1;    // >= 0 during the 20-label fade-in after changing the doll
    int64_t fade_out_at = -1;     // >= 0 during the 40-label fade-out after changing the doll
    int64_t dlg_from = -1;
    int64_t dlg_out = -1;
    int64_t art_from = -1;
    int64_t blink_from = 0;
    int64_t leave_at = -1;
    int written = 0;

private:
    void rebuild_list(const saveio::SaveData* save);
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct DollLog {
    std::array<Doll, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Doll& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Doll& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace doll
