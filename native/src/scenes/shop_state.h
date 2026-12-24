#pragma once
// HOME: MYSTERIOUS SHOP (screen 0x10, native/docs/scenes/mysterious_shop.md): buys the four DOLLs.
// Opened from HOME icon 1 with a 40-label fade-out and 20-label fade-in; writes sys+0xCDC and sys+0xD70 in RAM only
// when the "bought" popup closes.
#include <algorithm>
#include <array>
#include <cstdint>

#include "formats/save_data.h"
#include "scenes/load_waits.h"

namespace shop {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int kMaxDolls = 4;

// Delay from HOME OK to the first draw label of the shop (40-label fade + load wait).
inline int64_t fade_delay() { return kFadeOut + load_waits::frames(10, 1); }

// FUN_0023B8D0 / FUN_00327FB0: shop level 1..5 from sys+0x49C4.
int shop_level(const saveio::SaveData* save);

// Sequence lengths read from the motion bank (19297); defaults match mysterious_shop.md 7.
struct SeqLens {
    int64_t bg_in = 60;       // 0x212 (19582 slot 1)
    int64_t bg_loop = 140;    // 0x213 (19582 slot 2)
    int64_t art_change = 15;  // 0x214 (19582 slot 0xD)
    int64_t ui_in = 33;       // 0x215 (19583 slot 1)
    int64_t notice_in = 17;   // 19306 seq 0x8
    int64_t notice_out = 15;  // 19306 seq 0x9
    int64_t ask_in = 26;      // 19307 seq 0xA
    int64_t ask_out = 24;     // 19307 seq 0xB
};

struct Shop {
    enum class State { kList, kAsk, kBought, kNotEnough };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    void open(int64_t from, const saveio::SaveData* save, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens);

    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFadeOut + load_waits::frames(23, 1) : -1; }
    bool entry_done(int64_t L, const SeqLens& lens) const { return !replay_entry || L >= entry_from + lens.bg_in; }
    bool popup_steady(int64_t L, const SeqLens& lens) const;
    bool steady(int64_t L, const SeqLens& lens) const;

    bool is_owned(int c) const { return ((not_owned >> std::clamp(c, 0, kMaxDolls - 1)) & 1u) == 0; }
    static int32_t price(int c);   // units of 1,000 CP (table 0x3DA220)
    uint32_t help_msg() const;

    State state = State::kList;
    int cursor = 0;               // scr+0xC4
    int prev_cursor = 0;          // cursor before the last move (art crossfade)
    int ask = 0;                  // scr+0xD0: 0 = YES, 1 = NO
    int count = 1;                // scr+0xCC: min(level, 4)
    uint32_t not_owned = 0xFu;    // scr+0xC8: ~sys+0xCDC & 0xF
    bool replay_entry = true;     // scr+0xE8

    int64_t first = 0;
    int64_t entry_from = 0;
    int64_t fade_in_from = -1;    // 20-label fade-in on entry and after purchase
    int64_t fade_out_at = -1;     // 40-label fade-out after closing the "bought" popup
    int64_t dlg_from = -1;
    int64_t dlg_out = -1;
    State dlg_next = State::kList;
    int64_t art_from = -1;
    int64_t blink_from = 0;
    int64_t leave_at = -1;
    int written = 0;
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct ShopLog {
    std::array<Shop, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Shop& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Shop& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace shop
