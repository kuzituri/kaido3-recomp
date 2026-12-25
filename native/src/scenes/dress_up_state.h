#pragma once
// DRESS UP SHOP (screen 8, native/docs/scenes/dress_up_shop.md): state machine, cursors, lists, colour picker,
// strip/overwrite/luster/abort dialogs and in-memory save writes. Drawing follows in task 2.
#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "game/dress_up.h"
#include "game/car_tuning.h"
#include "scenes/day_shop_state.h"
#include "scenes/list_view.h"

namespace dressup {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int kListLines = 10;

// Sequence lengths from section 7 (TOC 19297); names by instance / TOC and sequence id.
struct SeqLens {
    int64_t bg_in = 30;            // 0xB2 (19390): 0x71
    int64_t bg_loop = 76;          // 0xB2 (19390): 0x72
    int64_t top_in = 25;           // 0xB4 (19392): 0x75 / 0x76
    int64_t top_out = 17;          // 0xB4 (19392): 0x77
    int64_t sheet_menu_in = 22;    // 0xBE (19674): 0x78
    int64_t sheet_menu_out = 20;   // 0xBE (19674): 0x79
    int64_t sticker_menu_in = 18;  // 0xB5 (19626): 0x2AF
    int64_t sticker_menu_out = 20; // 0xB5 (19626): 0x2B0
    int64_t colour_menu_in = 22;   // 0xB9 (19629): 0x2BC
    int64_t colour_menu_out = 20;  // 0xB9 (19629): 0x2BD
    int64_t ed_bg_in = 40;         // 0xBF (19675): 0x307
    int64_t ed_bg_loop = 76;       // 0xBF (19675): 0x308
    int64_t cat_hdr_in = 20;       // 0xC0 (19681): 0x309
    int64_t cat_side_opt = 10;     // 0xC0 (19681): 0x30A / 0x30B
    int64_t list_in = 40;          // 0xC1 (19677): 0x30C
    int64_t list_layer_l = 6;      // 0xC1 (19677): 0x30F
    int64_t list_layer_r = 6;      // 0xC1 (19677): 0x310
    int64_t list_loop = 100;       // 0xC1 (19677): 0x311
    int64_t list_scroll = 6;       // 0xC1 (19677): 0x30D / 0x30E
    int64_t frame_in = 20;         // 0xC2 (19678): 0x312
    int64_t frame_out = 10;        // 0xC2 (19678): 0x313
    int64_t side0_in = 30;         // 0xC3 (19679): 0x314
    int64_t side0_out = 10;        // 0xC3 (19679): 0x315
    int64_t side0_attach = 12;     // 0xC3 (19679): 0x316
    int64_t side1_in = 30;         // 0xC4 (19680): 0x317
    int64_t side1_out = 10;        // 0xC4 (19680): 0x318
    int64_t side1_attach = 12;     // 0xC4 (19680): 0x319
    int64_t insp_side0_in = 20;    // 0xC5 (19687): 0x392
    int64_t insp_side0_out = 10;   // 0xC5 (19687): 0x393
    int64_t insp_side1_in = 20;    // 0xC6 (19688): 0x394
    int64_t insp_side1_out = 10;   // 0xC6 (19688): 0x395
    int64_t set_title_in = 20;     // 0xC7 (19682): 0x31A
    int64_t full_car_in = 60;      // 0xCB (19686): 0x8F
    int64_t picker_in = 20;        // 0xCA (19685): 0x31F
    int64_t picker_out = 10;       // 0xCA (19685): 0x320
    int64_t strip_in = 22;         // 0xC8 (19684): 0x31D
    int64_t strip_out = 20;        // 0xC8 (19684): 0x31E
    int64_t overwrite_in = 20;     // 0xC9 (19683): 0x31B
    int64_t overwrite_out = 12;    // 0xC9 (19683): 0x31C
    int64_t notice_in = 17;        // 6 (19306): 0x8
    int64_t notice_out = 15;       // 6 (19306): 0x9
    int64_t ask_in = 26;           // 7 (19307): 0xA
    int64_t ask_out = 24;          // 7 (19307): 0xB
};

// State numbers match dress_up_shop.md section 4. States 2 and 0xA are unreachable and omitted.
enum class State : int {
    kTop = 0x00,
    kSheetMenu = 0x01,
    kColourMenu = 0x03,
    kNoSticker = 0x04,
    kStamp = 0x05,
    kSetStamp = 0x06,
    kInspectSheet = 0x07,
    kInspectBody = 0x08,
    kPicker = 0x09,
    kStripMenu = 0x0B,
    kLusterStamp = 0x0C,
    kViewStamp = 0x0D,
    kAskStripLayer = 0x0E,
    kAskStripAll = 0x0F,
    kAskInitLayer = 0x10,
    kAskInitAll = 0x11,
    kAskAttachStamp = 0x12,
    kAskAbortStamp = 0x13,
    kSetStripMenu = 0x14,
    kOverwrite = 0x15,
    kLusterSet = 0x16,
    kViewSet = 0x17,
    kSetAskStripAll = 0x18,
    kSetAskInitAll = 0x19,
    kAskAttachSet = 0x1A,
    kAskAbortSet = 0x1B,
};

enum class PopupKind { kNone, kOk, kYesNo, kLuster };

struct DressUp {
    enum class Event {
        kNone,
        kMove,
        kCategory,     // cue 3 (category / side change)
        kBlocked,      // cue 4
        kOk,
        kCancel,
        kExitShop,
        kWrite,
        kEnterColour,  // leave to screen 6 (kind in colour_kind)
        kEnterSticker, // leave to screen 7
    };

