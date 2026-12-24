#pragma once
// ROM SETTING (screen 0x25, native/docs/scenes/rom_setting.md): ECU power-band shift and CUSTOM PARTS
// (try spare parts, compare torque/power curves in up to 3 memory slots, then fit one).
// Opened from TUNE UP row 1; writes to the save in memory only in state 2 YES and state 11 YES.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "game/part_list.h"
#include "scenes/load_waits.h"
#include "scenes/setting_state.h"
#include "vfs/file_source.h"

namespace romset {

constexpr int64_t kFadeOut = setting::kFadeOut;
constexpr int64_t kFadeInLen = setting::kFadeInLen;
constexpr int64_t kFirstExtra = setting::kFirstExtra;   // first picture waits 29 + 13 = 42 labels for cursor and input
constexpr int64_t kScrollLen = 6;                       // part list scroll (0x245 / 0x246)
constexpr int64_t kDlgInLen = 26;                       // YES/NO dialog 19307 (seq 0xA)
constexpr int64_t kNoticeInLen = 17;                    // OK-only dialog 19306 (seq 0x8)
constexpr int64_t kDlgOutLen = 24;                      // dialog close (seq 0xB)
constexpr int64_t kNoticeOutLen = 15;                   // (seq 0x9)
inline int64_t rom_back_delay() { return setting::setting_back_delay(); }
inline int64_t rom_first_delay() { return kFadeOut + load_waits::frames(20, 1); }

using Curve = game::PowerCurve;

struct RomData {
    bool valid = false;
    game::PartList parts;
    std::vector<uint8_t> db_rec;   // stock car DB record (cardb::kCarDbRecBytes)
    const IFileSource* game = nullptr;
};

bool load_data(const IFileSource& game, const saveio::SaveData& save, RomData& out, std::string& err);

struct Rom {
    enum class Page {
        kIcons,          // 0: ROM SETTING / CUSTOM PARTS
        kRomEdit,        // 1: ROM value on the graph
        kRomConfirm,     // 2: confirm ROM change (dialog 7 over 1)
        kMenu,           // 3: custom menu (9 icons)
        kEngineKinds,    // 4: ENGINE PARTS A/B/C
        kTurboKinds,     // 5: TURBO PARTS (3 kinds)
        kPartList,       // 6: part list
        kSaveSlot,       // 7: choose slot to SAVE
        kOverwrite,      // 8: overwrite? (dialog 7 over 7)
        kEraseSlot,      // 9: choose slot to ERASE
        kPutSlot,        // 10: choose slot to PUT
        kAdjustConfirm,  // 11: ADJUST? (dialog 7 over 3)
        kAdjustDone,     // 12: done (dialog 6 over 3)
        kNowSelected,    // 13: NOW is selected (dialog 6 over 3)
        kLeaveCustom,    // 14: leave custom parts? (dialog 7 over 3)
        kTurboTooLow,    // 15: turbo kit level too low (dialog 6 over 6)
        kTurboChange,    // 16: turbo kit change warning (dialog 7 over 6)
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    static bool is_dialog(Page p);
    static bool is_ok_only_dialog(Page p);
    static bool is_slot_page(Page p) { return p == Page::kSaveSlot || p == Page::kEraseSlot || p == Page::kPutSlot; }

    void open(int64_t from, const saveio::SaveData* save, const RomData& data);
    void update(int64_t L, const saveio::SaveData* save, const RomData& data);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const RomData& data);

    int64_t length_in(Page p) const;
    int64_t length_out(Page p) const;
    int64_t next_from() const { return page_out + length_out(page) + 1; }
    int64_t steady_from() const;
    bool scrolling(int64_t L) const { return list_scroll_from >= 0 && L < list_scroll_from + kScrollLen; }
    bool steady(int64_t L) const;
    bool dialog_steady(int64_t L) const;
    bool active(int64_t L) const { return L >= first && (leave < 0 || L < leave + kFadeOut); }

    uint32_t slot_mask() const;
    uint32_t help_bar_msg() const;
    void ensure_curves(const RomData& data);
    int curve_shift_of(int c) const { return c == 1 ? value : static_cast<int8_t>(rec[c][0x6B]); }
    void refresh_menu_mask();

    // Timing and page state
    int64_t first = 0;
    Page page = Page::kIcons, under = Page::kIcons;
    Page next = Page::kIcons, prev = Page::kIcons;
    int64_t page_from = 0, page_out = -1;
    int64_t dlg_from = 0, dlg_out = -1;
    int64_t back_from = 0;
    int64_t leave = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;

    // Cursors
    int d1 = 0;            // state 0 icon (0..1)
    int d2 = 0;            // state 3 custom menu (0..8)
    int d3 = 0;            // state 4 engine kinds (0..2)
    int d4 = 0;            // state 5 turbo kinds (0..2)
    int list_cursor = 0;   // state 6 part list row
    int list_top = 0;      // first visible row in state 6 (5 visible)
    int list_prev_top = 0;
    int64_t list_scroll_from = -1;
    int list_scroll_dir = 0;
    int e4 = 0;            // slot chooser (0..2 -> curve e4+2)
    int ask = 0;           // dialog answer (0 = YES, 1 = NO)

    // ROM / graph state
    int value = 0;         // ROM power-band shift (s8, x100 rpm)
    int rom_lv = 0;        // rec+0x1F
    int rom_min = 0, rom_max = 0;
    float rom_range_min_rpm = 0.0f, rom_range_max_rpm = 0.0f;
    int zoom = 2;          // 0..4 (start 2 = DEFAULT)
    int sel = 0;           // selected curve 0..4
    bool shown[5] = {true, false, false, false, false};
    bool saved[5] = {true, false, false, false, false};

    // Records (0 NOW, 1 AFTER, 2..4 EMU1..3)
    std::array<uint8_t, game::kSaveCarBytes> rec[5] = {};
    std::array<uint8_t, game::kSaveCarBytes> committed = {};
    std::array<uint8_t, game::kSaveCarBytes> fitted = {};

    // Cached power/torque curves
    Curve curve[5] = {};
    std::array<uint8_t, game::kSaveCarBytes> curve_rec[5] = {};
    int curve_shift[5] = {};
    bool curve_valid[5] = {};

    // Custom parts state
    bool has_turbo = false;
    uint32_t menu_mask = 0x1FFu;
    int list_cat = 1;
    std::vector<int> list_ids;
    int written = 0;

private:
    void turn(int64_t L, Page to);
    void open_dialog(int64_t L, Page dlg, int preset_ask);
    void close_dialog(int64_t L, Page back_to);
    void build_part_list(const saveio::SaveData* save, const RomData& data, int cat);
    void preview_hovered_part(const RomData& data);
    void select_prev_shown();
    void select_next_shown();
    void commit_after();
    void save_slot(int slot);
    void write_rom(saveio::SaveData* save);
    void apply_adjust(saveio::SaveData* save, const RomData& data);
    void clear_custom_flags();
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct RomLog {
    std::array<Rom, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Rom& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Rom& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace romset
