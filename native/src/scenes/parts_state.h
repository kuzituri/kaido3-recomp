#pragma once
// PARTS LIBRARY (screen 0x17, native/docs/scenes/parts_library.md): EQUIPMENT, SCRAP PARTS and TAKE OFF PARTS.
// Opened from TUNE UP sub menu (state 1). Writes to the save in memory only when leaving a done popup.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/car_db.h"
#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "game/part_change.h"
#include "game/part_list.h"
#include "scenes/list_view.h"
#include "scenes/load_waits.h"
#include "scenes/setting_state.h"
#include "vfs/file_source.h"

namespace partslib {

constexpr int64_t kFadeOut = setting::kFadeOut;
constexpr int64_t kFadeInLen = setting::kFadeInLen;
constexpr int64_t kScrapListInLen = 40;     // 19574 seq 0x21D; the rows come with 0x20C (30)
constexpr int64_t kScrapPopupInLen = 25;    // 19575 seq 0x21F
constexpr int64_t kScrapPopupOutLen = 24;   // 19575 seq 0x220
constexpr int64_t kNoticeInLen = 17;        // 19306 seq 0x8
constexpr int64_t kNoticeOutLen = 15;       // 19306 seq 0x9
constexpr int64_t kAskInLen = 26;           // 19307 seq 0xA
constexpr int64_t kAskOutLen = 24;          // 19307 seq 0xB
constexpr int kScrapLines = 10;
constexpr int kListVisible = 5;
constexpr int kDressVisible = 5;
constexpr int kWheelVisible = 8;

inline int64_t parts_first_delay(int entry) {   // EQUIPMENT, SCRAP PARTS, TAKE OFF PARTS
    return kFadeOut + load_waits::frames(entry == 0 ? 57 : entry == 1 ? 48 : 51, 1);
}
inline int64_t inner_fade_delay() { return kFadeOut; }   // the new page follows at once
// A light starts to blink this many labels after the animation it waits for.
constexpr int64_t kLightDelay = 2;
inline int64_t parts_back_delay() { return setting::setting_back_delay() - 2; }

// Sequence lengths read from the motion bank (19297); defaults match parts_library.md 6.
struct SeqLens {
    int64_t equip_title_in = 30;    // 0x218
    int64_t equip_icons_in = 34;    // 0x43
    int64_t to_title_in = 30;       // 0x221
    int64_t to_icons_in = 35;       // 0x223
    int64_t page_in[9] = {30, 30, 30, 30, 30, 30, 30, 30, 30};
    int64_t to_page_in[9] = {30, 30, 30, 30, 30, 30, 30, 30, 30};
    int64_t r1_help_in[2] = {20, 20}; // 0x51 / 0x55
    int64_t help_in[2] = {40, 40};    // 0x4A / 0x44
    int64_t help_out[2] = {10, 10};   // 0x4E / 0x49
    int64_t help_turn = 20;           // 0x4D / 0x47
    int64_t list_19570_in = 30, list_19570_out = 18, list_19570_scroll = 6;
    int64_t list_19367_in = 30, list_19367_out = 20, list_19367_scroll = 6;
    int64_t list_19361_in = 30, list_19361_out = 18;
    int64_t list_19359_in = 35, list_19359_out = 17, list_19359_scroll = 6;
    int64_t list_19372_in = 30, list_19372_out = 18;
    int64_t dress_scroll = 6;         // 0x253 / 0x252
    int64_t list_title_in = 20;       // 0x251
    int64_t list_sub_title_in = 20, list_sub_title_out = 10; // 0x21A / 0x21B
    int64_t scrap_frame_in = 40;      // 0x21D
    int64_t scrap_rows_in = 30;       // 0x20C
    int64_t scrap_popup_in = 25, scrap_popup_out = 24;
    int64_t notice_in = 17, notice_out = 15;
    int64_t ask_in = 26, ask_out = 24;
};

struct PartsData {
    bool valid = false;
    game::PartList parts;
    std::vector<uint8_t> db;        // TOC 2870 (0x1C00 bytes per car)
    const IFileSource* game = nullptr;
    SeqLens len;

    const uint8_t* db_rec(uint32_t car_id) const {
        const size_t off = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
        if (off + cardb::kCarDbRecBytes > db.size()) return nullptr;
        return &db[off];
    }
};

bool load_data(const IFileSource& game, const saveio::SaveData& save, PartsData& out, std::string& err);

struct Parts {
    enum class Page {
        kEquipIcons,     // 0
        kEquipRows,      // 1
        kCannotFit,      // 2
        kHelp,           // 3
        kPartList,       // 6
        kOptionList,     // 7
        kInstallPoint,   // 8
        kColorList,      // 9
        kDressPreview,   // 0xA
        kEquipConfirm,   // 0xB
        kEquipDone,      // 0xC
        kWheelSide,      // 0xD
        kWheelList,      // 0xE
        kWheelOffset,    // 0xF
        kMufflerList,    // 0x10
        kMufflerTip,     // 0x11
        kEquipConfirm2,  // 0x12
        kEquipDone2,     // 0x13
        kTurboTooLow,    // 0x14
        kScrapList,      // 0x15
        kScrapPopup,     // 0x16
        kScrapDone,      // 0x17
        kTakeOffIcons,   // 0x18
        kTakeOffRows,    // 0x19
        kTakeOffEmpty,   // 0x1A
        kTakeOffWarn,    // 0x1B
        kTakeOffConfirm, // 0x1C
        kTakeOffDone,    // 0x1D
    };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    struct StackEntry {
        Page page = Page::kEquipIcons;
        bool fade = false;
    };

