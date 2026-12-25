#pragma once
// PARTS SHOP (screen 0x18, native/docs/scenes/parts_shop.md): state machine, cursors, lists, cues and timings.
// All save mutations happen in memory only when leaving a notice state (parts_shop.md 6).
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "game/dealer.h"
#include "game/parts_shop.h"
#include "scenes/day_shop_state.h"
#include "scenes/list_view.h"

namespace partsshop {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int kSellLines = 10;
constexpr int kListVisible = 5;
constexpr int kDressVisible = 5;
constexpr int kWheelVisible = 8;
constexpr int kMakerCount = 5;
constexpr int kWheelBrandCount = 12;
constexpr int kHelpEnginePages = 9;
constexpr int kHelpTurboPages = 7;

// Sequence lengths filled from the motion bank; defaults match parts_shop.md 8 / parts_library.md 6.
struct SeqLens {
    int64_t top_in = 30;               // 0x75: 0x3D
    int64_t top_out = 20;              // 0x75: 0x231
    int64_t top_title_in = 30;         // 0x75: 0x3E
    int64_t sell_sub_in = 28;          // 0x98: 0x224
    int64_t sell_sub_out = 20;         // 0x98: 0x225
    int64_t sell_list_in = 40;         // 0x99: 0x17D
    int64_t sell_side_in = 26;         // 0x9D: 0x38F
    int64_t sell_side_out = 20;        // 0x9D: 0x390
    int64_t sell_qty_in = 25;          // 0x9B: 0x17E
    int64_t sell_qty_out = 24;         // 0x9B: 0x17F
    int64_t sell_ask_in = 26;          // 0x9C: 0x180
    int64_t sell_ask_out = 24;         // 0x9C: 0x181
    int64_t sell_ask2_in = 26;         // 0x9E: 0x226
    int64_t sell_ask2_out = 24;        // 0x9E: 0x227
    int64_t sell_done_in = 20;         // 0x9F: 0x228
    int64_t sell_done_out = 18;        // 0x9F: 0x229
    int64_t icons_in = 34;             // 0x77: 0x41
    int64_t page_in[8] = {30, 30, 30, 30, 30, 30, 30, 30};
    int64_t page_no_turbo_in = 30;     // 0x7A: 0x52
    int64_t maker_in = 30;             // 0x84: 0x17B
    int64_t maker_out = 18;            // 0x84: 0x17C
    int64_t list_in = 30;              // 0x94: 0x25D
    int64_t list_out = 20;             // 0x94: 0x25E
    int64_t list_scroll = 6;           // 0x25F / 0x260
    int64_t wing_in = 30;              // 0x93: 0x268
    int64_t wing_out = 18;             // 0x93: 0x269
    int64_t brand_in = 30;             // 0x8E: 0x287
    int64_t wheel_in = 35;             // 0x90: 0x262
    int64_t wheel_out = 17;            // 0x90: 0x263
    int64_t wheel_scroll = 6;          // 0x264 / 0x265
    int64_t offset_in = 30;            // 0x92: 0x266
    int64_t offset_out = 18;           // 0x92: 0x267
    int64_t dress_scroll = 6;          // 0x252 / 0x253
    int64_t turbo_ask_in = 26;         // 0xA0: 0x3A1
    int64_t turbo_ask_out = 24;        // 0xA0: 0x3A2
    int64_t help_in[2] = {40, 40};     // 0xA2: 0x4A / 0xA1: 0x44
    int64_t help_out[2] = {10, 10};    // 0xA2: 0x4E / 0xA1: 0x49
    int64_t help_turn = 20;            // 0x4D / 0x47
    int64_t notice_in = 17;            // 0x6: 0x8
    int64_t notice_out = 15;           // 0x6: 0x9
    int64_t ask_in = 26;               // 0x7: 0xA
    int64_t ask_out = 24;              // 0x7: 0xB
};

// State numbers match parts_shop.md 3. States 0x27, 0x34 and help 0x4B..0x4E are not built.
enum class State : int {
    kTop = 0x00,
    kSellSub = 0x01,
    kSellSpecialNotice = 0x02,
    kSellNoneFitted = 0x03,
    kSellStoreEmpty = 0x04,
    kSellFittedList = 0x05,
    kSellSide = 0x06,
    kSellConfirm = 0x07,
    kSellConfirmTurbo = 0x08,
    kSellConfirmSettings = 0x09,
    kSellConfirmRom = 0x0A,
    kSellStoreList = 0x0B,
    kSellQty = 0x0C,
    kSellStoreConfirm = 0x0D,
    kSellDone = 0x0E,
    kBuySpecialNotice = 0x0F,
    kCatIcons = 0x10,
    kPartRows = 0x11,
    kMakerList = 0x12,
    kItemList = 0x13,
    kOptionList = 0x14,
    kTyreSide = 0x15,
    kFixedItem = 0x16,
    kBoltOnAsk = 0x17,
    kBoltOnDone = 0x18,
    kRemoveTurboAsk = 0x19,
    kRemoveTurboDone = 0x1A,
    kTurboMoneyShort = 0x1B,
    kMufflerList = 0x1C,
    kMufflerTip = 0x1D,
    kWheelBrands = 0x1E,
    kWheelStrip = 0x1F,
    kWheelOffset = 0x20,
    kWheelSide = 0x21,
    kWingPoint = 0x22,
    kWingStay = 0x23,
    kWingPlate = 0x24,
    kMoneyShort = 0x25,
    kCannotFit = 0x26,
    kNeedsTurboKit = 0x28,
    kSameLevel = 0x29,
    kLowerLevel = 0x2A,
    kBuyAsk = 0x2B,
    kBoughtNotice = 0x2C,
    kBoughtNoticeSide = 0x2D,
    kEquipAsk = 0x2E,
    kEquipTurboAsk = 0x2F,
    kBothAsk = 0x30,
    kEquipped = 0x31,
    kMufflerMoneyShort = 0x32,
    kMufflerCannotFit = 0x33,
    kMufflerSameLevel = 0x35,
    kMufflerLowerLevel = 0x36,
    kMufflerBuyAsk = 0x37,
    kMufflerBought = 0x38,
    kMufflerEquipAsk = 0x39,
    kMufflerEquipped = 0x3A,
    kHelpEngine = 0x3B,  // 9 pages: 0x3B..0x43
    kHelpTurbo = 0x44,   // 7 pages: 0x44..0x4A
};

struct PartsShop {
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kExitShop, kWrite };

