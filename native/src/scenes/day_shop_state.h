#pragma once
// Day HOME: SHOP menu (screen 0x27) and NEW CAR DEALER (screen 0x14), native/docs/scenes/dealers.md 2, 3.
// In-memory only: never writes to a memory card file.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "scenes/load_waits.h"

namespace dayshop {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kNextPanelDelay = 2;   // labels between the end of an out-animation and the next panel (measured)
constexpr int64_t kFadeInLen = 20;
constexpr int kMenuItems = 5;          // NEW CAR, USED CAR, TUNING CAR, PARTS, DRESS UP
constexpr int kVisibleMakers = 7;      // 7 gold frames in 19447
constexpr int kVisibleColours = 14;    // discs before scroll in 19325

// Fades (task timings).
inline int64_t shop_to_home_delay() { return kFadeOut + load_waits::frames(23, 1); }
inline int64_t shop_to_dealer_delay() { return kFadeOut + load_waits::frames(42, 1); }
inline int64_t shop_to_used_delay() { return kFadeOut + load_waits::frames(32, 1); }
inline int64_t used_to_shop_delay() { return kFadeOut + load_waits::frames(19, 1); }
inline int64_t dealer_to_makers_delay() { return kFadeOut + load_waits::frames(2, 1); }
inline int64_t dealer_to_cars_delay() { return kFadeOut + load_waits::frames(2, 1); }
inline int64_t dealer_to_home_delay() { return kFadeOut + load_waits::frames(42, 1); }
inline int64_t car_load_first_wait() { return load_waits::frames(43); }
inline int64_t used_load_wait() { return load_waits::frames(52); }
inline int64_t owned_load_first_wait() { return load_waits::frames(54); }
inline int64_t owned_load_move_wait() { return load_waits::frames(66); }
inline int64_t car_load_move_wait() { return load_waits::frames(44); }
constexpr int64_t kDotsToColoursDelay = 28;
constexpr int64_t kPanelGap = 36;      // closing first panel + opening next panel (measured OK at t -> open at t+36)

// Sequence lengths filled from motion bank 19297; defaults match dealers.md / task.
struct SeqLens {
    int64_t menu_bg_in = 45;     // 0x3A (19331 slot 0)
    int64_t menu_bg_loop = 115;  // 0x3B (19331 slot 1)
    int64_t menu_ui_in = 35;     // 0x3C (19330)

    int64_t mk_bg_in = 35;       // 0x4F (19333 slot 0)
    int64_t mk_bg_loop = 77;     // 0x3B3 (19333)
    int64_t mk_title_in = 41;    // 0x230 (19332)
    int64_t mk_logo_in = 50;     // 0x26 (19446)
    int64_t mk_logo_change = 20; // 0x27 (19446)
    int64_t mk_row_in = 32;      // 0x2A (19447)
    int64_t arrows_loop = 121;   // 0x2B (group 28 / 19324)

    int64_t dots_in = 25;        // 0x2D (19324)
    int64_t dots_out = 20;       // 0x2E (19324)
    int64_t col_in = 18;         // 0x31 (19325)
    int64_t col_out = 15;        // 0x32 (19325)

    int64_t pay_in = 28;         // 0x22A (19588)
    int64_t pay_out = 20;        // 0x22B (19588)
    int64_t trade_in = 28;       // 0x22C (19589)
    int64_t trade_out = 20;      // 0x22D (19589)
    int64_t conf_in = 28;        // 0x22E (19590)
    int64_t conf_out = 20;       // 0x22F (19590)

    int64_t notice_in = 17;      // 0x08 (19306)
    int64_t notice_out = 15;     // 0x09 (19306)
    int64_t ask_in = 26;         // 0x0A (19307)
    int64_t ask_out = 24;        // 0x0B (19307)

    int64_t used_bg_in = 35;     // 0x5C (19373)
    int64_t used_bg_loop = 77;   // 0x5D (19373)
    int64_t used_title_in = 41;  // 0x27A (19609)
    int64_t used_icons_in = 32;  // 0x5E (19374)
    int64_t used_buy_in = 28;    // 0x234 (19591)
    int64_t used_buy_out = 20;   // 0x235 (19591)
    int64_t used_sell_in = 28;   // 0x232 (19593)
    int64_t used_sell_out = 20;  // 0x233 (19593)

