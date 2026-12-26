#pragma once
// STICKER TUNE (screen 7, native/docs/scenes/sticker_tune.md): state machine, point / sticker carousels,
// already-used and strip popups, sponsor bonus calculation, and in-memory car sticker writes.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "vfs/file_source.h"

namespace stickertune {

constexpr int64_t kFadeInLen = 20;
constexpr int64_t kFadeOut = 40;
constexpr int kPointCount = 16;
constexpr int kSponsorCount = 40;
constexpr int kMaxSponsors = 16;
constexpr size_t kStickerOff = 0x6C;

// Table 0x3DF260: point index (0..15) -> car sticker slot (0..15).
inline constexpr int kPointToSlot[kPointCount] = {
    1, 0, 2, 9, 10, 3, 4, 5, 14, 15, 13, 11, 12, 6, 7, 8,
};

// Table 0x3DDBC0: car sticker slot (0..15) -> bonus column (0..5).
inline constexpr int kSlotBonusCol[kPointCount] = {
    4, 4, 0, 2, 2, 2, 2, 2, 2, 3, 3, 3, 3, 1, 5, 5,
};

// Table 0x3DF270: point index (0..15) -> picture frame offset (frame = 10 + P[point]).
inline constexpr int kPointPicFrame[kPointCount] = {
    0, 1, 2, 6, 7, 8, 9, 10, 3, 4, 5, 11, 12, 13, 14, 15,
};

inline int slot_of_point(int point) {
    return kPointToSlot[std::clamp(point, 0, kPointCount - 1)];
}

// Camera view id (1..4) for a point (sticker_tune.md section 4).
inline int view_of_point(int point) {
    if (point <= 2) return 1;
    if (point <= 7) return 3;
    if (point <= 10) return 2;
    return 4;
}

// Sponsor bonus table (TOC 3126, 0x28 bytes per sponsor, +0x08 s32[6] bonus by column, unit 1,000 CP).
struct BonusTable {
    std::array<std::array<int32_t, 6>, kSponsorCount> bonus{};
    bool valid = false;

    bool load(const IFileSource& game, std::string& err);
    int32_t value(int sponsor_id, int slot) const;
    int32_t total(const std::array<uint8_t, game::kCarRecSize>& rec) const;
};

// Sequence lengths from sticker_tune.md section 7 (TOC 19297).
struct SeqLens {
    int64_t bg_in = 30;            // 0xB2 (19390): 0x71
    int64_t bg_loop = 76;          // 0xB2 (19390): 0x72
    int64_t back_in = 30;          // 0xB3 (19391): 0x73
    int64_t back_loop = 76;        // 0xB3 (19391): 0x74
    int64_t points_in = 20;        // 0xB6 (19627): slot 1 0x2B1
    int64_t points_out = 20;       // 0xB6 (19627): slot 2 0x2B5
    int64_t points_extra = 20;     // 0xB6 (19627): slot 5 0x2B2
    int64_t points_scroll = 11;    // 0xB6 (19627): 0x2B3 / 0x2B4
    int64_t r1_loop = 66;          // 0xB6 (19627): obj 0xB 0x3A5
    int64_t arrows_loop = 120;     // 0xB6 (19627): obj 0xC 0x2B
    int64_t equip_in = 20;         // 0xB7 (19628): slot 5 0x2B6
    int64_t equip_out = 10;        // 0xB7 (19628): slot 6 0x2B7
    int64_t list_in = 20;          // 0xB7 (19628): slot 1 0x2B8
    int64_t list_out = 20;         // 0xB7 (19628): slot 2 0x2B9
    int64_t list_scroll = 11;      // 0xB7 (19628): 0x2BA / 0x2BB
    int64_t bonus_in = 20;         // 0xB8 (19734): slot 1 0x3A6
    int64_t notice_in = 17;        // 6 (19306): 0x8
    int64_t notice_out = 15;       // 6 (19306): 0x9
    int64_t ask_in = 26;           // 7 (19307): 0xA
    int64_t ask_out = 24;          // 7 (19307): 0xB
};

// State numbers match sticker_tune.md section 2.
enum class State : int {
    kPointSelect = 0,
    kStickerSelect = 1,
    kAlreadyUsed = 2,
    kConfirmStrip = 3,
};

struct StickerTune {
    enum class Event {
        kNone,
        kMove,
        kBlocked,
        kOk,
        kCancel,
        kExit,
        kWrite,
    };

    static bool is_popup_state(State s) {
        return s == State::kAlreadyUsed || s == State::kConfirmStrip;
    }

    void open(int64_t from, const saveio::SaveData* save, const SeqLens& lens);
    void update(int64_t L, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens);

    bool active(int64_t L) const { return L >= first && (leave_at < 0 || L < leave_at + kFadeOut); }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + kFadeOut : -1; }
    bool steady(int64_t L, const SeqLens& lens) const;
    uint32_t help_bar_msg() const;

    uint8_t slot_sticker(int pt) const { return car[kStickerOff + static_cast<size_t>(slot_of_point(pt))]; }
    bool has_sticker(int pt) const { return slot_sticker(pt) != 0xFFu; }
    int selected_sponsor() const;
    bool sponsor_used_elsewhere(uint8_t sid, int pt) const;

    int32_t bonus_all(const BonusTable& table) const;
    int32_t bonus_point(const BonusTable& table) const;

    int64_t first = 0;
    int64_t state_from = 0;
    int64_t state_out = -1;
    int64_t fade_out_at = -1;
    int64_t fade_in_at = -1;
    int64_t fade_from = 0;       // last entry/re-entry with flag 1 (replays 0xB3/0xB6 slot 5/0xB8)
    int64_t leave_at = -1;
    int64_t blink_from = 0;
    int64_t r1_from = 0;
    int64_t arrows_from = 0;

    int64_t point_turn = -1;
    int point_before = 0;
    int point_dir = 0;

    int64_t list_turn = -1;
    int list_before = 0;
    int list_dir = 0;

    bool fade_flag = true;       // true on first entry and after attach / strip YES
    bool from_popup = false;     // true when returning 2 -> 1 or 3(NO) -> 0 (no re-entry anim)

    State state = State::kPointSelect;
    State next = State::kPointSelect;
    State fade_target = State::kPointSelect;

    std::array<uint8_t, game::kCarRecSize> car{};
    std::vector<uint8_t> sponsors;  // contracted sponsor ids in ascending order (max 16)
    int point = 0;                  // 0..15
    int list_cursor = 0;            // kept between visits to state 1
    int ask = 0;                    // 0 = YES (default), 1 = NO
    int written = 0;

private:
    int64_t length_in(State s, const SeqLens& lens) const;
    int64_t length_out(State s, const SeqLens& lens) const;
    void write_slot(saveio::SaveData* save, int slot, uint8_t value);
    void out_to(int64_t L, State to);
    void fade_to(int64_t L, State to);
};

// Display-lag ring buffer (same pattern as BodyColorLog).
struct StickerTuneLog {
    std::array<StickerTune, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const StickerTune& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const StickerTune& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace stickertune
