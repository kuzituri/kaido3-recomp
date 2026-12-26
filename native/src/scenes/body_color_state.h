#pragma once
// BODY COLOR CHANGE (screen 6, native/docs/scenes/body_color.md): state machine, dealer colour cursor,
// MAZIORA, optional HSV picker, same-colour / buy / no-money popups, and in-memory save writes.
#include <algorithm>
#include <array>
#include <cstdint>

#include "formats/save_data.h"
#include "game/dealer.h"

namespace bodycolor {

constexpr int64_t kFadeInLen = 20;
constexpr int64_t kFadeOut = 40;
constexpr int32_t kPriceK = 150;   // 150,000 CP

// Sequence lengths from body_color.md section 7 (TOC 19297).
struct SeqLens {
    int64_t bg_in = 30;        // 0xB2 (19390): 0x71
    int64_t bg_loop = 76;      // 0xB2 (19390): 0x72
    int64_t back_in = 30;      // 0xB3 (19391): 0x73
    int64_t back_loop = 76;    // 0xB3 (19391): 0x74
    int64_t dots_in = 18;      // 0xB (19325): 0x31
    int64_t dots_out = 15;     // 0xB (19325): 0x32
    int64_t dealer_in = 20;    // 0xBA (19630): 0x2BE
    int64_t maziora_in = 20;   // 0xBB (19631): 0x2BF
    int64_t optional_in = 20;  // 0xBC (19632): 0x2C0
    int64_t ask_in = 24;       // 0xBD (19651): 0x2E4
    int64_t ask_out = 24;      // 0xBD (19651): 0x2E5
    int64_t notice_in = 17;    // 6 (19306): 0x8
    int64_t notice_out = 15;   // 6 (19306): 0x9
};

// State numbers match body_color.md section 2.
enum class State : int {
    kDealer = 0,
    kMaziora = 1,
    kOptional = 2,
    kSameColour = 3,
    kAskBuy = 4,
    kNoMoney = 5,
};

struct BodyColor {
    enum class Event {
        kNone,
        kMove,
        kBlocked,
        kOk,
        kCancel,
        kExit,
        kWrite,
        kPreview,
    };

    static bool is_popup_state(State s) {
        return s == State::kSameColour || s == State::kAskBuy || s == State::kNoMoney;
    }

    void open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, int kind,
              const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
               const SeqLens& lens);

    bool active(int64_t L) const { return L >= first && (leave_at < 0 || L < leave_at + kFadeOut); }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFadeOut : -1; }
    bool steady(int64_t L, const SeqLens& lens) const;
    uint32_t help_bar_msg() const;
    std::array<uint8_t, game::kCarRecSize> preview_rec() const;

    int64_t first = 0;
    int64_t state_from = 0;
    int64_t state_out = -1;
    int64_t leave_at = -1;
    int64_t blink_from = 0;
    int64_t dots_from = -1;
    int64_t dots_out = -1;

    State state = State::kDealer;
    State next = State::kDealer;
    int kind = 0;   // 0 DEALER, 1 MAZIORA, 2 OPTIONAL

    std::array<uint8_t, game::kCarRecSize> car{};
    int model = 0;
    int16_t orig_paint = 0;
    int colour_count = 1;
    int colour_cursor = 0;   // DEALER cursor starts at 0
    int colour_win = 0;

    int picker_row = 0;   // 0 H, 1 S, 2 V, 3 DEFAULT
    int picker_h = 0;
    int picker_s = 0;
    int picker_v = 0;

    int ask = 0;   // 0 = YES (default), 1 = NO
    int written = 0;

private:
    int64_t length_in(State s, const SeqLens& lens) const;
    int64_t length_out(State s, const SeqLens& lens) const;
    void current_hsv(const game::DealerData& data, int& h, int& s, int& v) const;
    void dealer_hsv(const game::DealerData& data, int index, int& h, int& s, int& v) const;
    void ensure_colour_window();
    void enter_popup(int64_t L, State dlg, const SeqLens& lens);
    void close_popup(int64_t L, State back_to);
    void commit_write(saveio::SaveData* save);
};

// Display-lag ring buffer (same pattern as DressUpLog).
struct BodyColorLog {
    std::array<BodyColor, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const BodyColor& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const BodyColor& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace bodycolor
