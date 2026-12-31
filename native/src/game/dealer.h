#pragma once
// Dealer data, pricing, car record creation, and in-memory owned-car list mutations (dealers.md 3, 6).
// Never writes to a memory card file.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/part_list.h"
#include "vfs/file_source.h"

namespace game {

constexpr size_t kPoolMain = 0x3BE0;       // 264-bit set of models on sale
constexpr size_t kPoolRecord = 0xD4C4;     // the same for RECORD CHALLENGE

constexpr int kDealerMaxModels = 264;
constexpr int kDealerMaxMakers = 18;
constexpr int kDealerGarageCap = 50;
constexpr size_t kCarRecSize = 0xD8;

struct DealerData {
    bool valid = false;
    std::vector<uint8_t> car_db;           // BUILD.TOC 2870 (264 * 0x1C00 bytes)
    std::vector<uint32_t> part_price;      // BUILD.TOC 3134 (u32 per part id, units of 1,000 CP)
    std::vector<int32_t> rp_price;         // BUILD.TOC 3137: RP of a car in RECORD POINT EXCHANGE, below 0 not offered
    std::array<float, 21> used_tbl{};      // ELF 0x3C74E0 (mode 2 mileage depreciation)
    std::array<float, 21> used_k23_tbl{};  // ELF 0x3C7540 (mode 3 mileage depreciation, kind 2/3)
    std::array<float, 21> trade_tbl{};     // ELF 0x3C75A0 (mode 5 mileage depreciation)
    std::array<float, 21> trade_used_tbl{}; // ELF 0x3C7600 (mode 6 mileage depreciation)
    PartList parts;
};

struct UsedListing {
    int slot = 0;   // market slot id (record +0xD9, 0..6)
    int kind = 0;   // listing kind (record +0xD8, 0..7)
    std::array<uint8_t, kCarRecSize> record{};
};

// Loads car DB (TOC 2870), part prices (TOC 3134), ELF depreciation tables (0x3C74E0..0x3C7600) and PartList.
bool load_dealer_data(const IFileSource& game, DealerData& out, std::string& err);

// Used car market listings in list order (dealers.md 4.1, sys+0x3C28).
std::vector<UsedListing> used_listings(const saveio::SaveData& save);

// Used listing price in units of 1,000 CP (modes 2 / 3 of dealers.md 6; parts only for even kinds).
int32_t used_price(const UsedListing& listing, const DealerData& data);

// Tuning car dealer stock in list order (dealers.md 5.1, sys+0x4270; at most 4 entries, kind = 0).
std::vector<UsedListing> tuning_stock(const saveio::SaveData& save);

// Tuning car price in units of 1,000 CP (mode 4 of dealers.md 6: base + 1.25 * parts).
int32_t tuning_price(const std::array<uint8_t, kCarRecSize>& record, const DealerData& data);

// Cars on sale for `maker` (bit set sys+0x3BE0, cardb+0x2F5 == maker), ascending model id.
std::vector<int> cars_on_sale(const saveio::SaveData& save, int maker, const std::vector<uint8_t>& car_db, size_t pool = kPoolMain);

// RECORD POINT EXCHANGE (record_challenge.md 16): the cars that are offered and not bought yet, of one maker or of all (-1).
std::vector<int32_t> rp_prices(const IFileSource& game);
std::vector<int> cars_to_exchange(const saveio::SaveData& save, const std::vector<int32_t>& prices, int maker = -1, const std::vector<uint8_t>& car_db = {});
std::vector<int> makers_to_exchange(const saveio::SaveData& save, const DealerData& data);
void exchange_car(saveio::SaveData& save, int model, int price);

// Makers (0..17) with at least one car on sale in sys+0x3BE0, ascending maker id.
std::vector<int> makers_on_sale(const saveio::SaveData& save, const std::vector<uint8_t>& car_db, size_t pool = kPoolMain);

// Number of paint colours for `model` (cardb byte 0x1BC4).
int colour_count(int model, const std::vector<uint8_t>& car_db);

// Paint swatch RGB (packed 0xBBGGRR for GsDraw colour_ov) for `model`, `colour`, half `k` (0 upper, 1 lower).
uint32_t paint_colour(int model, int colour, int k, const std::vector<uint8_t>& car_db);

// New car price in units of 1,000 CP (value mode 1, dealers.md 6).
int32_t new_car_price(const saveio::SaveData& save, int model, const std::vector<uint8_t>& car_db);

// Trade-in / sale value in units of 1,000 CP (mode 5: 0x14/0x2D, mode 6: 0x2E, dealers.md 6).
int32_t trade_value(const uint8_t* record, bool with_parts, const DealerData& data, int mode = 5);

// Builds a new 0xD8-byte car record for `model` and `colour` (dealers.md 3.5).
std::array<uint8_t, kCarRecSize> new_car_record(int model, int colour, const std::vector<uint8_t>& car_db);

// Returns a pointer to owned car record `index` in `save`, or nullptr if out of range.
const uint8_t* owned_car_record(const saveio::SaveData& save, int index);

// Adds `record` to the tail of the owned list (FUN_00290170 / FUN_00239310).
// Returns false if the garage is full or the save is unusable.
bool add_car(saveio::SaveData& save, const std::array<uint8_t, kCarRecSize>& record, bool make_current,
             const std::vector<uint8_t>& car_db);

// Removes owned car `index` from the list (FUN_002390F0).
bool remove_car(saveio::SaveData& save, int index, const std::vector<uint8_t>& car_db);

// Unlinks used listing `slot` (FUN_00309180): count - 1, node returned to free list. Timers are not touched.
bool remove_listing(saveio::SaveData& save, int slot);

// Sells owned car `index` (FUN_0028F360 + FUN_0028F2D0): if `!with_parts` fitted non-stock parts go to the store.
// Adds `price_k` to sys+0xD70, capped at 999999999.
bool sell_car(saveio::SaveData& save, int index, bool with_parts, int32_t price_k, const DealerData& data);

// Trades owned car `old_index` for `new_record` (FUN_0028FA30).
// When `!all`, non-stock fitted parts go to the store via game::take_off_all.
bool trade_car(saveio::SaveData& save, const std::array<uint8_t, kCarRecSize>& new_record, int old_index,
               bool make_current, bool all, const DealerData& data);

// Deducts `price_k` (units of 1,000 CP) from sys+0xD70, clamped at >= 0 (negative adds, no upper cap).
void pay(saveio::SaveData& save, int32_t price_k);

// Removes all events of `type` from sys+0xD0B8 (forwards to game::remove_event in new_game.cpp).
bool remove_dealer_event(saveio::SaveData& save, int32_t type);

}  // namespace game
