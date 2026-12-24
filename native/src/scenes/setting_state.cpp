#include "scenes/setting_state.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "game/car_tuning.h"
#include "input/pad_state.h"

namespace setting {
namespace {

float lef(const uint8_t* p) {
    float f = 0.0f;
    std::memcpy(&f, p, 4);
    return f;
}

int32_t lei(const uint8_t* p) {
    int32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

int8_t rec_s8(const uint8_t* r, size_t o) { return static_cast<int8_t>(r[o]); }
int16_t rec_s16(const uint8_t* r, size_t o) { return static_cast<int16_t>(r[o] | (r[o + 1] << 8)); }

void write_s16(saveio::SaveData* save, size_t o, int32_t v) {
    const uint16_t u = static_cast<uint16_t>(static_cast<int16_t>(v));
    save->set_car_byte(o, static_cast<uint8_t>(u & 0xFF));
    save->set_car_byte(o + 1, static_cast<uint8_t>(u >> 8));
}

// Extra keys in gear row edit state (setting.md 3.1; physical names are a guess).
struct GearStepKey {
    uint16_t bit;
    int delta;
};
constexpr GearStepKey kGearStepKeys[] = {
    {pad::kL1, -10},
    {pad::kR1, +10},
    {pad::kL2, -1},
    {pad::kR2, +1},
};

constexpr size_t kSuspOff[Setting::kSuspRows] = {0x5C, 0x5D, 0x5E, 0x5F, 0x60, 0x61, 0x62, 0x63};
constexpr size_t kAlignOff[Setting::kAlignRows] = {0x58, 0x59, 0x5A, 0x5B};
constexpr size_t kOthersOff[Setting::kOthersRows] = {0x64, 0x65, 0x66, 0x6A, 0x67, 0x68, 0x69, 0x56, 0x57};

}  // namespace

bool read_car(const IFileSource& game, const saveio::SaveData& save, CarData& out, std::string& err) {
    out = CarData{};
    if (!save.usable()) {
        err = "setting: save is not usable";
        return false;
    }
    const uint8_t* rec = save.car_record();
    if (!rec) {
        err = "setting: no car record";
        return false;
    }
    const uint32_t car_id = static_cast<uint32_t>(static_cast<uint16_t>(save.car_model()));
    BuildToc toc;
    std::vector<uint8_t> db;
    if (!toc.load(game, err) || !toc.read_entry(game, cardb::kCarDbToc, db, err)) return false;
    const size_t base = static_cast<size_t>(car_id) * cardb::kCarDbRecBytes;
    if (base + cardb::kCarDbRecBytes > db.size()) {
        err = "setting: car id outside the car DB";
        return false;
    }
    const uint8_t* db_rec = &db[base];

    // Copy record and clear setting deltas 0x40..0x51 so tune_car gives stock ratios with parts applied.
    uint8_t copy[game::kSaveCarBytes];
    std::memcpy(copy, rec, game::kSaveCarBytes);
    std::memset(copy + 0x40, 0, 0x12);

    game::TunedCar tuned;
    if (!game::tune_car(game, db_rec, copy, tuned, err)) return false;

    out.valid = true;
    out.drive_type = db_rec[0x2F6];
    out.layout = lei(db_rec + 0x164);
    out.car_class = db_rec[0x2E0];
    out.gear_count = std::clamp(lei(&tuned.rec[0x170]), 1, 6);
    for (int g = 0; g < 6; ++g) {
        const float ratio = std::fabs(lef(&tuned.rec[0x180 + 4 * static_cast<size_t>(g + 1)]));
        out.stock_gear[g] = static_cast<int32_t>(ratio * 1000.0f + 0.5f);
    }
    const float fin = std::fabs(lef(&tuned.rec[0x174]));
    out.stock_gear[6] = static_cast<int32_t>(fin * 1000.0f + 0.5f);
    out.redline_rpm = lef(&tuned.rec[0x324]);
    const size_t tyre = out.layout == 0 ? 0xBD4u : 0x1360u;
    out.tyre_radius = lef(&tuned.rec[tyre + 0x2C]);
    return true;
}

int gear_speed_kmh(float radius, float redline_rpm, int32_t ratio_milli, int32_t final_milli) {
    if (radius <= 0.0f || redline_rpm <= 0.0f || ratio_milli <= 0 || final_milli <= 0) return 0;
    constexpr double kTwoPi = 6.28318530717958647692;
    const double ratio = static_cast<double>(ratio_milli) / 1000.0;
    const double fin = static_cast<double>(final_milli) / 1000.0;
    const double kmh = (kTwoPi * static_cast<double>(radius) * static_cast<double>(redline_rpm) / 60.0) * 3.6 / (ratio * fin);
    return static_cast<int>(kmh);
}

int64_t Setting::length_in(Page p) const {
    switch (p) {
    case Page::kIcons: return 29;
    case Page::kPower: return 22;
    case Page::kGear: return 26;
    case Page::kTorque: return 28;
    case Page::kLsd: return 28;
    case Page::kSusp: return 22;
    case Page::kAlign: return 32;
    case Page::kOthers: return 36;
    case Page::kHelp: return 40;
    }
    return 0;
}

int64_t Setting::length_out(Page p) const {
    switch (p) {
    case Page::kIcons: return 17;
    case Page::kPower: return 16;
    case Page::kGear:
    case Page::kTorque:
    case Page::kLsd:
    case Page::kSusp:
    case Page::kAlign:
    case Page::kOthers:
    case Page::kHelp: return 10;
    }
    return 0;
}

int64_t Setting::steady_from() const {
    if (page == Page::kHelp) return page_from + length_in(Page::kHelp);
    return page_from + length_in(page) + (page_from == first ? kFirstExtra : 0);
}

bool Setting::steady(int64_t L) const {
    if (page_out >= 0 || help_out >= 0) return false;
    if (scrolling(L)) return false;
    return L >= steady_from();
}

void Setting::init_from_save(const saveio::SaveData* save) {
    const uint8_t* rec = (save && save->usable()) ? save->car_record() : nullptr;
    is_rival = rec && rec[0xC4] == 3;
    is_special = car.car_class == 2;
    is_4wd = car.layout == 3;
    has_wing = rec && rec[0x39] != 0;
    gearbox_lv = rec ? rec[0x20] : 0;
    lsd_type = rec ? rec[0x22] : 0;
    lsd_lv = rec ? rec[0x23] : 0;
    susp_lv = rec ? std::clamp<int>(rec[0x24], 0, 5) : 0;

    // Masks (setting.md 6.12)
    icon_mask = (is_rival || is_special) ? 8u : 0xFu;

    if (gearbox_lv != 0) {
        gear_mask = 0;
        for (int i = 0; i < car.gear_count && i < 6; ++i) gear_mask |= (1u << i);
        gear_mask |= (1u << 6);   // FINAL
    } else {
        gear_mask = 0;
    }

    uint32_t drive_bits = 0;
    if (lsd_lv != 0) {
        if (car.drive_type == 0) drive_bits = 1u;       // FF -> front
        else if (car.drive_type == 4) drive_bits = 3u;  // 4WD -> both
        else drive_bits = 2u;                           // FR/MR/RR -> rear
    }
    torque_mask = drive_bits | 4u;
    lsd_mask = drive_bits | 4u;
    if (lsd_lv == 0) { lsd_min = 2; lsd_max = 2; }
    else if (lsd_lv == 1) { lsd_min = 0; lsd_max = 5; }
    else if (lsd_lv == 2) { lsd_min = 0; lsd_max = 7; }
    else { lsd_min = 0; lsd_max = 10; }

    susp_mask[0] = susp_lv != 0 ? 0xFu : 0u;
    susp_mask[1] = susp_lv != 0 ? 0x1Fu : 0x10u;
    susp_min = -susp_lv;
    susp_max = susp_lv;

    align_mask = susp_lv != 0 ? 0x1Fu : 0x10u;
    toe_min = -2 * susp_lv;
    toe_max = 2 * susp_lv;
    camber_min = -2 * susp_lv;
    camber_max = 0;

    // Gear limits (setting.md 3.1)
    for (int i = 0; i < 6; ++i) {
        const int32_t b = car.stock_gear[i];
        int32_t lo = b, hi = b;
        if (i < car.gear_count) {
            if (i == 0) hi = b + b / 8;
            else hi = b + (car.stock_gear[i - 1] - b) / 3;
            if (i == car.gear_count - 1) lo = b - b / 8;
            else lo = b + (car.stock_gear[i + 1] - b) / 3;
            if (lo > hi) std::swap(lo, hi);
        }
        gear_min[static_cast<size_t>(i)] = lo;
        gear_max[static_cast<size_t>(i)] = hi;
    }
    gear_min[6] = 2000;
    gear_max[6] = 8000;

    // Load all saved values from record
    for (int i = 0; i < 6; ++i) {
        const int32_t d = rec ? rec_s16(rec, 0x42 + 2 * static_cast<size_t>(i)) : 0;
        gear_saved[static_cast<size_t>(i)] = car.stock_gear[i] + d;
    }
    gear_saved[6] = car.stock_gear[6] + (rec ? rec_s16(rec, 0x40) : 0);
    gear_work = gear_saved;

    for (int i = 0; i < kTorqueRows; ++i) torque_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, 0x52 + static_cast<size_t>(i)) : 2;
    torque_work = torque_saved;
    for (int i = 0; i < kLsdRows; ++i) lsd_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, 0x54 + static_cast<size_t>(i)) : 2;
    lsd_work = lsd_saved;
    for (int i = 0; i < kSuspRows; ++i) susp_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kSuspOff[i]) : 0;
    susp_work = susp_saved;
    for (int i = 0; i < kAlignRows; ++i) align_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kAlignOff[i]) : 0;
    align_work = align_saved;
    for (int i = 0; i < kOthersRows; ++i) {
        if (i == 5) others_saved[static_cast<size_t>(i)] = rec ? (1 - std::clamp<int>(rec[0x68], 0, 1)) : 0;
        else others_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kOthersOff[i]) : 0;
    }
    others_work = others_saved;
    brake_front_saved = rec ? rec_s8(rec, 0x64) : 5;

    refresh_others_mask();
}

