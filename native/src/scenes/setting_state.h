#pragma once
// SETTING (screen 0x26, native/docs/scenes/setting.md): state machine and car data computed from the 0xD8-byte car record,
// installed part levels and car DB record. Opened from TUNE UP row 0; writes to the save in memory only on OK buttons.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

#include "formats/save_data.h"
#include "scenes/load_waits.h"
#include "vfs/file_source.h"

namespace setting {

constexpr int64_t kFadeOut = 40;
constexpr int64_t kFadeInLen = 20;
constexpr int64_t kScrollLen = 12;   // window scroll for SUSPENSION / OTHERS
constexpr int64_t kFirstExtra = 13;  // the icons of the first picture wait this much longer for the cursor
inline int64_t setting_back_delay() { return kFadeOut + load_waits::frames(27, 1); }   // from CANCEL to the first picture of TUNE UP
inline int64_t setting_first_delay() { return kFadeOut + load_waits::frames(35, 1); }

struct CarData {
    bool valid = false;
    uint8_t drive_type = 0;      // DB+0x2F6: 0 FF, 1 FR, 2 MR, 3 RR, 4 4WD
    int32_t layout = 0;          // DB+0x164: 0 front, 1 rear, 3 4WD
    uint8_t car_class = 0;       // DB+0x2E0: 2 = special car
    int gear_count = 0;          // rec+0x170 (clamped 1..6)
    int32_t stock_gear[7] = {};  // thousandths: [0..5] gears 1..6, [6] final (rec+0x184+4*g, rec+0x174)
    float redline_rpm = 0.0f;    // rec+0x324
    float tyre_radius = 0.0f;    // driven tyre radius (layout 0 = front 0xBD4+0x2C, else rear 0x1360+0x2C)
};

bool read_car(const IFileSource& game, const saveio::SaveData& save, CarData& out, std::string& err);

// Top speed of a gear in km/h, truncated. Single function so the formula can be tuned if needed.
int gear_speed_kmh(float radius, float redline_rpm, int32_t ratio_milli, int32_t final_milli);

struct Setting {
    enum class Page { kIcons, kPower, kGear, kTorque, kLsd, kSusp, kAlign, kOthers, kHelp };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };

    static constexpr int kIconsCount = 4;
    static constexpr int kPowerCount = 3;
    static constexpr int kGearRows = 7;     // 0..5 gears 1..6, 6 final; button row is 7
    static constexpr int kTorqueRows = 2;   // F, R; button row is 2
    static constexpr int kLsdRows = 2;      // F, R; button row is 2
    static constexpr int kSuspRows = 8;     // 0..3 window 0, 4..7 window 1; button row is 4 in window 1
    static constexpr int kAlignRows = 4;    // 0..3; button row is 4
    static constexpr int kOthersRows = 9;   // 0..3 window 0, 4..6 window 1, 7..8 window 2; button row is 2 in window 2

    void open(int64_t from, const saveio::SaveData* save, const CarData& car);
    void update(int64_t L, const saveio::SaveData* save);
    Event tick(int64_t L, uint16_t edges, saveio::SaveData* save);

    int64_t length_in(Page p) const;
    int64_t length_out(Page p) const;
    int64_t length_in() const { return length_in(page); }
    int64_t length_out() const { return length_out(page); }
    int64_t next_from() const { return page_out + length_out() + 1; }
    int64_t steady_from() const;
    bool scrolling(int64_t L) const { return scroll_from >= 0 && (scroll_to != window || L < scroll_from + kScrollLen); }
    bool steady(int64_t L) const;
    bool active(int64_t L) const { return L >= first && (leave < 0 || L < leave + kFadeOut); }

    bool on_buttons() const;
    bool row_enabled(Page p, int w, int r) const;
    bool row_grey(int w, int r) const;
    bool can_open_help() const;
    uint32_t help_title_msg() const;
    uint32_t help_body_msg() const;
    uint32_t help_part_msg() const;   // non-zero when body uses "part needed" template 0xBA8 + part + 0xBA9 (or 0xBB0 wing)
    uint32_t help_bar_msg() const;

    // Timing and page state
    int64_t first = 0;
    Page page = Page::kIcons, next = Page::kIcons, prev = Page::kIcons;
    Page help_from = Page::kIcons;
    int64_t page_from = 0, page_out = -1;
    int64_t help_out = -1, help_in = -1;
    int64_t back_from = 0;
    int64_t leave = -1;
    int64_t blink_from = 0;
    int64_t arrow_from = 0;
    bool arrows_up_seen = false;   // OTHERS window 1: p0 up arrow keeps its last state (hidden from 0, shown from 2)