    struct SideMem {
        int layer = 0;
        int category = 0;
        int id = -1;
        int preset = 0;
    };

    static bool is_popup_state(State s);
    static bool is_yes_no_state(State s);
    static bool is_editor_state(State s);

    void open(int64_t from, const saveio::SaveData* save, const game::DealerData& data,
              const game::DressUpPresets& presets, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const game::DealerData& data,
                const game::DressUpPresets& presets, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data,
               const game::DressUpPresets& presets, const SeqLens& lens);

    void return_from_colour(int64_t L, int kind, const saveio::SaveData* save, const game::DealerData& data,
                            const SeqLens& lens);
    void return_from_sticker(int64_t L, const saveio::SaveData* save, const game::DealerData& data,
                             const SeqLens& lens);

    bool steady(int64_t L, const SeqLens& lens) const;
    bool active(int64_t L) const { return L >= first && (leave_at < 0 || L < leave_at + kFadeOut); }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + dayshop::used_to_shop_delay() : -1; }
    bool fading_inner(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at && L < fade_in_at; }

    // Accessors for drawing (task 2).
    const game::SheetSide& placing_side() const { return placing; }
    const game::SheetSide& work_side(int s) const { return work[s == 1 ? 1 : 0]; }
    const game::SheetSide& entry_side(int s) const { return entry[s == 1 ? 1 : 0]; }
    const game::SheetSide& backup_side() const { return backup; }
    int current_side() const { return side; }
    int current_layer() const { return layer; }
    int current_category() const { return category; }
    const garage::ListView& current_list() const { return list; }
    int current_sheet_id() const;
    int list_entry_id(int index) const;
    bool has_counter() const { return state == State::kStamp || state == State::kInspectSheet || is_editor_overlay(); }
    int counter_pos() const;
    int counter_total() const;
    int attached_index() const;
    int picker_row_index() const { return picker_row; }
    int picker_hue() const { return picker_h; }
    int picker_sat() const { return picker_s; }
    int picker_val() const { return picker_v; }
    int picker_sheet_id() const { return picker_id; }
    PopupKind popup_kind() const;
    uint32_t popup_msg() const;
    uint32_t help_bar_msg() const;
    bool shows_car() const;
    bool editor_visible() const;
    uint32_t strip_mask() const;
    bool sheet_colourable() const;
    bool sheet_badge_visible() const;
    int64_t length_in(State s, const SeqLens& lens) const;
    int64_t length_out(State s, const SeqLens& lens) const;

    // External hooks set by the owner.
    std::function<game::Sheet(int side, int id)> default_colour;
    bool colour_ready = false;
    bool sticker_ready = false;