void Setting::refresh_others_mask() {
    if (is_rival) others_mask[0] = 0u;
    else if (is_special) others_mask[0] = 0x7u;
    else others_mask[0] = has_wing ? 0xFu : 0x7u;

    others_mask[1] = 1u;
    if (is_4wd && !is_rival && !is_special) {
        others_mask[1] |= 2u;
        if (others_work[5] == 0) others_mask[1] |= 4u;
    }

    others_mask[2] = is_rival ? 4u : 7u;
}

void Setting::load_page(Page p, const saveio::SaveData* save) {
    const uint8_t* rec = (save && save->usable()) ? save->car_record() : nullptr;
    switch (p) {
    case Page::kGear:
        for (int i = 0; i < 6; ++i) {
            const int32_t d = rec ? rec_s16(rec, 0x42 + 2 * static_cast<size_t>(i)) : 0;
            gear_saved[static_cast<size_t>(i)] = car.stock_gear[i] + d;
        }
        gear_saved[6] = car.stock_gear[6] + (rec ? rec_s16(rec, 0x40) : 0);
        gear_work = gear_saved;
        gear_row = gearbox_lv != 0 ? first_enabled(Page::kGear, 0) : 7;
        button = 0;
        break;
    case Page::kTorque:
        for (int i = 0; i < kTorqueRows; ++i) torque_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, 0x52 + static_cast<size_t>(i)) : 2;
        torque_work = torque_saved;
        torque_row = 0;
        button = 0;
        break;
    case Page::kLsd:
        for (int i = 0; i < kLsdRows; ++i) lsd_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, 0x54 + static_cast<size_t>(i)) : 2;
        lsd_work = lsd_saved;
        lsd_row = 0;
        button = 0;
        break;
    case Page::kSusp:
        for (int i = 0; i < kSuspRows; ++i) susp_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kSuspOff[i]) : 0;
        susp_work = susp_saved;
        window = susp_lv != 0 ? 0 : 1;
        scroll_prev = window;
        scroll_from = -1;
        susp_row[0] = 0;
        susp_row[1] = susp_lv != 0 ? 0 : 4;
        button = 0;
        break;
    case Page::kAlign:
        for (int i = 0; i < kAlignRows; ++i) align_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kAlignOff[i]) : 0;
        align_work = align_saved;
        align_row = 0;
        button = 0;
        break;
    case Page::kOthers:
        for (int i = 0; i < kOthersRows; ++i) {
            if (i == 5) others_saved[static_cast<size_t>(i)] = rec ? (1 - std::clamp<int>(rec[0x68], 0, 1)) : 0;
            else others_saved[static_cast<size_t>(i)] = rec ? rec_s8(rec, kOthersOff[i]) : 0;
        }
        others_work = others_saved;
        brake_front_saved = rec ? rec_s8(rec, 0x64) : 5;
        refresh_others_mask();
        window = is_rival ? 1 : 0;
        scroll_prev = window;
        scroll_from = -1;
        arrows_up_seen = false;
        others_row[0] = 0;
        others_row[1] = 0;
        others_row[2] = is_rival ? 2 : 0;
        button = 0;
        break;
    default:
        break;
    }
}