    // Window scroll state (SUSPENSION 0..1, OTHERS 0..2)
    int window = 0;
    int scroll_prev = 0;
    int64_t scroll_from = -1;
    int scroll_to = 0;             // CANCEL in the first window of OTHERS scrolls twice
    bool hint_kept = false;        // R1 HELP stays until the end of the scroll
    int scroll_dir = 0;

    // Edit state and cursors
    bool edit = false;
    int old_value = 0;
    int icon = 0;          // 0..3
    int power_row = 0;     // 0..2
    int gear_row = 0;      // 0..7 (7 = buttons)
    int torque_row = 0;    // 0..2 (2 = buttons)
    int lsd_row = 0;       // 0..2 (2 = buttons)
    int susp_row[2] = {0, 0};     // window 0: 0..3, window 1: 0..4 (4 = buttons)
    int align_row = 0;     // 0..4 (4 = buttons)
    int others_row[3] = {0, 0, 0}; // window 0: 0..3, window 1: 0..2, window 2: 0..2 (2 = buttons)
    int button = 0;        // 0 OK, 1 CANCEL, 2 DEFAULT

    // Car flags & masks
    CarData car{};
    bool is_rival = false;
    bool is_special = false;
    bool is_4wd = false;
    bool has_wing = false;
    int gearbox_lv = 0;
    int lsd_type = 0;
    int lsd_lv = 0;
    int susp_lv = 0;
    uint32_t icon_mask = 0xF;
    uint32_t gear_mask = 0x80;    // bit 0..5 gears, bit 6 final, bit 7 buttons (for drawing: 0xFF or 0x80)
    uint32_t torque_mask = 4;     // bit 0 F, bit 1 R, bit 2 buttons
    uint32_t lsd_mask = 4;        // bit 0 F, bit 1 R, bit 2 buttons
    uint32_t susp_mask[2] = {0, 0x10};   // win 0: bits 0..3, win 1: bits 0..3 + bit 4 buttons
    uint32_t align_mask = 0x10;          // bits 0..3 + bit 4 buttons
    uint32_t others_mask[3] = {0, 1, 4}; // win 0: 0..3, win 1: 0..2, win 2: 0..1 + bit 2 buttons

    // Work values and saved values (from record)
    std::array<int32_t, kGearRows> gear_work{}, gear_saved{};
    std::array<int32_t, kGearRows> gear_min{}, gear_max{};
    std::array<int, kTorqueRows> torque_work{}, torque_saved{};
    std::array<int, kLsdRows> lsd_work{}, lsd_saved{};
    int lsd_min = 2, lsd_max = 2;
    std::array<int, kSuspRows> susp_work{}, susp_saved{};
    int susp_min = 0, susp_max = 0;
    std::array<int, kAlignRows> align_work{}, align_saved{};
    int toe_min = 0, toe_max = 0, camber_min = 0, camber_max = 0;
    std::array<int, kOthersRows> others_work{}, others_saved{};
    int brake_front_saved = 5;   // kept separately (setting.md 6.9 notes p66 reads +0x64)

    int written = 0;       // incremented whenever OK writes values back to the save record

private:
    void init_from_save(const saveio::SaveData* save);
    void refresh_others_mask();
    void load_page(Page p, const saveio::SaveData* save);
    void write_page(Page p, saveio::SaveData* save);
    void apply_default(Page p);
    void turn(int64_t L, Page to);
    void start_scroll(int64_t L, int to_window);
    int& cur_row();
    int cur_row() const;
    int* edit_value_ptr();
    void edit_limits(int& lo, int& hi) const;
    int first_enabled(Page p, int w) const;
    int last_enabled(Page p, int w) const;
    bool move_window_cursor(int64_t L, int dir);
    Event handle_button_row(int64_t L, int lr, bool ok, bool cancel, saveio::SaveData* save);
    Event handle_cancel_to_buttons(int64_t L);
};

// The picture is kDisplayLag labels behind the input: keep states of the last labels.
struct SettingLog {
    std::array<Setting, 16> log{};
    int64_t logged = -1;
    void keep(int64_t L, const Setting& now) {
        for (int64_t l = std::max(logged + 1, L - 15); l <= L; ++l) log[static_cast<size_t>(l & 15)] = now;
        logged = L;
    }
    const Setting& at(int64_t L) const { return log[static_cast<size_t>(std::clamp(L, logged - 15, logged) & 15)]; }
};

}  // namespace setting