    static bool is_popup_state(State s);
    static bool is_yes_no_state(State s);
    static bool is_help_state(State s);
    static bool is_sell_state(State s);

    void open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);

    bool steady(int64_t L, const SeqLens& lens) const;
    bool active(int64_t L) const { return L >= first && (leave_at < 0 || L < leave_at + kFadeOut); }
    int64_t exit_label() const { return leave_at >= 0 ? leave_at + dayshop::used_to_shop_delay() : -1; }
    bool fading_inner(int64_t L) const { return fade_out_at >= 0 && L >= fade_out_at && L < fade_in_at; }
    bool list_scrolling(int64_t L, const SeqLens& lens) const;
    bool dress_scrolling(int64_t L, const SeqLens& lens) const;
    bool help_turning(int64_t L, const SeqLens& lens) const;

    // 3D preview (states 0x13 dress-up, 0x14, 0x16, 0x1F..0x24).
    bool uses_3d_preview() const;
    int preview_view_num() const;
    const std::array<uint8_t, game::kSaveCarBytes>& preview_rec() const { return preview_record; }

    // Header money (old amount until the notice is left; writes happen on leaving a notice).
    int32_t header_money_k(const saveio::SaveData* save) const { return save && save->usable() ? save->cp_k() : 0; }

    // Helpers for the drawing class (task 2).
    int hovered_id() const;
    int32_t buy_price_k(const game::DealerData& data) const;
    int32_t sell_total_k() const;
    uint32_t help_bar_msg(const saveio::SaveData* save, const game::DealerData& data) const;
    int help_bar_set() const;
    int64_t length_in(State s, const SeqLens& lens) const;
    int64_t length_out(State s, const SeqLens& lens) const;
    int current_cat() const { return game::shop_row_to_cat(g, row); }
    uint32_t car_id() const { return static_cast<uint32_t>(rec[0x08] | (rec[0x09] << 8)); }
    bool has_turbo(const game::DealerData& data) const;
    bool bolt_on_turbo(const game::DealerData& data) const;

    // Timing and state
    int64_t first = 0;
    int64_t state_from = 0;
    int64_t state_out = -1;
    int64_t fade_out_at = -1;
    int64_t fade_in_at = -1;
    int64_t leave_at = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;
    int64_t top_icons_from = 0;
    int64_t top_icons_out = -1;
    int64_t cat_enter_from = 0;
    int64_t cat_page_from = 0;
    int64_t icon_move_from = -1;
    int64_t help_turn_from = -1;
    int64_t help_out_from = -1;
    int64_t help_enter_from = -1;

    State state = State::kTop;
    State prev = State::kTop;
    State under = State::kTop;
    State next = State::kTop;
    State fade_target = State::kTop;
    bool fade_is_push = false;
    bool came_from_sell_sub = false;
    bool leaving_to_write = false;

    std::vector<State> stack;

    // Cursors
    int top_cursor = 0;        // 0 BUY, 1 SELL
    int sell_sub_cursor = 0;   // 0 EQUIPMENT PARTS, 1 PARTS TABLE
    int g = 0;                 // category 0..7
    int row = 0;               // part row within g
    int row_top = 0;
    int row_prev_top = 0;
    int row_scroll_dir = 0;
    int64_t row_scroll_from = -1;

    int maker = 0;             // 0..4
    int brand = 0;             // 0..11
    int brand_top = 0;
    int item_cursor = 0;       // 0x13 / 0x1C / 0x1F
    int item_top = 0;
    int item_prev_top = 0;
    int item_scroll_dir = 0;
    int64_t item_scroll_from = -1;

    int opt_cursor[3] = {0, 0, 0};  // wing: [0]=stay, [1]=point, [2]=plate; else [0]=tip/offset/option
    int opt_top[3] = {0, 0, 0};
    int side = 0;              // 0 both, 1 front, 2 rear (0x15, 0x21)
    int wheel_view = 0;        // 0..2 cycled by R1 in 0x1F, 0x20
    int ask = 0;               // shared YES/NO cursor (0 = YES, 1 = NO)
    int help_page = 0;
    int help_prev = 0;

    // Purchase flow flags
    std::vector<int> items;
    int selected_id = -1;
    bool from_needs_turbo = false;
    bool from_equip_no = false;
    bool from_side_screen = false;

    // SELL flow
    std::vector<game::SellEntry> sell_entries;
    garage::ListView sell_list;
    bool sell_from_store = false;
    int sell_selected_idx = 0;
    int sell_side = 0;         // 0 both, 1 front, 2 rear
    int sell_qty = 1;
    int sell_max_qty = 1;
    int32_t sell_unit_k = 0;

    // Car record copy & 3D preview record copy
    std::array<uint8_t, game::kSaveCarBytes> rec{};
    std::array<uint8_t, game::kSaveCarBytes> preview_record{};
    int written = 0;

private:
    void push_state(int64_t L, State to, bool fade);
    void pop_state(int64_t L);
    void goto_state(int64_t L, State to, bool fade);
    void out_to(int64_t L, State to);
    void fade_to(int64_t L, State to, bool is_push);
    void enter_popup(int64_t L, State dlg, int preset_ask, bool keep_ask = false);
    void close_popup(int64_t L, State back_to);
    void prepare_state(State s, const saveio::SaveData* save, const game::DealerData& data, bool keep_pos = false);
    void rebuild_sell_list(const saveio::SaveData* save, const game::DealerData& data, bool from_store, bool keep_pos);
    void refresh_preview(const saveio::SaveData* save, const game::DealerData& data);
    void step_list(int64_t L, int ud, int count, int vis, int& cur, int& top);
    void sync_rec(const saveio::SaveData* save);
    State next_equip_step(const game::DealerData& data) const;
    void commit_pending_write(State from_st, State to_st, saveio::SaveData* save, const game::DealerData& data);
};

// Display-lag ring buffer (same pattern as PartsLog / TuningDealerLog).
struct PartsShopLog {
    std::array<PartsShop, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const PartsShop& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const PartsShop& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace partsshop