void Setting::write_page(Page p, saveio::SaveData* save) {
    if (!save || !save->usable()) return;
    switch (p) {
    case Page::kGear:
        if (gearbox_lv == 0) return;
        for (int i = 0; i < 6; ++i) {
            if (i < car.gear_count) write_s16(save, 0x42 + 2 * static_cast<size_t>(i), gear_work[static_cast<size_t>(i)] - car.stock_gear[i]);
        }
        write_s16(save, 0x40, gear_work[6] - car.stock_gear[6]);
        gear_saved = gear_work;
        ++written;
        break;
    case Page::kTorque:
        for (int i = 0; i < kTorqueRows; ++i) {
            if ((torque_mask & (1u << i)) != 0) save->set_car_byte(0x52 + static_cast<size_t>(i), static_cast<uint8_t>(static_cast<int8_t>(torque_work[static_cast<size_t>(i)])));
        }
        torque_saved = torque_work;
        ++written;
        break;
    case Page::kLsd:
        for (int i = 0; i < kLsdRows; ++i) {
            if ((lsd_mask & (1u << i)) != 0) save->set_car_byte(0x54 + static_cast<size_t>(i), static_cast<uint8_t>(static_cast<int8_t>(lsd_work[static_cast<size_t>(i)])));
        }
        lsd_saved = lsd_work;
        ++written;
        break;
    case Page::kSusp:
        if (susp_lv == 0) return;
        for (int i = 0; i < kSuspRows; ++i) save->set_car_byte(kSuspOff[i], static_cast<uint8_t>(static_cast<int8_t>(susp_work[static_cast<size_t>(i)])));
        susp_saved = susp_work;
        ++written;
        break;
    case Page::kAlign:
        if (susp_lv == 0) return;
        for (int i = 0; i < kAlignRows; ++i) save->set_car_byte(kAlignOff[i], static_cast<uint8_t>(static_cast<int8_t>(align_work[static_cast<size_t>(i)])));
        align_saved = align_work;
        ++written;
        break;
    case Page::kOthers:
        for (int i = 0; i < kOthersRows; ++i) {
            if (i == 5) {
                if ((others_mask[1] & 2u) != 0) save->set_car_byte(0x68, static_cast<uint8_t>(1 - others_work[5]));
            } else if (i == 6) {
                if ((others_mask[1] & 2u) != 0) save->set_car_byte(0x69, static_cast<uint8_t>(static_cast<int8_t>(others_work[6])));
            } else {
                const int w = i < 4 ? 0 : i < 7 ? 1 : 2;
                const int r = i < 4 ? i : i < 7 ? i - 4 : i - 7;
                if ((others_mask[w] & (1u << r)) != 0) save->set_car_byte(kOthersOff[i], static_cast<uint8_t>(static_cast<int8_t>(others_work[static_cast<size_t>(i)])));
            }
        }
        others_saved = others_work;
        brake_front_saved = others_saved[0];
        ++written;
        break;
    default:
        break;
    }
}