    int64_t tuning_bg_in = 35;    // 0x5C (19586)
    int64_t tuning_bg_loop = 77;  // 0x5D (19586)
    int64_t tuning_top_in = 41;   // 0x27C (19585)
    int64_t tuning_menu_in = 28;  // 0x27D (19592)
    int64_t tuning_menu_out = 20; // 0x27E (19592)
};

enum class Mode { kMenu, kNewCar };

enum class DealerState {
    kMakers = 0,
    kCars = 1,
    kColours = 2,
    kPayment = 3,
    kNoMoney = 4,
    kGarageFull = 5,
    kTradeCar = 6,
    kTradeChoice = 7,
    kTradeConfirm = 8,
    kNoMoneyTrade = 9,
    kChangeCar = 0xA,
    kNumberPlate = 0xB,
    kShift = 0x20,   // RECORD CHALLENGE only: the question SHIFT ASSIST
    kBuyCar = 0x21, kCarAdded, kCarShort,   // RECORD POINT EXCHANGE: states 2, 3, 4 of screen 0x20
};

struct DayShop {
    enum class Event {
        kNone,
        kMove,
        kBlocked,
        kOk,
        kCancel,
        kLoadNewCar,     // state 1 entered or car changed (show ring)
        kSwapColour,     // state 2 colour changed (silent reload, no ring)
        kLoadOwnedCar,   // state 6 entered or owned car changed
        kStateCar,       // state 7 cursor 2: open STATE CAR for trade_car_cursor
        kCarList,        // state 6 R1: open owned car list
        kOpenPlate,      // state 0xB YES: host should open plate editor for last owned car
        kPurchaseCommit, // save was mutated (refresh kit/header/car)
        kExitHome,       // leave to day HOME (after first car purchase)
        kExitHomeMenu,   // CANCEL from SHOP menu back to HOME
    };

