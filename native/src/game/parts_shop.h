#pragma once
// Rules, candidate lists, purchase decisions, sell lists, and in-memory save writes for PARTS SHOP (screen 0x18).
// See native/docs/scenes/parts_shop.md. All functions operate in memory only; nothing writes a file.
#include <cstdint>
#include <utility>
#include <vector>

#include "formats/save_data.h"
#include "game/dealer.h"

namespace game {

constexpr size_t kShopBitsOffset = 0x45EC;   // 100 bytes: parts released to the shop
constexpr int32_t kTurboRemoveCostK = 150;   // 150,000 CP
constexpr int kBoltOnTurboId = 0x169;
constexpr int kNoTurboId = 0x168;
constexpr int kShopStoreMax = 99;
constexpr int32_t kShopMoneyMaxK = 999999999;

// Purchase decision of FUN_002A6CF0 (parts_shop.md 4).
enum class BuyDecision {
    kMoneyShort,     // 0x25 (muffler: 0x32)
    kCannotFit,      // 0x26 (muffler: 0x33) - 99 stored and car cannot fit cat
    kNeedsTurboKit,  // 0x28 - g=1, row!=0, new level > rec+0x12
    kSameLevel,      // 0x29 (muffler: 0x35)
    kLowerLevel,     // 0x2A (muffler: 0x36)
    kBuy,            // 0x2B (muffler: 0x37)
};

// One entry in a SELL list (state 5 fitted or state 0xB store; FUN_0021B150).
struct SellEntry {
    int id = 0;
    int cat = 0;
    int count = 0;         // fitted count (1 or 2) in state 5; store count in state 0xB
    int side = 0;          // 0 = both/single, 1 = front, 2 = rear (state 5 tyres/wheels)
    int32_t sell_k = 0;    // trunc(price * 0.6) per copy, units of 1,000 CP
};

// True if part `id` is released to the shop (bit in sys+0x45EC, 100 bytes).
bool shop_bit_set(const saveio::SaveData& save, int id);

// Buy price from BUILD.TOC 3134 (units of 1,000 CP), 0 if out of range.
int32_t part_price_k(const DealerData& data, int id);

// Sell price per copy: trunc(price * 0.6) (parts_shop.md 5.4).
int32_t part_sell_price_k(const DealerData& data, int id);

// Half-open [first, last) id range for category `cat` (FUN_0035D910, parts_shop.md 5.2).
std::pair<int, int> shop_cat_range(int cat);

// Normalises sub-categories (9..0xB -> 9, 0x10..0x13 -> 0x10, 0x18..0x1C -> 0x18).
int shop_base_cat(int cat);

// FUN_0031AA80: stock part id for category `cat` and engine kind rec+0x0A.
int shop_stock_id(const PartList& parts, const uint8_t* rec, int cat);

// FUN_00319AF0: true for settings parts whose sell warns of a settings reset.
bool is_settings_cat(int cat);

// FUN_0031B2A0 == 1: car has a bolt-on turbo (not factory turbo).
bool is_bolt_on_turbo(const uint8_t* db_rec, const uint8_t* rec);

// Category/row mapping of parts_shop.md 5.1.
int shop_row_count(int g);
int shop_row_to_cat(int g, int row);

// FUN_002B7300: true if row `row` of category `g` can be selected (g=7 checks can_fit_cat; rows 6/9 require level 0).
bool shop_row_enabled(const DealerData& data, const uint8_t* db_rec, const uint8_t* rec, int g, int row);

// FUN_0031AD80: true if the fitted part of `cat` belongs to `maker` with level != 0.
bool shop_maker_fitted(const PartList& parts, const uint8_t* rec, int cat, int maker);

// Candidate part ids offered by the shop for (g, row, maker_or_brand) (parts_shop.md 5.3).
std::vector<int> shop_candidates(const DealerData& data, const saveio::SaveData& save, const uint8_t* rec,
                                 int g, int row, int maker_or_brand = 0);

// Purchase check of FUN_002A6CF0 (parts_shop.md 4).
BuyDecision shop_decide_purchase(const DealerData& data, const saveio::SaveData& save, const uint8_t* db_rec,
                                 const uint8_t* rec, int g, int row, int new_id);

// Sell lists (FUN_0021B150, parts_shop.md 5.5).
std::vector<SellEntry> shop_sell_fitted(const DealerData& data, const uint8_t* rec);
std::vector<SellEntry> shop_sell_store(const DealerData& data, const saveio::SaveData& save);

// Helper: car DB record pointer for the model in `rec` (+0x08), or nullptr if out of range.
const uint8_t* shop_db_rec(const DealerData& data, const uint8_t* rec);

// Save writes (parts_shop.md 6, FUN_002A9700). All update `save` (and `rec` when fitted) in memory only.
// option[0..2]:
//   muffler (g=2, row=0): option[0] = tip (0..8)
//   g=3, row=4 (cat 0x15) / g=7, row=4 (cat 0x21) / g=7, row=8 (cat 0x25): option[0] = choice
//   g=7, row=7 (GT wing, cat 0x24): option[0] = stay, option[1] = install point, option[2] = end plate
//   g=6 (wheels): option[0] = offset (0..2)
// side (g=5, g=6): 0 = both, 1 = front, 2 = rear.
void shop_turbo_reset_dependents(const DealerData& data, saveio::SaveData& save, uint8_t* rec);
void shop_buy_to_store(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int g, int row, int new_id);
void shop_buy_and_equip(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int g, int row, int new_id,
                        const int option[3], int side);
void shop_install_bolt_on_turbo(const DealerData& data, saveio::SaveData& save, uint8_t* rec);
void shop_remove_bolt_on_turbo(const DealerData& data, saveio::SaveData& save, uint8_t* rec);
void shop_sell_from_store(const DealerData& data, saveio::SaveData& save, int id, int qty);
void shop_sell_fitted(const DealerData& data, saveio::SaveData& save, uint8_t* rec, int id, int side);

}  // namespace game