void Setting::apply_default(Page p) {
    switch (p) {
    case Page::kGear:
        for (int i = 0; i < kGearRows; ++i) {
            if (row_enabled(Page::kGear, 0, i)) gear_work[static_cast<size_t>(i)] = car.stock_gear[i];
        }
        break;
    case Page::kTorque:
        for (int i = 0; i < kTorqueRows; ++i) {
            if ((torque_mask & (1u << i)) != 0) torque_work[static_cast<size_t>(i)] = 2;
        }
        break;
    case Page::kLsd:
        for (int i = 0; i < kLsdRows; ++i) {
            if ((lsd_mask & (1u << i)) != 0) lsd_work[static_cast<size_t>(i)] = 2;
        }
        break;
    case Page::kSusp:
        for (int i = 0; i < kSuspRows; ++i) {
            const int w = i < 4 ? 0 : 1, r = i % 4;
            if ((susp_mask[w] & (1u << r)) != 0) susp_work[static_cast<size_t>(i)] = 0;
        }
        break;
    case Page::kAlign:
        for (int i = 0; i < kAlignRows; ++i) {
            if ((align_mask & (1u << i)) != 0) align_work[static_cast<size_t>(i)] = 0;
        }
        break;
    case Page::kOthers: {
        static constexpr int kDef[kOthersRows] = {5, 5, 0, 0, 0, 0, 10, 3, 7};
        const bool switch_was_on = (others_mask[1] & 2u) != 0 && others_work[5] == 0;
        for (int i = 0; i < kOthersRows; ++i) {
            if (i == 6) {
                if (switch_was_on) others_work[6] = kDef[6];
                continue;
            }
            const int w = i < 4 ? 0 : i < 7 ? 1 : 2;
            const int r = i < 4 ? i : i < 7 ? i - 4 : i - 7;
            if ((others_mask[w] & (1u << r)) != 0) others_work[static_cast<size_t>(i)] = kDef[i];
        }
        refresh_others_mask();
        break;
    }
    default:
        break;
    }
}

void Setting::open(int64_t from, const saveio::SaveData* save, const CarData& c) {
    *this = Setting{};
    first = back_from = from;
    car = c;
    init_from_save(save);
    page = Page::kIcons;
    prev = Page::kIcons;
    page_from = from;
    blink_from = arrow_from = steady_from();
    icon = (icon_mask == 8u) ? 3 : 0;
}

void Setting::turn(int64_t L, Page to) {
    next = to;
    page_out = L;
    edit = false;
}

void Setting::start_scroll(int64_t L, int to_window) {
    if (to_window == window) return;
    if (scroll_to == window) hint_kept = can_open_help();
    scroll_to = to_window;
    scroll_prev = window;
    scroll_dir = to_window > window ? 1 : -1;
    to_window = window + scroll_dir;
    if (page == Page::kOthers && window == 0 && to_window == 1) arrows_up_seen = false;
    if (page == Page::kOthers && window == 2 && to_window == 1) arrows_up_seen = true;
    window = to_window;
    scroll_from = L;
    blink_from = arrow_from = L + kScrollLen;
}

