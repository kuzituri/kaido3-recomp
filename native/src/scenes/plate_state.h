#pragma once
// TUNE UP: NUMBER PLATE (screen 0x15, native/docs/scenes/number_plate.md).
// Opened from TUNE UP row 3; writes plate type and six glyphs to the current car record in RAM on YES.
#include <algorithm>
#include <array>
#include <cstdint>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "scenes/load_waits.h"
#include "scenes/setting_state.h"

namespace plateedit {

constexpr int64_t kFadeOut = setting::kFadeOut;
constexpr int64_t kFadeInLen = setting::kFadeInLen;
inline int64_t plate_first_delay() { return kFadeOut + load_waits::frames(10, 1); }
inline int64_t plate_back_delay() { return setting::setting_back_delay(); }

constexpr int kChars = 6;
constexpr uint8_t kBlankGlyph = 10;

// Sequence lengths read from the motion bank (19297); defaults match number_plate.md 6.
struct SeqLens {
    int64_t bg_in = 30;       // 0x1A0 (19518)
    int64_t bg_out = 20;      // 0x1A1
    int64_t bg_up = 20;       // 0x1A2
    int64_t bg_loop = 76;     // 0x1A5
    int64_t bg_down = 10;     // 0x1A3

    int64_t pl_in = 20;       // 0x1A6 (19519)
    int64_t pl_out = 10;      // 0x1A8
    int64_t pl_s1_in = 15;    // 0x1A7
    int64_t pl_s1_out = 10;   // 0x2AC
    int64_t pl_prev = 11;     // 0x1A9
    int64_t pl_next = 11;     // 0x1AA
    int64_t pl_0to2 = 15;     // 0x2AA
    int64_t pl_2to0 = 10;     // 0x2AB
    int64_t pl_2to1 = 15;     // 0x2AD
    int64_t pl_1to2 = 10;     // 0x2AE
    int64_t pl_blink = 120;   // 0x2B

    int64_t s0_in = 41;       // 0x1AB (19520)
    int64_t s0_out = 20;      // 0x1AC

    int64_t kb_1to2 = 15;     // 0x1AD (19521)
    int64_t kb_2to1 = 10;     // 0x1AE
    int64_t kb_in = 15;       // 0x1AF
    int64_t kb_out = 10;      // 0x1B0
    int64_t kb_0to2 = 15;     // 0x2C9
    int64_t kb_2to0 = 10;     // 0x2CA

    int64_t fl_in = 19;       // 0x1B1 (19522)
    int64_t fl_out = 19;      // 0x1B2

    int64_t pop_in = 24;      // 0x2A8 (19523)
    int64_t pop_out = 24;     // 0x2A9

    int64_t caret = 15;       // 0x377
};

struct PlateEdit {
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    void open(int64_t from, const saveio::SaveData* save, const SeqLens& lens, bool from_dealer = false);
    void update(int64_t L, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const SeqLens& lens);

    int64_t out_len(int from_st, int to_st, const SeqLens& lens) const;
    int64_t in_len(int from_st, int to_st, bool is_first, const SeqLens& lens) const;
    bool carousel_moving(int64_t L, const SeqLens& lens) const;
    bool steady(int64_t L, const SeqLens& lens) const;
    bool active(int64_t L) const { return L >= first && (leave < 0 || L < leave + kFadeOut); }
    int allowed_count() const;
    int step_type(int base, int delta) const;
    uint32_t help_msg() const;
    static int cell_code(int row, int col);
    static int car_class_of(uint16_t model_id);

    int64_t first = 0;
    int64_t leave = -1;
    int state = 0;            // 0 type list, 1 flash choice, 2 characters, 3 confirm popup
    int prev_state = -1;      // -1 = screen entry
    int next_state = -1;
    int64_t in_from = 0;
    int64_t out_from = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;
    int64_t caret_from = 0;

    // Carousel movement in state 0
    int move_from_type = 3;
    int move_dir = 0;         // -1 prev, +1 next
    int64_t move_from = -1;

    // Data and cursors
    int car_class = 0;
    bool unlocked = false;
    uint32_t mask = 0;        // selectable plate types (bits 1..17)
    int type_cursor = 3;      // scr+0xC1
    int flash_choice = 0;     // scr+0xC2: 0 FLASH DESIGN, 1 NO FLASH DESIGN
    int ask = 0;              // scr+0xC4: 0 YES, 1 NO (not reset when entering state 3)
    int kb_row = 0;           // scr+0xC8: 0..4
    int kb_col = 0;           // scr+0xCC: 0..12 (row 3: 0..10)
    int pos = 0;              // scr+0xD0: 0..5
    std::array<uint8_t, kChars> glyphs = {kBlankGlyph, kBlankGlyph, kBlankGlyph, kBlankGlyph, kBlankGlyph, kBlankGlyph};
    bool from_dealer = false; // entered from a car dealer: edits last owned car, CANCEL refused on first page
    int target_car_index = -1;
    int written = 0;

private:
    void turn(int64_t L, int to_st);
    void commit(saveio::SaveData* save);
    uint8_t remapped_type() const;
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct PlateLog {
    std::array<PlateEdit, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const PlateEdit& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const PlateEdit& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace plateedit
