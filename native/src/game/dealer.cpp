#include "game/dealer.h"

#include <algorithm>
#include <cstring>

#include "formats/car_db.h"
#include "formats/car_setup.h"
#include "formats/toc.h"
#include "game/day_internal.h"
#include "game/new_game.h"
#include "game/part_change.h"
#include "game/ps2_ee.h"

namespace game {
namespace {

constexpr uint32_t kTocRpPrice = 3137;
constexpr size_t kRecordPoints = 0xEC68;     // s16
constexpr uint32_t kTocPartPrice = 3134;       // u32 price per part id (782 ids)
constexpr uint32_t kUsedTableVa = 0x3C74E0;    // 21 floats, mode 2 mileage depreciation
constexpr uint32_t kUsedK23TableVa = 0x3C7540; // 21 floats, mode 3 mileage depreciation
constexpr uint32_t kTradeTableVa = 0x3C75A0;   // 21 floats, mode 5 mileage depreciation
constexpr uint32_t kTradeUsedTblVa = 0x3C7600; // 21 floats, mode 6 mileage depreciation
constexpr int kMarketCap = 7;
constexpr size_t kMarketOff = 0x3C28;
constexpr size_t kMarketRecStride = 0xDC;
constexpr int kTuningCap = 4;
constexpr size_t kTuningOff = 0x4270;
constexpr size_t kTuningRecStride = 0xD8;
constexpr int32_t kMoneyMaxK = 999999999;
constexpr size_t kCarDbPaintsOff = 0x1AF4;
constexpr size_t kCarDbColoursOff = 0x1BC4;
constexpr size_t kCarDbClassOff = 0x2C4;
constexpr size_t kCarDbPriceOff = 0x2DC;
constexpr size_t kCarDbKindOff = 0x2E0;
constexpr size_t kCarDbUsedOnlyOff = 0x2E4;

constexpr size_t kPoolUsedOnly = 0x3C04;   // 264-bit set for cardb+0x2E4 != 0
constexpr size_t kPoolSeen = 0x3BBC;       // 264-bit set of unlocked models

constexpr size_t kListNodes = 0xD74;       // 50 nodes {s16 next, s16 record_idx}
constexpr size_t kFreeHead = 0xE3C;        // s16
constexpr size_t kListHead = 0xE40;        // s16
constexpr size_t kListCount = 0xE44;       // s16
constexpr size_t kRecords = 0xE48;         // 50 x 0xD8 bytes

int16_t rd_s16(const std::vector<uint8_t>& b, size_t off) {
    if (off + 2 > b.size()) return -1;
    return static_cast<int16_t>(b[off] | (b[off + 1] << 8));
}

uint32_t rd_u32(const std::vector<uint8_t>& b, size_t off) {
    if (off + 4 > b.size()) return 0;
    return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
           (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
}

void wr_s16(std::vector<uint8_t>& b, size_t off, int16_t v) {
    if (off + 2 > b.size()) return;
    const uint16_t u = static_cast<uint16_t>(v);
    b[off] = static_cast<uint8_t>(u & 0xFFu);
    b[off + 1] = static_cast<uint8_t>((u >> 8) & 0xFFu);
}

void wr_u32(std::vector<uint8_t>& b, size_t off, uint32_t v) {
    if (off + 4 > b.size()) return;
    b[off] = static_cast<uint8_t>(v & 0xFFu);
    b[off + 1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    b[off + 2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    b[off + 3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

bool bit_is_set(const saveio::SaveData& save, size_t base, int bit) {
    if (bit < 0 || bit >= kDealerMaxModels) return false;
    const size_t off = base + static_cast<size_t>(bit / 32) * 4;
    return (save.u32(off) & (1u << (bit % 32))) != 0;
}

void set_bit(saveio::SaveData& save, size_t base, int bit, bool value) {
    if (bit < 0 || bit >= kDealerMaxModels) return;
    const size_t off = base + static_cast<size_t>(bit / 32) * 4;
    if (off + 4 > save.sys.size()) return;
    const uint32_t mask = 1u << (bit % 32);
    const uint32_t cur = rd_u32(save.sys, off);
    wr_u32(save.sys, off, value ? (cur | mask) : (cur & ~mask));
}

const uint8_t* db_entry(const std::vector<uint8_t>& car_db, int model) {
    if (model < 0) return nullptr;
    const size_t off = static_cast<size_t>(model) * cardb::kCarDbRecBytes;
    if (off + cardb::kCarDbRecBytes > car_db.size()) return nullptr;
    return car_db.data() + off;
}

uint8_t drive_class_of(uint8_t raw_type) {
    switch (raw_type) {
    case 0: case 1: case 2: return 0;
    case 3: case 4: return 2;
    case 5: case 6: return 1;
    case 7: return 3;
    default: return 0;
    }
}

uint32_t colour_of(const uint8_t* hsv) {
    uint8_t rgb[3];
    carsetup::hsv_rgb(static_cast<uint16_t>(hsv[0] | (hsv[1] << 8)), hsv[2], hsv[3], rgb);
    return static_cast<uint32_t>(rgb[0]) | (static_cast<uint32_t>(rgb[1]) << 8) |
           (static_cast<uint32_t>(rgb[2]) << 16);
}

int32_t installed_parts_value_scaled(const uint8_t* rec, const DealerData& data, double factor) {
    if (!rec) return 0;
    static constexpr int kSingleCats[] = {
        1, 2, 3, 5, 6, 7, 8, 9, 12, 13, 14, 15, 16, 20, 21, 22, 23,
        29, 30, 31, 32, 33, 34, 35, 36, 37, 38,
    };
    // 0x1860E0 lists each part id once (equal front and rear parts count one time); 0x32D090 adds price * factor.
    std::vector<int> seen;
    const auto add_price = [&](int id) -> int32_t {
        if (id < 0 || id >= PartList::kParts) return 0;
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) return 0;
        seen.push_back(id);
        const size_t u = static_cast<size_t>(id);
        if (u >= data.part_price.size()) return 0;
        return static_cast<int32_t>(static_cast<double>(static_cast<int32_t>(data.part_price[u])) * factor);
    };
    int32_t sum = 0;
    sum += add_price(data.parts.id_of(PartList::kEcu, 0, 0, 0, rec[0x11]));
    for (int cat : kSingleCats) sum += add_price(installed_id(data.parts, rec, cat));
    for (int side : {1, 2}) {
        sum += add_price(installed_id(data.parts, rec, PartList::kTyre, side));
        sum += add_price(installed_id(data.parts, rec, PartList::kWheel, side));
    }
    return sum;
}

}  // namespace

bool load_dealer_data(const IFileSource& game, DealerData& out, std::string& err) {
    out = DealerData{};
    BuildToc toc;
    if (!toc.load(game, err)) return false;
    if (!toc.read_entry(game, cardb::kCarDbToc, out.car_db, err)) return false;
    std::vector<uint8_t> prices_raw;
    if (!toc.read_entry(game, kTocPartPrice, prices_raw, err)) return false;
    out.part_price.resize(prices_raw.size() / 4);
    for (size_t i = 0; i < out.part_price.size(); ++i) {
        out.part_price[i] = rd_u32(prices_raw, i * 4);
    }
    out.rp_price = rp_prices(game);
    auto read_tbl = [&](uint32_t va, std::array<float, 21>& dst) {
        uint8_t raw[21 * 4];
        if (!cardb::elf_read(game, va, raw, sizeof(raw), err)) return false;
        std::memcpy(dst.data(), raw, sizeof(raw));
        return true;
    };
    if (!read_tbl(kUsedTableVa, out.used_tbl)) return false;
    if (!read_tbl(kUsedK23TableVa, out.used_k23_tbl)) return false;
    if (!read_tbl(kTradeTableVa, out.trade_tbl)) return false;
    if (!read_tbl(kTradeUsedTblVa, out.trade_used_tbl)) return false;
    if (!out.parts.load(game, err)) return false;
    out.valid = true;
    return true;
}

std::vector<UsedListing> used_listings(const saveio::SaveData& save) {
    std::vector<UsedListing> out;
    if (!save.usable()) return out;
    if (kMarketOff + 0x28 + kMarketCap * kMarketRecStride > save.sys.size()) return out;
    const int16_t count = rd_s16(save.sys, kMarketOff + 0x24);
    if (count <= 0) return out;
    const int limit = std::min<int>(count, kMarketCap);
    int16_t node = rd_s16(save.sys, kMarketOff + 0x20);
    for (int i = 0; i < limit; ++i) {
        if (node < 0 || node >= kMarketCap) break;
        const size_t node_off = kMarketOff + 4 * static_cast<size_t>(node);
        const int16_t next = rd_s16(save.sys, node_off);
        const int16_t rec_idx = rd_s16(save.sys, node_off + 2);
        if (rec_idx >= 0 && rec_idx < kMarketCap) {
            const size_t rec_off = kMarketOff + 0x28 + kMarketRecStride * static_cast<size_t>(rec_idx);
            UsedListing item;
            std::memcpy(item.record.data(), save.sys.data() + rec_off, kCarRecSize);
            item.kind = static_cast<int>(save.sys[rec_off + 0xD8]);
            item.slot = static_cast<int>(static_cast<int8_t>(save.sys[rec_off + 0xD9]));
            out.push_back(item);
        }
        node = next;
    }
    return out;
}

int32_t used_price(const UsedListing& listing, const DealerData& data) {
    const uint16_t model = static_cast<uint16_t>(listing.record[0x08] | (listing.record[0x09] << 8));
    const uint8_t* e = db_entry(data.car_db, model);
    if (!e) return 0;
    int32_t base = 0;
    std::memcpy(&base, e + kCarDbPriceOff, sizeof(base));
    const bool mode3 = (listing.kind == 2 || listing.kind == 3);
    const std::array<float, 21>& tbl = mode3 ? data.used_k23_tbl : data.used_tbl;
    const double part_factor = mode3 ? 0.65 : 0.7;
    int32_t v = base;
    float mileage = 0.0f;
    std::memcpy(&mileage, listing.record.data() + 0xC8, sizeof(mileage));
    if (mileage > 0.0f) {
        const float clamped = std::min(mileage, 100.0f);
        const int idx = std::clamp(static_cast<int>(clamped) / 5, 0, 20);
        const float f = tbl[static_cast<size_t>(idx)];
        const ee::F price(static_cast<float>(base));   // each step rounded as the original does
        v = static_cast<int32_t>((price - price * ee::F(f)).v);
    }
    if ((listing.kind & 1) == 0) v += installed_parts_value_scaled(listing.record.data(), data, part_factor);
    return v;
}

std::vector<UsedListing> tuning_stock(const saveio::SaveData& save) {
    std::vector<UsedListing> out;
    if (!save.usable()) return out;
    if (kTuningOff + 0x1C + kTuningCap * kTuningRecStride > save.sys.size()) return out;
    const int16_t count = rd_s16(save.sys, kTuningOff + 0x18);
    if (count <= 0) return out;
    const int limit = std::min<int>(count, kTuningCap);
    int16_t node = rd_s16(save.sys, kTuningOff + 0x14);
    for (int i = 0; i < limit; ++i) {
        if (node < 0 || node >= kTuningCap) break;
        const size_t node_off = kTuningOff + 4 * static_cast<size_t>(node);
        const int16_t next = rd_s16(save.sys, node_off);
        const int16_t rec_idx = rd_s16(save.sys, node_off + 2);
        if (rec_idx >= 0 && rec_idx < kTuningCap) {
            const size_t rec_off = kTuningOff + 0x1C + kTuningRecStride * static_cast<size_t>(rec_idx);
            UsedListing item;
            std::memcpy(item.record.data(), save.sys.data() + rec_off, kCarRecSize);
            item.slot = static_cast<int>(out.size());
            item.kind = 0;
            out.push_back(item);
        }
        node = next;
    }
    return out;
}

int32_t tuning_price(const std::array<uint8_t, kCarRecSize>& record, const DealerData& data) {
    const uint16_t model = static_cast<uint16_t>(record[0x08] | (record[0x09] << 8));
    const uint8_t* e = db_entry(data.car_db, model);
    if (!e) return 0;
    int32_t base = 0;
    std::memcpy(&base, e + kCarDbPriceOff, sizeof(base));
    // Mode 4 of 0x32D090: the price of the car and of its parts together, times 1.25.
    return static_cast<int32_t>(static_cast<float>(base + installed_parts_value_scaled(record.data(), data, 1.0)) * 1.25f);
}

std::vector<int> cars_on_sale(const saveio::SaveData& save, int maker, const std::vector<uint8_t>& car_db, size_t pool) {
    std::vector<int> out;
    if (!save.usable()) return out;
    const int n = std::min(kDealerMaxModels, static_cast<int>(car_db.size() / cardb::kCarDbRecBytes));
    for (int m = 0; m < n; ++m) {
        if (!bit_is_set(save, pool, m)) continue;
        const uint8_t* e = db_entry(car_db, m);
        if (e && e[cardb::kCarDbMakerOff] == static_cast<uint8_t>(maker)) out.push_back(m);
    }
    return out;
}

std::vector<int32_t> rp_prices(const IFileSource& game) {
    BuildToc toc;
    std::vector<uint8_t> raw;
    std::string err;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocRpPrice, raw, err)) return {};
    std::vector<int32_t> out(raw.size() / 4);
    for (size_t i = 0; i < out.size(); ++i) out[i] = static_cast<int32_t>(rd_u32(raw, i * 4));
    return out;
}

std::vector<int> cars_to_exchange(const saveio::SaveData& save, const std::vector<int32_t>& prices, int maker, const std::vector<uint8_t>& car_db) {
    std::vector<int> out;
    if (!save.usable()) return out;
    const int n = std::min(kDealerMaxModels, static_cast<int>(prices.size()));
    for (int m = 0; m < n; ++m) {
        if (prices[static_cast<size_t>(m)] < 0 || bit_is_set(save, kPoolRecord, m)) continue;
        if (maker >= 0) {
            const uint8_t* e = db_entry(car_db, m);
            if (!e || e[cardb::kCarDbMakerOff] != static_cast<uint8_t>(maker)) continue;
        }
        out.push_back(m);
    }
    return out;
}

std::vector<int> makers_to_exchange(const saveio::SaveData& save, const DealerData& data) {
    std::vector<int> out;
    for (int mk = 0; mk < kDealerMaxMakers; ++mk)
        if (!cars_to_exchange(save, data.rp_price, mk, data.car_db).empty()) out.push_back(mk);
    return out;
}

void exchange_car(saveio::SaveData& save, int model, int price) {
    if (!save.usable()) return;
    set_bit(save, kPoolRecord, model, true);
    wr_s16(save.sys, kRecordPoints, static_cast<int16_t>(rd_s16(save.sys, kRecordPoints) - price));
}

std::vector<int> makers_on_sale(const saveio::SaveData& save, const std::vector<uint8_t>& car_db, size_t pool) {
    std::vector<int> out;
    if (!save.usable()) return out;
    bool present[kDealerMaxMakers] = {};
    const int n = std::min(kDealerMaxModels, static_cast<int>(car_db.size() / cardb::kCarDbRecBytes));
    for (int m = 0; m < n; ++m) {
        if (!bit_is_set(save, pool, m)) continue;
        const uint8_t* e = db_entry(car_db, m);
        if (e && e[cardb::kCarDbMakerOff] < kDealerMaxMakers) present[e[cardb::kCarDbMakerOff]] = true;
    }
    for (int mk = 0; mk < kDealerMaxMakers; ++mk) {
        if (present[mk]) out.push_back(mk);
    }
    return out;
}

int colour_count(int model, const std::vector<uint8_t>& car_db) {
    const uint8_t* e = db_entry(car_db, model);
    return e ? static_cast<int>(e[kCarDbColoursOff]) : 0;
}

uint32_t paint_colour(int model, int colour, int k, const std::vector<uint8_t>& car_db) {
    const uint8_t* e = db_entry(car_db, model);
    if (!e || colour < 0 || k < 0 || k > 1) return 0;
    const size_t row = kCarDbPaintsOff + 16 * static_cast<size_t>(colour) + 4 * static_cast<size_t>(k);
    if (row + 4 > cardb::kCarDbRecBytes) return 0;
    return colour_of(e + row);
}

int32_t new_car_price(const saveio::SaveData& save, int model, const std::vector<uint8_t>& car_db) {
    const uint8_t* e = db_entry(car_db, model);
    if (!e) return 0;
    int32_t base = 0;
    std::memcpy(&base, e + kCarDbPriceOff, sizeof(base));
    const int day = std::clamp(save.days(), 1, 999);
    const int d = (day - 1) % 28;
    float r = 0.0f;
    if (d == 20) r = 0.03f;
    else if (d == 21 || d == 22) r = 0.04f;
    else if (d == 23) r = 0.05f;
    else if (d == 24) r = 0.08f;
    return static_cast<int32_t>(static_cast<float>(base) * (1.0f - r));
}

int32_t trade_value(const uint8_t* record, bool with_parts, const DealerData& data, int mode) {
    if (!record) return 0;
    const uint16_t model = static_cast<uint16_t>(record[0x08] | (record[0x09] << 8));
    const uint8_t* e = db_entry(data.car_db, model);
    if (!e) return 0;
    int32_t base = 0;
    std::memcpy(&base, e + kCarDbPriceOff, sizeof(base));
    int32_t days = 0;
    std::memcpy(&days, record + 0xD0, sizeof(days));
    int32_t v = base / 2 - days;
    float mileage = 0.0f;
    std::memcpy(&mileage, record + 0xC8, sizeof(mileage));
    const bool mode6 = (mode == 6);
    const std::array<float, 21>& tbl = mode6 ? data.trade_used_tbl : data.trade_tbl;
    const double part_factor = mode6 ? 0.125 : 0.1;
    if (mileage > 0.0f) {
        const float clamped = std::min(mileage, 100.0f);
        const int idx = std::clamp(static_cast<int>(clamped) / 5, 0, 20);
        const float f = tbl[static_cast<size_t>(idx)];
        v = static_cast<int32_t>(static_cast<float>(v) - static_cast<float>(v) * f);
    }
    if (v < 1) v = 1;
    if (with_parts) v += installed_parts_value_scaled(record, data, part_factor);
    return v;
}

std::array<uint8_t, kCarRecSize> new_car_record(int model, int colour, const std::vector<uint8_t>& car_db) {
    std::array<uint8_t, kCarRecSize> r{};
    r[0x3E] = 2;
    r[0x52] = 2;
    r[0x53] = 2;
    r[0x54] = 2;
    r[0x55] = 2;
    r[0x56] = 3;
    r[0x57] = 7;
    r[0x64] = 5;
    r[0x65] = 5;
    r[0x69] = 10;
    for (size_t i = 0x6C; i <= 0x7B; ++i) r[i] = 0xFF;
    for (size_t k = 0; k < 2; ++k) {
        for (size_t i = 0; i < 5; ++i) {
            const size_t o = 0x7C + 0x20 * k + 6 * i;
            r[o + 0] = 0x68;
            r[o + 1] = 0x01;
            r[o + 2] = 0;
            r[o + 3] = 0;
            r[o + 4] = 0xFF;
            r[o + 5] = 0xFF;
        }
    }
    for (size_t i = 0xBD; i <= 0xC2; ++i) r[i] = 10;

    const uint16_t umodel = static_cast<uint16_t>(model);
    r[0x08] = static_cast<uint8_t>(umodel & 0xFFu);
    r[0x09] = static_cast<uint8_t>((umodel >> 8) & 0xFFu);
    const uint16_t ucol = static_cast<uint16_t>(colour);
    r[0x00] = static_cast<uint8_t>(ucol & 0xFFu);
    r[0x01] = static_cast<uint8_t>((ucol >> 8) & 0xFFu);

    if (const uint8_t* e = db_entry(car_db, model)) {
        const uint8_t cls = drive_class_of(e[kCarDbClassOff]);
        r[0x0A] = cls;
        r[0x19] = cls;
        r[0xC4] = e[kCarDbKindOff];
        std::memcpy(&r[0xD4], e + kCarDbPriceOff, 4);
    }
    return r;
}

const uint8_t* owned_car_record(const saveio::SaveData& save, int index) {
    if (!save.usable() || index < 0 || index >= save.owned_cars()) return nullptr;
    int16_t node = save.s16(kListHead);
    for (int i = 0; i < index; ++i) {
        if (node < 0 || node >= kDealerGarageCap) return nullptr;
        node = save.s16(kListNodes + 4 * static_cast<size_t>(node));
    }
    if (node < 0 || node >= kDealerGarageCap) return nullptr;
    const int16_t rec_idx = save.s16(kListNodes + 4 * static_cast<size_t>(node) + 2);
    if (rec_idx < 0 || rec_idx >= kDealerGarageCap) return nullptr;
    const size_t off = kRecords + kCarRecSize * static_cast<size_t>(rec_idx);
    return off + kCarRecSize <= save.sys.size() ? &save.sys[off] : nullptr;
}

bool add_car(saveio::SaveData& save, const std::array<uint8_t, kCarRecSize>& record, bool make_current,
             const std::vector<uint8_t>& car_db) {
    if (!save.usable()) return false;
    const int16_t count = rd_s16(save.sys, kListCount);
    if (count >= kDealerGarageCap) return false;
    const int16_t node = rd_s16(save.sys, kFreeHead);
    if (node < 0 || node >= kDealerGarageCap) return false;

    const size_t node_off = kListNodes + 4 * static_cast<size_t>(node);
    const int16_t rec_idx = rd_s16(save.sys, node_off + 2);
    if (rec_idx < 0 || rec_idx >= kDealerGarageCap) return false;

    // Append to the owned list. The game walks the list; sys+0xE42 is not a tail pointer.
    day_impl::Sys sys(save.sys);
    day_impl::List list(sys, kListNodes, kFreeHead - kListNodes, kListHead - kListNodes, kListCount - kListNodes);
    list.insert(count);

    // Copy car record into its slot; keep base price from DB if source +0xD4 is zero.
    const size_t dst_off = kRecords + kCarRecSize * static_cast<size_t>(rec_idx);
    if (dst_off + kCarRecSize > save.sys.size()) return false;
    std::memcpy(&save.sys[dst_off], record.data(), kCarRecSize);
    const uint16_t model = static_cast<uint16_t>(record[0x08] | (record[0x09] << 8));
    if (const uint8_t* e = db_entry(car_db, model)) {
        if (rd_u32(save.sys, dst_off + 0xD4) == 0) {
            std::memcpy(&save.sys[dst_off + 0xD4], e + kCarDbPriceOff, 4);
        }
    }

    const int new_count = count + 1;

    // Stats / flags (FUN_00290170).
    wr_u32(save.sys, 0xC1C, rd_u32(save.sys, 0xC1C) + 1u);
    wr_u32(save.sys, 0x5680, rd_u32(save.sys, 0x5680) | 8u);
    if (make_current) save.select_car(new_count - 1);

    if (record[0xC4] == 2) {
        set_bit(save, kPoolMain, model, false);
        set_bit(save, kPoolUsedOnly, model, false);
    }
    return true;
}

bool remove_car(saveio::SaveData& save, int index, const std::vector<uint8_t>& car_db) {
    if (!save.usable()) return false;
    const int16_t count = rd_s16(save.sys, kListCount);
    if (index < 0 || index >= count) return false;

    int16_t node = rd_s16(save.sys, kListHead);
    for (int i = 0; i < index; ++i) {
        if (node < 0 || node >= kDealerGarageCap) return false;
        node = rd_s16(save.sys, kListNodes + 4 * static_cast<size_t>(node));
    }
    if (node < 0 || node >= kDealerGarageCap) return false;

    const size_t node_off = kListNodes + 4 * static_cast<size_t>(node);
    const int16_t rec_idx = rd_s16(save.sys, node_off + 2);
    const size_t rec_off = kRecords + kCarRecSize * static_cast<size_t>(rec_idx);
    uint16_t model = 0;
    uint8_t kind = 0;
    if (rec_off + kCarRecSize <= save.sys.size()) {
        model = static_cast<uint16_t>(save.sys[rec_off + 0x08] | (save.sys[rec_off + 0x09] << 8));
        kind = save.sys[rec_off + 0xC4];
    }

    day_impl::Sys sys(save.sys);
    day_impl::List list(sys, kListNodes, kFreeHead - kListNodes, kListHead - kListNodes, kListCount - kListNodes);
    list.remove(index);

    const int current = save.current_index();
    if (index < current) save.select_car(current - 1);

    if (kind == 2 && bit_is_set(save, kPoolSeen, model)) {
        const uint8_t* e = db_entry(car_db, model);
        const bool used_only = e != nullptr && e[kCarDbUsedOnlyOff] != 0;
        set_bit(save, used_only ? kPoolUsedOnly : kPoolMain, model, true);
    }
    return true;
}

bool remove_listing(saveio::SaveData& save, int slot) {
    if (!save.usable()) return false;
    if (kMarketOff + 0x28 + kMarketCap * kMarketRecStride > save.sys.size()) return false;
    day_impl::Sys sys(save.sys);
    day_impl::List list(sys, kMarketOff, 0x1C, 0x20, 0x24);
    const int n = list.size();
    if (n <= 0 || n > kMarketCap) return false;
    int node = sys.s16(kMarketOff + 0x20);
    for (int pos = 0; pos < n; ++pos) {
        if (node < 0 || node >= kMarketCap) return false;
        const size_t node_off = kMarketOff + 4 * static_cast<size_t>(node);
        const int rec_idx = sys.s16(node_off + 2);
        if (rec_idx >= 0 && rec_idx < kMarketCap) {
            const size_t rec_off = kMarketOff + 0x28 + kMarketRecStride * static_cast<size_t>(rec_idx);
            if (sys.s8(rec_off + 0xD9) == slot) {
                list.remove(pos);
                return true;
            }
        }
        node = sys.s16(node_off);
    }
    return false;
}

bool sell_car(saveio::SaveData& save, int index, bool with_parts, int32_t price_k, const DealerData& data) {
    if (!save.usable()) return false;
    if (!with_parts) {
        if (const uint8_t* old_rec = owned_car_record(save, index)) {
            std::array<uint8_t, kCarRecSize> copy{};
            std::memcpy(copy.data(), old_rec, kCarRecSize);
            take_off_all(data.parts, save, copy.data());
        }
    }
    if (!remove_car(save, index, data.car_db)) return false;
    const int64_t next = static_cast<int64_t>(save.cp_k()) + static_cast<int64_t>(price_k);
    save.set_s32(0xD70, static_cast<int32_t>(std::min<int64_t>(next, kMoneyMaxK)));
    return true;
}

bool trade_car(saveio::SaveData& save, const std::array<uint8_t, kCarRecSize>& new_record, int old_index,
               bool make_current, bool all, const DealerData& data) {
    if (!save.usable()) return false;
    if (!all) {
        if (const uint8_t* old_rec = owned_car_record(save, old_index)) {
            std::array<uint8_t, kCarRecSize> copy{};
            std::memcpy(copy.data(), old_rec, kCarRecSize);
            take_off_all(data.parts, save, copy.data());
        }
    }
    if (!remove_car(save, old_index, data.car_db)) return false;
    return add_car(save, new_record, make_current, data.car_db);
}

void pay(saveio::SaveData& save, int32_t price_k) {
    if (!save.usable()) return;
    const int64_t next = static_cast<int64_t>(save.cp_k()) - static_cast<int64_t>(price_k);
    save.set_s32(0xD70, static_cast<int32_t>(std::max<int64_t>(0, next)));
}

bool remove_dealer_event(saveio::SaveData& save, int32_t type) {
    return remove_event(save, type);
}

}  // namespace game