void Setting::update(int64_t L, const saveio::SaveData* save) {
    if (help_out >= 0 && L >= help_out + length_out(Page::kHelp)) {
        help_out = -1;
        page = help_from;
        blink_from = L;
        return;
    }
    if (page_out < 0 && scroll_to != window && L >= scroll_from + kScrollLen) start_scroll(scroll_from + kScrollLen, scroll_to);
    if (page_out < 0 || L < next_from()) return;
    const int64_t at = next_from();
    prev = page;
    page = next;
    page_out = -1;
    page_from = at;
    scroll_from = -1;
    edit = false;
    if (page != Page::kIcons && page != Page::kPower) load_page(page, save);
    scroll_to = window;
    blink_from = at + length_in(page);
    arrow_from = at + length_in(page);
}

bool Setting::on_buttons() const {
    switch (page) {
    case Page::kGear: return gear_row == 7;
    case Page::kTorque: return torque_row == 2;
    case Page::kLsd: return lsd_row == 2;
    case Page::kSusp: return window == 1 && susp_row[1] == 4;
    case Page::kAlign: return align_row == 4;
    case Page::kOthers: return window == 2 && others_row[2] == 2;
    default: return false;
    }
}

bool Setting::row_enabled(Page p, int w, int r) const {
    switch (p) {
    case Page::kGear:
        if (r == 7) return true;
        if (gearbox_lv == 0) return false;
        return (gear_mask & (1u << r)) != 0;
    case Page::kTorque:
        if (r == 2) return true;
        return (torque_mask & (1u << r)) != 0;
    case Page::kLsd:
        if (r == 2) return true;
        return (lsd_mask & (1u << r)) != 0;
    case Page::kSusp:
        if (w == 1 && r == 4) return true;
        return (susp_mask[w] & (1u << r)) != 0;
    case Page::kAlign:
        if (r == 4) return true;
        return (align_mask & (1u << r)) != 0;
    case Page::kOthers:
        if (w == 2 && r == 2) return true;
        return (others_mask[w] & (1u << r)) != 0;
    default:
        return false;
    }
}

int& Setting::cur_row() {
    switch (page) {
    case Page::kGear: return gear_row;
    case Page::kTorque: return torque_row;
    case Page::kLsd: return lsd_row;
    case Page::kSusp: return susp_row[window];
    case Page::kAlign: return align_row;
    case Page::kOthers: return others_row[window];
    default: return icon;
    }
}

int Setting::cur_row() const {
    switch (page) {
    case Page::kGear: return gear_row;
    case Page::kTorque: return torque_row;
    case Page::kLsd: return lsd_row;
    case Page::kSusp: return susp_row[window];
    case Page::kAlign: return align_row;
    case Page::kOthers: return others_row[window];
    default: return icon;
    }
}

int* Setting::edit_value_ptr() {
    switch (page) {
    case Page::kGear:
        if (gear_row >= 0 && gear_row < kGearRows) return &gear_work[static_cast<size_t>(gear_row)];
        return nullptr;
    case Page::kTorque:
        if (torque_row >= 0 && torque_row < kTorqueRows) return &torque_work[static_cast<size_t>(torque_row)];
        return nullptr;
    case Page::kLsd:
        if (lsd_row >= 0 && lsd_row < kLsdRows) return &lsd_work[static_cast<size_t>(lsd_row)];
        return nullptr;
    case Page::kSusp: {
        const int idx = window * 4 + susp_row[window];
        if (idx >= 0 && idx < kSuspRows) return &susp_work[static_cast<size_t>(idx)];
        return nullptr;
    }
    case Page::kAlign:
        if (align_row >= 0 && align_row < kAlignRows) return &align_work[static_cast<size_t>(align_row)];
        return nullptr;
    case Page::kOthers: {
        const int base = window == 0 ? 0 : window == 1 ? 4 : 7;
        const int idx = base + others_row[window];
        if (idx >= 0 && idx < kOthersRows) return &others_work[static_cast<size_t>(idx)];
        return nullptr;
    }
    default:
        return nullptr;
    }
}

void Setting::edit_limits(int& lo, int& hi) const {
    lo = hi = 0;
    switch (page) {
    case Page::kGear:
        if (gear_row >= 0 && gear_row < kGearRows) {
            lo = gear_min[static_cast<size_t>(gear_row)];
            hi = gear_max[static_cast<size_t>(gear_row)];
        }
        break;
    case Page::kTorque:
    case Page::kLsd:
        lo = lsd_min;
        hi = lsd_max;
        break;
    case Page::kSusp:
        lo = susp_min;
        hi = susp_max;
        break;
    case Page::kAlign:
        if (align_row < 2) { lo = toe_min; hi = toe_max; }
        else { lo = camber_min; hi = camber_max; }
        break;
    case Page::kOthers: {
        const int base = window == 0 ? 0 : window == 1 ? 4 : 7;
        const int idx = base + others_row[window];
        if (idx == 0 || idx == 1 || idx == 3 || idx == 7 || idx == 8) { lo = 0; hi = 10; }
        else if (idx == 2 || idx == 4) { lo = -5; hi = 5; }
        else if (idx == 5) { lo = 0; hi = 1; }
        else if (idx == 6) { lo = 0; hi = 20; }
        break;
    }
    default:
        break;
    }
}