    void open(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    // The choice of the car of RECORD CHALLENGE (screen 0x1C, record_challenge.md 5): the same pages without prices.
    void open_record(int64_t from, int category, bool assist, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);

    // Called by host when the 3D car load has finished (allows OK in state 1).
    void set_car_ready(bool ready) { car_ready = ready; }
    // Called by host when plate editor finishes (commits exit target).
    void after_plate(int64_t L, saveio::SaveData* save);
    // Called by host when returning from USED or TUNING CAR DEALER to the SHOP menu.
    void return_from_used_dealer(int64_t L, const saveio::SaveData* save, const SeqLens& lens, int cursor = 1);
    bool consume_enter_used();
    bool consume_enter_tuning();
    bool consume_enter_parts_shop();
    bool consume_enter_dress_up();

    bool menu_ready(int64_t L, const SeqLens& lens) const { return mode == Mode::kMenu && L >= entry_from + lens.menu_ui_in; }
    bool steady(int64_t L, const SeqLens& lens) const;
    uint32_t menu_mask(const saveio::SaveData* save) const;
    uint32_t help_msg() const;
    int current_maker() const;
    int current_model() const;
    // Back from another screen (STATE CAR, the car list, DEMONSTRATION MODEL): drawn again from label `from` on, panels come in again.
    void resume(int64_t from, const SeqLens& lens);
    int state_car_owned_index() const { return trade_car_cursor; }
    int32_t car_price(const saveio::SaveData* save, const game::DealerData& data) const;
    int64_t exit_label() const;
    bool exit_to_home_first_car() const { return bought_first_car; }
    bool exit_to_home_cancel() const { return leave_home_cancel; }

    // The cars of RECORD POINT EXCHANGE (screen 0x20, record_challenge.md 16).
    void open_exchange(int64_t from, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void take_car(saveio::SaveData* save);   // the car is paid once the picture is black
    int rp_price(const game::DealerData& data) const;

    bool record = false;
    int versus = 0;               // VS BATTLE: with record, the player (1, 2) who chooses
    bool exchange = false;
    int record_kind = 0;          // 1 = CA ATTACK (the word at the top)
    int bought = -1, bought_rp = 0;
    int record_category = 0;      // 0 NORMAL CAR, 1 PLAYER'S CAR
    bool record_assist = false;   // the setting of OPTION: where the question opens
    bool manual_ok = true;        // NO can be chosen (not for a car without a clutch, car database +0x1A0)
    enum class Left { kNo, kCancel, kChosen } record_left = Left::kNo;

    Mode mode = Mode::kMenu;
    DealerState state = DealerState::kMakers;

    // Timers / animation origins
    int64_t first = 0;
    int64_t entry_from = 0;
    int64_t fade_in_from = -1;
    int64_t fade_out_at = -1;
    int64_t pending_mode_at = -1;
    Mode pending_mode = Mode::kMenu;
    DealerState pending_state = DealerState::kMakers;
    bool from_home = true;
    bool replay_mk_bg = true;
    bool leave_home_cancel = false;
    bool leave_home_first = false;
    bool bought_first_car = false;
    bool plate_pending = false;
    bool enter_used_pending = false;
    bool enter_used_ready = false;
    bool enter_tuning_pending = false;
    bool enter_tuning_ready = false;
    bool enter_parts_shop_pending = false;
    bool enter_parts_shop_ready = false;
    bool enter_dress_up_pending = false;
    bool enter_dress_up_ready = false;

    int64_t blink_from = 0;
    int32_t unshown_k = 0;   // price just paid: the header shows the old amount until the picture is black
    int64_t panel_from = -1;
    int64_t panel_out = -1;
    DealerState panel_next = DealerState::kMakers;
    int64_t col_from = -1;
    int64_t col_out = -1;
    int64_t dots_from = -1;
    int64_t dots_out = -1;
    int64_t logo_change_from = -1;
    int64_t logo_name_from = -1;
    bool car_ready = false;

    // SHOP menu (0x27)
    int menu_cursor = 0;
    uint32_t mask = 0x03u;

    // NEW CAR DEALER (0x14)
    std::vector<int> makers;
    int maker_cursor = 0;
    int maker_prev = 0;
    int maker_win = 0;            // first maker index shown in slot 0

    std::vector<int> models;
    int model_cursor = 0;

    int colour = 0;
    int colour_count = 1;
    int colour_win = 0;

    int pay_cursor = 0;           // 0 CASH, 1 TRADE, 2 CANCEL
    int trade_car_cursor = 0;     // owned car index in state 6
    int trade_choice_cursor = 0;  // 0 ALL, 1 CAR ONLY, 2 STATE CAR
    int trade_confirm_cursor = 0; // 0 YES, 1 NO
    int ask_cursor = 0;           // 0 YES, 1 NO (0xA, 0xB)
    bool is_trade = false;
    bool trade_all = true;
    int32_t base_price_k = 0;
    int32_t final_price_k = 0;
    int32_t trade_val_all_k = 0;
    int32_t trade_val_car_k = 0;
    int32_t pending_model = 0;
    int32_t pending_colour = 0;
    bool pending_make_current = true;
    bool commit_done = false;
    bool has_owned = false;

private:
    void enter_menu(int64_t L, bool coming_from_home, int cursor, const saveio::SaveData* save, const SeqLens& lens);
    void enter_makers(int64_t L, bool full_bg, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void enter_cars(int64_t L, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void start_fade(int64_t L, int64_t delay, Mode next_mode, DealerState next_state);
    void open_panel(int64_t L, DealerState target, const SeqLens& lens);
    void close_panel(int64_t L, DealerState next);
    void refresh_maker_models(const saveio::SaveData* save, const game::DealerData& data);
    void refresh_colours(const game::DealerData& data);
    void ensure_maker_window();
    void ensure_colour_window();
    void commit_car_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current);
};

// Display-lag ring buffer (same pattern as ShopLog).
struct DayShopLog {
    std::array<DayShop, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const DayShop& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const DayShop& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace dayshop