    // Timing and state
    int64_t first = 0;
    int64_t state_from = 0;
    int64_t state_out = -1;
    int64_t fade_out_at = -1;
    int64_t fade_in_at = -1;
    int64_t leave_at = -1;
    int64_t blink_from = 0;
    int64_t attach_from = -1;
    int64_t layer_scroll_from = -1;
    int layer_scroll_dir = 0;
    int64_t side_opt_from = -1;
    int64_t layer_arrows_from = 0;
    uint32_t held = 0;

    State state = State::kTop;
    State prev = State::kTop;
    State under = State::kTop;
    State next = State::kTop;
    State fade_target = State::kTop;
    bool leave_to_colour = false;
    bool leave_to_sticker = false;
    int colour_kind = 0;
    int written = 0;

    std::vector<State> stack;

    // Cursors
    int top_cursor = 0;        // 0x2D1: 0..2
    int sheet_menu_cursor = 0; // 0x2D2: 0..3
    int sticker_cursor = 0;    // 0x465: preserved on return from screen 7
    int colour_cursor = 0;     // 0x464: 0..2
    int side = 0;              // 0x33C: 0 bonnet, 1 body sides
    int layer = 0;             // 0x31C: 0..4
    int category = 0;          // 0x31D: 0..10 or 0..12
    int preset = 0;            // 0x320: 0..40 / 0..47
    int strip_cursor = 0;      // 0x2D3 / 0x2D4
    int luster_cursor = 0;     // 0x2D6: 0 NORMAL, 1 LUSTER
    int overwrite_cursor = 0;  // 0x2D7: 0 OVERWRITE, 1 REATTACH
    int picker_row = 0;        // 0x2D5: 0 H, 1 S, 2 V, 3 DEFAULT
    int picker_h = 0;
    int picker_s = 0;
    int picker_v = 0;
    int picker_id = -1;
    int ask = 1;               // shared YES/NO cursor (0 = YES, 1 = NO)

    // Working copies (section 2.2)
    std::array<uint8_t, game::kSaveCarBytes> car{};
    game::SheetSide car_sheets[game::kSheetSides]{};
    game::SheetSide entry[game::kSheetSides]{};
    game::SheetSide work[game::kSheetSides]{};
    game::SheetSide placing{};
    game::SheetSide backup{};
    int car_maker = 0;

    // List and per-layer / per-side cursor memory
    std::vector<int> list_ids;
    garage::ListView list;
    int8_t mem_cat[game::kSheetSides][game::kSheetLayers]{};
    int16_t mem_id[game::kSheetSides][game::kSheetLayers]{};
    SideMem side_mem[game::kSheetSides]{};

private:
    bool is_editor_overlay() const;
    bool has_out_anim(State from_st, State to_st) const;
    game::Sheet query_default_colour(int s, int id) const;
    void sync_car(const saveio::SaveData* save, const game::DealerData& data);
    void write_car_sheets(saveio::SaveData* save, const game::SheetSide sides[game::kSheetSides]);
    void reset_editor_copies(bool inspect);
    void reset_cursor_memory();
    void rebuild_sheet_list(int64_t L, const saveio::SaveData* save, bool inspect, int select_id, bool select_no_sheet);
    void rebuild_preset_list(int64_t L, const game::DressUpPresets& presets, int select_preset);
    void refresh_placing(const game::DressUpPresets& presets);
    void update_picker_preview();
    void enter_popup(int64_t L, State dlg, int preset_ask);
    void close_popup(int64_t L, State back_to);
    void push_state(int64_t L, State to, bool fade);
    void pop_state(int64_t L, bool fade = false);
    void goto_state(int64_t L, State to, bool fade);
    void out_to(int64_t L, State to);
    void fade_to(int64_t L, State to);
    int first_enabled_strip(bool is_set) const;
    void finish_stamp_or_set(int64_t L, bool is_set, saveio::SaveData* save, bool& wrote);
};

// Display-lag ring buffer (same pattern as PartsShopLog).
struct DressUpLog {
    std::array<DressUp, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const DressUp& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const DressUp& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace dressup