int Setting::first_enabled(Page p, int w) const {
    if (p == Page::kGear) {
        for (int r = 0; r < 7; ++r) if (row_enabled(p, 0, r)) return r;
        return 7;
    }
    if (p == Page::kSusp) {
        const int n = w == 0 ? 4 : 5;
        for (int r = 0; r < n; ++r) if (row_enabled(p, w, r)) return r;
        return -1;
    }
    if (p == Page::kOthers) {
        const int n = w == 0 ? 4 : 3;
        for (int r = 0; r < n; ++r) {
            if (row_enabled(p, w, r) || row_grey(w, r)) return r;
        }
        return -1;
    }
    return 0;
}

int Setting::last_enabled(Page p, int w) const {
    if (p == Page::kSusp) {
        const int n = w == 0 ? 4 : 5;
        for (int r = n - 1; r >= 0; --r) if (row_enabled(p, w, r)) return r;
        return -1;
    }
    if (p == Page::kOthers) {
        const int n = w == 0 ? 4 : 3;
        for (int r = n - 1; r >= 0; --r) {
            if (row_enabled(p, w, r) || row_grey(w, r)) return r;
        }
        return -1;
    }
    return 0;
}

bool Setting::move_window_cursor(int64_t L, int dir) {
    const bool is_susp = page == Page::kSusp;
    const int max_w = is_susp ? 1 : 2;
    const int min_w = (!is_susp && is_rival) ? 1 : 0;
    auto can_visit = [&](int w, int r) {
        return row_enabled(page, w, r) || row_grey(w, r);
    };
    const int cur_n = is_susp ? (window == 0 ? 4 : 5) : (window == 0 ? 4 : 3);
    int r = cur_row() + dir;
    while (r >= 0 && r < cur_n) {
        if (can_visit(window, r)) {
            cur_row() = r;
            blink_from = L;
            arrow_from = L;
            return true;
        }
        r += dir;
    }
    // Cross window boundary
    for (int w = window + dir; w >= min_w && w <= max_w; w += dir) {
        const int target = dir > 0 ? first_enabled(page, w) : last_enabled(page, w);
        if (target >= 0) {
            start_scroll(L, w);
            cur_row() = target;
            return true;
        }
    }
    return false;
}

Setting::Event Setting::handle_button_row(int64_t L, int lr, bool ok, bool cancel, saveio::SaveData* save) {
    if (lr != 0) {
        const int nb = button + lr;
        if (nb < 0 || nb > 2) return Event::kBlocked;
        button = nb;
        blink_from = L;
        return Event::kMove;
    }
    if (ok) {
        if (button == 2) {
            apply_default(page);
            return Event::kOk;
        }
        if (button == 0) write_page(page, save);
        const Page back = (page == Page::kGear || page == Page::kTorque || page == Page::kLsd) ? Page::kPower : Page::kIcons;
        turn(L, back);
        return button == 0 ? Event::kOk : Event::kCancel;
    }
    if (cancel) {
        if (button != 1) {
            button = 1;
            blink_from = L;
        }
        return Event::kCancel;
    }
    return Event::kNone;
}

Setting::Event Setting::handle_cancel_to_buttons(int64_t L) {
    button = 1;
    switch (page) {
    case Page::kGear: gear_row = 7; break;
    case Page::kTorque: torque_row = 2; break;
    case Page::kLsd: lsd_row = 2; break;
    case Page::kAlign: align_row = 4; break;
    case Page::kSusp:
        if (window != 1) start_scroll(L, 1);
        susp_row[1] = 4;
        break;
    case Page::kOthers:
        if (window != 2) start_scroll(L, 2);
        others_row[2] = 2;
        break;
    default: break;
    }
    if (!scrolling(L)) blink_from = arrow_from = L;
    return Event::kCancel;
}

// OTHERS rows the cursor can stand on though they cannot be changed: the wing row without a wing, the share row with the switch OFF.
bool Setting::row_grey(int w, int r) const {
    if (page != Page::kOthers) return false;
    return (w == 0 && r == 3 && !is_rival) || (w == 1 && r == 2 && (others_mask[1] & 2u) != 0);
}

bool Setting::can_open_help() const {
    if (page == Page::kIcons || page == Page::kPower || page == Page::kHelp) return false;
    return !edit && !on_buttons();
}

