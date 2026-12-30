#pragma once
// TUNING CAR DEALER (screen 0x2D), native/docs/scenes/dealers.md 5.1.
// Hosted beside DayShop and UsedDealer inside GarageScene. All changes of the save are in memory only.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "scenes/day_shop_state.h"

namespace dayshop {

constexpr int kTuningTopItems = 4;    // FF, FR, MR, 4WD
constexpr int kTuningMenuItems = 3;   // BUY, DEMONSTRATION, STATE CAR

enum class TuningDealerState {
    kTop = 0,
    kCar = 1,
    kColours = 2,
    kCarMenu = 3,
    kPayment = 4,
    kNoMoney = 5,
    kGarageFull = 6,
    kTradeCar = 7,
    kTradeChoice = 8,
    kTradeConfirm = 9,
    kNoMoneyTrade = 0xA,
    kChangeCar = 0xB,
    kNumberPlate = 0xC,
};

struct TuningDealer {
    enum class Event {
        kNone,
        kMove,
        kBlocked,
        kOk,
        kCancel,
        kLoadCar,
        kSwapColour,
        kLoadOwnedCar,
        kStateCar,
        kCarList,
        kDemo,
        kOpenPlate,
        kPurchaseCommit,
        kExitShop,
        kExitHome,
    };

    void open(int64_t from, const saveio::SaveData* save, const SeqLens& lens);
    void update(int64_t L, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);

    void set_car_ready(bool ready) { car_ready = ready; }
    void after_plate(int64_t L, saveio::SaveData* save);

    bool steady(int64_t L, const SeqLens& lens) const;
    bool shows_car() const;
    bool shows_owned_car() const;
    bool shows_r1() const;
    bool hides_price() const;
    uint32_t help_msg() const;
    const game::UsedListing* current_stock() const;
    int current_car_model() const;
    int current_owned_index() const;
    // Back from another screen (STATE CAR, the car list, DEMONSTRATION MODEL): drawn again from label `from` on, panels come in again.
    void resume(int64_t from, const SeqLens& lens);
    int state_car_owned_index() const { return state == TuningDealerState::kCarMenu ? -1 : trade_car_cursor; }
    const std::array<uint8_t, game::kCarRecSize>& state_car_record() const { return selected_record; }
    int current_owned_model(const saveio::SaveData& save) const;
    int32_t current_car_price(const game::DealerData& data) const;
    int64_t exit_label() const;
    bool exit_to_home_first_car() const { return leave_home_first; }

    TuningDealerState state = TuningDealerState::kTop;

    // Timers / animation origins.
    int64_t first = 0;
    int64_t entry_from = 0;
    int64_t fade_in_from = -1;
    int64_t fade_out_at = -1;
    int64_t pending_at = -1;
    enum class Pending { kNone, kTop, kCar };
    Pending pending = Pending::kNone;

    int64_t blink_from = 0;
    int32_t unshown_k = 0;
    int64_t panel_from = -1;
    int64_t panel_out = -1;
    TuningDealerState panel_next = TuningDealerState::kTop;
    int64_t col_from = -1;
    int64_t col_out = -1;
    int64_t dots_from = -1;
    int64_t dots_out = -1;
    int64_t name_from = -1;
    bool car_ready = false;
    bool plate_pending = false;
    bool leave_shop = false;
    bool leave_home_first = false;
    bool bought_first_car = false;
    bool commit_done = false;
    bool has_owned = false;

    // State 0: FF / FR / MR / 4WD.
    int top_cursor = 0;

    // Stock at sys+0x4270.
    std::vector<game::UsedListing> stock;
    std::array<uint8_t, game::kCarRecSize> selected_record{};

    // State 2: colour row.
    int colour = 0;
    int colour_count = 1;
    int colour_win = 0;

    // State 3: BUY / DEMONSTRATION / STATE CAR.
    int car_menu_cursor = 0;

    // Buy / trade flow (states 4..0xC).
    int pay_cursor = 0;           // 0 CASH, 1 TRADE, 2 CANCEL
    int trade_car_cursor = 0;     // owned car index in state 7
    int trade_choice_cursor = 0;  // 0 ALL, 1 CAR ONLY, 2 STATE CAR
    int trade_confirm_cursor = 0; // 0 YES, 1 NO
    int ask_cursor = 0;           // 0 YES, 1 NO (0xB, 0xC)
    bool is_trade = false;
    bool trade_all = true;
    int32_t base_price_k = 0;
    int32_t final_price_k = 0;
    int32_t trade_val_all_k = 0;
    int32_t trade_val_car_k = 0;
    bool pending_make_current = true;
    std::array<uint8_t, game::kCarRecSize> pending_record{};

private:
    void enter_top(int64_t L, int cursor, const saveio::SaveData* save, const SeqLens& lens);
    void enter_car(int64_t L, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void start_fade(int64_t L, int64_t delay, Pending next);
    void open_panel(int64_t L, TuningDealerState target, const SeqLens& lens);
    void close_panel(int64_t L, TuningDealerState next);
    void ensure_colour_window();
    void apply_colour_to_selected();
    void commit_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current);
};

// Display-lag ring buffer (same pattern as DayShopLog / UsedDealerLog).
struct TuningDealerLog {
    std::array<TuningDealer, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const TuningDealer& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const TuningDealer& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace dayshop
