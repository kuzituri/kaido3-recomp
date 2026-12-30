#pragma once
// USED CAR DEALER (screen 0x2E), native/docs/scenes/dealers.md 4.
// Hosted beside DayShop inside GarageScene. All changes of the save are in memory only.
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"
#include "scenes/day_shop_state.h"

namespace dayshop {

enum class UsedDealerState {
    kTop = 0,
    kEmptyMarket = 1,
    kCarMenu = 2,
    kListings = 3,
    kPayment = 4,
    kNoMoney = 5,
    kGarageFull = 6,
    kTradeCar = 7,
    kTradeChoice = 8,
    kTradeConfirm = 9,
    kNoMoneyTrade = 0xA,
    kChangeCar = 0xB,
    kNumberPlate = 0xC,
    kOnlyOneCar = 0xD,
    kCannotSellCurrent = 0xE,
    kSellList = 0xF,
    kSellChoice = 0x10,
    kSellConfirm = 0x11,
    kSoldNotice = 0x12,
};

struct UsedDealer {
    enum class Event {
        kNone,
        kMove,
        kBlocked,
        kOk,
        kCancel,
        kLoadListing,
        kLoadOwnedCar,
        kStateCar,
        kCarList,
        kDemo,
        kOpenPlate,
        kPurchaseCommit,
        kSaleCommit,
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
    const game::UsedListing* current_listing() const;
    int current_listing_model() const;
    int current_owned_index() const;
    // Back from another screen (STATE CAR, the car list, DEMONSTRATION MODEL): drawn again from label `from` on, panels come in again.
    void resume(int64_t from, const SeqLens& lens);
    int state_car_owned_index() const { return current_owned_index(); }
    int current_owned_model(const saveio::SaveData& save) const;
    int32_t current_listing_price(const game::DealerData& data) const;
    int64_t exit_label() const;
    bool exit_to_home_first_car() const { return leave_home_first; }

    UsedDealerState state = UsedDealerState::kTop;

    // Timers / animation origins.
    int64_t first = 0;
    int64_t entry_from = 0;
    int64_t fade_in_from = -1;
    int64_t fade_out_at = -1;
    int64_t pending_at = -1;
    enum class Pending { kNone, kTop, kListings, kSellList, kExitShop, kExitHome, kCommitSaleToTop };
    Pending pending = Pending::kNone;

    int64_t blink_from = 0;
    int32_t unshown_k = 0;
    int64_t panel_from = -1;
    int64_t panel_out = -1;
    UsedDealerState panel_next = UsedDealerState::kTop;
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

    // State 0: BUY CAR / SELL CAR.
    int top_cursor = 0;

    // State 3: listings.
    std::vector<game::UsedListing> listings;
    int listing_cursor = 0;

    // State 2: BUY / DEMONSTRATION MODEL.
    int car_menu_cursor = 0;

    // Buy / trade flow (states 4..0xC).
    int pay_cursor = 0;           // 0 CASH, 1 TRADE, 2 CANCEL
    int trade_car_cursor = 0;     // owned car index in state 7
    int trade_choice_cursor = 0;  // 0 ALL, 1 CAR ONLY, 2 STATE CAR
    int trade_confirm_cursor = 0; // 0 YES, 1 NO
    int ask_cursor = 0;           // 0 YES, 1 NO (0xB, 0xC, 0x11)
    bool is_trade = false;
    bool trade_all = true;
    int32_t base_price_k = 0;
    int32_t final_price_k = 0;
    int32_t trade_val_all_k = 0;
    int32_t trade_val_car_k = 0;
    bool pending_make_current = true;
    game::UsedListing pending_listing{};

    // Sell flow (states 0xF..0x12).
    int sell_car_cursor = 0;
    bool list_after_pages = false;   // SEEN: after CAR LIST the price of the car is made with the part factor of the other dealers, until the next key
    int sell_choice_cursor = 0;   // 0 SELL ALL, 1 SELL CAR ONLY, 2 STATE CAR
    bool sell_all = true;
    int32_t sell_val_all_k = 0;
    int32_t sell_val_car_k = 0;

private:
    void enter_top(int64_t L, int cursor, const saveio::SaveData* save, const SeqLens& lens);
    void enter_listings(int64_t L, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void enter_sell_list(int64_t L, const saveio::SaveData* save, const game::DealerData& data, const SeqLens& lens);
    void start_fade(int64_t L, int64_t delay, Pending next);
    void open_panel(int64_t L, UsedDealerState target, const SeqLens& lens);
    void close_panel(int64_t L, UsedDealerState next);
    void commit_add_or_trade(saveio::SaveData* save, const game::DealerData& data, bool make_current);
};

// Display-lag ring buffer (same pattern as DayShopLog).
struct UsedDealerLog {
    std::array<UsedDealer, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const UsedDealer& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const UsedDealer& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace dayshop