uint32_t Setting::help_title_msg() const {
    const Page p = page == Page::kHelp ? help_from : page;
    switch (p) {
    case Page::kGear: return 0xB54;
    case Page::kTorque: return 0xB55;
    case Page::kLsd: return 0xB56;
    case Page::kSusp: {
        const int r = window * 4 + susp_row[window];
        return 0xB66u + static_cast<uint32_t>(r / 2);
    }
    case Page::kAlign: return align_row < 2 ? 0xB6Cu : 0xB6Du;
    case Page::kOthers: {
        const int idx = (window == 0 ? 0 : window == 1 ? 4 : 7) + others_row[window];
        if (idx <= 1) return 0xB76;
        if (idx == 2) return 0xB77;
        if (idx == 3) return 0xB78;
        if (idx == 4) return 0xB79;
        if (idx == 5 || idx == 6) return 0xB7B;
        if (idx == 7) return 0xB7C;
        return 0xB7D;
    }
    default: return 0;
    }
}

uint32_t Setting::help_part_msg() const {
    const Page p = page == Page::kHelp ? help_from : page;
    switch (p) {
    case Page::kGear: return gearbox_lv == 0 ? 0x207u : 0u;
    case Page::kTorque:
    case Page::kLsd:
        if (lsd_lv == 0) return lsd_type == 0 ? 0x213u : lsd_type == 1 ? 0x217u : 0x21Bu;
        return 0;
    case Page::kSusp:
    case Page::kAlign: return susp_lv == 0 ? 0x21Fu : 0u;
    case Page::kOthers: {
        const int idx = (window == 0 ? 0 : window == 1 ? 4 : 7) + others_row[window];
        if (idx == 3 && !has_wing && !is_special && !is_rival) return 0x260u;
        return 0;
    }
    default: return 0;
    }
}

uint32_t Setting::help_body_msg() const {
    const Page p = page == Page::kHelp ? help_from : page;
    switch (p) {
    case Page::kGear: return 0xB94;
    case Page::kTorque: return torque_row == 0 ? 0xB95u : 0xB96u;
    case Page::kLsd: return lsd_row == 0 ? 0xB97u : 0xB98u;
    case Page::kSusp: {
        const int r = window * 4 + susp_row[window];
        return 0xB9Bu + static_cast<uint32_t>(r / 2);
    }
    case Page::kAlign: return align_row < 2 ? 0xB9Fu : 0xBA0u;
    case Page::kOthers: {
        const int idx = (window == 0 ? 0 : window == 1 ? 4 : 7) + others_row[window];
        if (idx <= 1) return 0xBA1;
        if (idx == 2) return 0xBA2;
        if (idx == 3) return has_wing ? 0xBA3u : 0xBB0u;
        if (idx == 4) return 0xBA4;
        if (idx == 5 || idx == 6) return is_4wd ? 0xBA5u : 0xBAFu;
        if (idx == 7) return 0xBA6;
        return 0xBA7;
    }
    default: return 0;
    }
}

uint32_t Setting::help_bar_msg() const {
    switch (page) {
    case Page::kIcons: return 0xB50u + static_cast<uint32_t>(icon);
    case Page::kPower: return 0xB57u + static_cast<uint32_t>(power_row);
    case Page::kGear:
        return on_buttons() ? 0xB63u + static_cast<uint32_t>(button) : 0xB93u;
    case Page::kTorque:
        return on_buttons() ? 0xB63u + static_cast<uint32_t>(button) : 0xB58u;
    case Page::kLsd:
        return on_buttons() ? 0xB63u + static_cast<uint32_t>(button) : 0xB59u;
    case Page::kSusp:
        if (on_buttons()) return 0xB63u + static_cast<uint32_t>(button);
        return 0xB5Au + static_cast<uint32_t>((window * 4 + susp_row[window]) / 2);
    case Page::kAlign:
        if (on_buttons()) return 0xB63u + static_cast<uint32_t>(button);
        return align_row < 2 ? 0xB5Eu : 0xB5Fu;
    case Page::kOthers: {
        if (on_buttons()) return 0xB63u + static_cast<uint32_t>(button);
        const int idx = (window == 0 ? 0 : window == 1 ? 4 : 7) + others_row[window];
        if (idx <= 1) return 0xB7E;
        if (idx == 2) return 0xB7F;
        if (idx == 3) return 0xB80;
        if (idx == 4) return 0xB81;
        if (idx == 5 || idx == 6) return 0xB82;
        if (idx == 7) return 0xB83;
        return 0xB84;
    }
    case Page::kHelp:
        return 0;
    }
    return 0;
}