    static bool is_dialog(Page p);
    static bool is_ok_only_dialog(Page p);
    static bool is_list_page(Page p);
    static int cat_row_count(int entry_mode, int cat);
    static int row_to_cat(int entry_mode, int cat, int row);
    static int kind_cat_of_row(int entry_mode, int cat, int row);
    static bool uses_19570(int cat, int row_cat);
    static bool is_3d_preview_cat(int cat, int row_cat);

    void open(int64_t from, int entry_mode, const saveio::SaveData* save, const PartsData& data);
    void fade_to(int64_t L, Page to);
    void out_to(int64_t L, Page to);
    void update(int64_t L, const saveio::SaveData* save, const PartsData& data);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const PartsData& data);

    uint32_t car_id() const { return static_cast<uint32_t>(rec[0x08] | (rec[0x09] << 8)); }
    uint32_t cat_mask(const PartsData& data) const;
    uint32_t row_mask(int cat_idx, const saveio::SaveData* save, const PartsData& data) const;
    int active_part_cat() const;
    int64_t length_in(Page p, const PartsData& data) const;
    int64_t length_out(Page p, const PartsData& data) const;
    int64_t row_text_len(const PartsData& data) const;
    int64_t icon_page_len(const PartsData& data) const;
    int64_t steady_from(const PartsData& data) const;
    bool fading_inner(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at && L < fade_in_at; }
    bool dialog_steady(int64_t L, const PartsData& data) const;
    bool list_scrolling(int64_t L, const PartsData& data) const;
    bool dress_scrolling(int64_t L, const PartsData& data) const;
    bool help_turning(int64_t L, const PartsData& data) const;
    bool steady(int64_t L, const PartsData& data) const;
    bool active(int64_t L) const { return L >= first && (leave < 0 || L < leave + kFadeOut); }
    uint32_t help_bar_msg() const;
    uint32_t confirm_part_cat() const;
    int current_hovered_id() const;
    int current_option_count() const;
    int current_option_fitted() const;
    game::Fit build_fit() const;

    // Timing and page state
    int64_t first = 0;
    int entry = 0;
    Page page = Page::kScrapList, under = Page::kScrapList;
    Page next = Page::kScrapList, prev = Page::kScrapList;
    int64_t page_from = 0, page_out = -1;
    int64_t dlg_from = 0, dlg_out = -1;
    int64_t back_from = 0;
    int64_t r1_from = -1;          // slot 3 "R1 HELP" label on entering state 1 (not from help)
    int64_t leave = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;
    int64_t icon_move_from = -1;   // replay page entry on LEFT/RIGHT

    // Inner fade transition (40 out, 1 black, 20 in)
    int64_t fade_out_at = -1;
    int64_t fade_in_at = -1;
    Page fade_target = Page::kScrapList;
    bool fade_is_push = false;

    // Navigation stack
    std::vector<StackEntry> stack;

    // Cursors and state
    int cat = 0;
    int row = 0;
    int row_top = 0;
    int row_prev_top = 0;
    int row_scroll_dir = 0;
    int64_t row_scroll_from = -1;

    // List state
    std::vector<int> list_ids;
    int list_cursor = 0;
    int list_top = 0;
    int list_prev_top = 0;
    int list_scroll_dir = 0;
    int64_t list_scroll_from = -1;
    int side = 0;                  // 0 both, 1 front, 2 rear
    int tyre_type = 0;             // 0..3 (cats 0x19..0x1C)
    uint32_t tyre_type_mask = 0xFu;
    int opt_cursor[3] = {0, 0, 0}; // 0: tip / stay / offset / color; 1: install point; 2: end plate
    int opt_top[3] = {0, 0, 0};
    int selected_part = -1;        // chosen part id for confirm/done
    int wheel_offset_max = 3;      // 1..3
    int ask = 0;                   // 0 = YES, 1 = NO
    int cannot_fit_cat = 0;
    int take_off_cat = 0;
    int take_off_count = 0;
    bool take_off_all_flag = false;
    int help_page = 0;
    int help_prev = 0;
    int64_t help_turn_from = -1;
    int64_t help_out_from = -1;
    int64_t help_enter_from = -1;
    int preview_view = 0;          // 0..2 for wheels R1 cycle
    bool from_help = false;

    // Scrap state
    garage::ListView scrap_list;
    std::vector<game::PartList::Spare> spares;
    int scrap_part_id = -1;
    int scrap_qty = 1;
    int scrap_max = 1;
    int scrap_distinct_before = 0;

    std::array<uint8_t, game::kSaveCarBytes> rec = {};
    int written = 0;

    // Remembered category/row masks (updated on open / fade / write)
    uint32_t cats_enabled = 0xFFu;
    uint32_t rows_enabled = 0x3FFu;

private:
    void rebuild_spares(const saveio::SaveData* save, const PartsData& data, bool keep_pos);
    void refresh_masks(const saveio::SaveData* save, const PartsData& data);
    void prepare_page(Page p, const saveio::SaveData* save, const PartsData& data, bool keep_cursors = false);
    void push_page(int64_t L, Page to, bool fade);
    void pop_page(int64_t L, bool fallback_leave = false);
    void open_dialog(int64_t L, Page dlg, int preset_ask);
    void close_dialog(int64_t L, Page back_to);
    void reset_list_cursors();
    void commit_fit(saveio::SaveData* save, const PartsData& data);
    void commit_take_off(saveio::SaveData* save, const PartsData& data);
    void step_list(int64_t L, int ud, int count, int vis, int& cur, int& top);
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct PartsLog {
    std::array<Parts, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Parts& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Parts& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace partslib