Setting::Event Setting::tick(int64_t L, uint16_t edges, saveio::SaveData* save) {
    if (!steady(L) || leave >= 0) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle);
    const bool cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const bool r1 = pressed(pad::kR1);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    const int ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;

    if (page == Page::kHelp) {
        if (ok || cancel) {
            help_out = L;
            return ok ? Event::kOk : Event::kCancel;
        }
        return Event::kNone;
    }

    if (page == Page::kIcons) {
        if (cancel) {
            leave = L;
            return Event::kLeave;
        }
        if (ok) {
            if ((icon_mask & (1u << icon)) == 0) return Event::kBlocked;
            static constexpr Page kTargets[4] = {Page::kPower, Page::kSusp, Page::kAlign, Page::kOthers};
            turn(L, kTargets[icon]);
            return Event::kOk;
        }
        if (lr != 0) {
            int next_i = icon;
            for (int k = 0; k < kIconsCount; ++k) {
                next_i = (next_i + lr + kIconsCount) % kIconsCount;
                if ((icon_mask & (1u << next_i)) != 0) break;
            }
            if (next_i == icon) return Event::kBlocked;
            icon = next_i;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    if (page == Page::kPower) {
        if (cancel) {
            turn(L, Page::kIcons);
            return Event::kCancel;
        }
        if (ok) {
            static constexpr Page kTargets[3] = {Page::kGear, Page::kTorque, Page::kLsd};
            turn(L, kTargets[power_row]);
            return Event::kOk;
        }
        if (ud != 0) {
            power_row = (power_row + ud + kPowerCount) % kPowerCount;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }

    // Value editing
    if (edit) {
        int* vp = edit_value_ptr();
        if (!vp) { edit = false; return Event::kNone; }
        int lo = 0, hi = 0;
        edit_limits(lo, hi);
        if (ok) {
            edit = false;
            if (page == Page::kOthers && window == 1 && others_row[1] == 1) refresh_others_mask();
            blink_from = L;
            return Event::kOk;
        }
        if (cancel) {
            *vp = old_value;
            edit = false;
            if (page == Page::kOthers && window == 1 && others_row[1] == 1) refresh_others_mask();
            blink_from = L;
            return Event::kCancel;
        }
        if (page == Page::kGear) {
            for (const GearStepKey& k : kGearStepKeys) {
                if (pressed(k.bit)) {
                    if (k.delta < 0 && *vp <= lo) return Event::kBlocked;
                    if (k.delta > 0 && *vp >= hi) return Event::kBlocked;
                    *vp = std::clamp(*vp + k.delta, lo, hi);
                    return Event::kMove;
                }
            }
        }
        if (lr != 0) {
            const int step = page == Page::kGear ? std::max(1, (hi - lo) >> 4) : 1;
            if (lr < 0 && *vp <= lo) return Event::kBlocked;
            if (lr > 0 && *vp >= hi) return Event::kBlocked;
            *vp = std::clamp(*vp + lr * step, lo, hi);
            if (page == Page::kOthers && window == 1 && others_row[1] == 1) refresh_others_mask();
            return Event::kMove;
        }
        return Event::kNone;
    }

    // R1 help overlay on a value row
    if (r1 && can_open_help()) {
        help_from = page;
        page = Page::kHelp;
        page_from = L;
        help_in = L;
        help_out = -1;
        return Event::kOk;
    }

    // Button row
    if (on_buttons()) {
        if (ud < 0) {
            if (page == Page::kGear) {
                for (int r = 6; r >= 0; --r) {
                    if (row_enabled(Page::kGear, 0, r)) {
                        gear_row = r;
                        blink_from = L;
                        return Event::kMove;
                    }
                }
                return Event::kBlocked;
            }
            if (page == Page::kSusp || page == Page::kOthers) {
                if (!move_window_cursor(L, -1)) return Event::kBlocked;
                return Event::kMove;
            }
            cur_row() -= 1;
            blink_from = L;
            return Event::kMove;
        }
        if (ud > 0) return Event::kBlocked;
        return handle_button_row(L, lr, ok, cancel, save);
    }

    // Value row navigation
    if (cancel) return handle_cancel_to_buttons(L);
    if (ok) {
        const bool enabled = row_enabled(page, window, cur_row());
        if (!enabled) return Event::kBlocked;
        int* vp = edit_value_ptr();
        if (!vp) return Event::kBlocked;
        old_value = *vp;
        edit = true;
        blink_from = L;
        arrow_from = L;
        return Event::kOk;
    }

    if (ud != 0) {
        if (page == Page::kGear) {
            int r = gear_row + ud;
            while (r >= 0 && r <= 7) {
                if (row_enabled(Page::kGear, 0, r)) {
                    gear_row = r;
                    blink_from = L;
                    return Event::kMove;
                }
                r += ud;
            }
            return Event::kBlocked;
        }
        if (page == Page::kSusp || page == Page::kOthers) {
            if (!move_window_cursor(L, ud)) return Event::kBlocked;
            return Event::kMove;
        }
        // TORQUE, LSD, ALIGNMENT: clamped (no wrap, no mask skip)
        const int max_r = page == Page::kAlign ? 4 : 2;
        const int nr = cur_row() + ud;
        if (nr < 0 || nr > max_r) return Event::kBlocked;
        cur_row() = nr;
        blink_from = L;
        return Event::kMove;
    }

    return Event::kNone;
}

}  // namespace setting
