#pragma once
// RIVAL INFO (screen 0x24, info_screens.md 6): the list of the 357 rivals with its sort menu, the page of one rival with the car on
// the turntable, and the profile over it. All labels as in garage_state.h.
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "formats/save_data.h"
#include "game/car_tuning.h"
#include "scenes/list_view.h"
#include "vfs/file_source.h"

namespace garage {

// The rivals of the disc (TOC 3101) with what the lists need of the car DB, and their progress in the save.
class RivalTable {
public:
    static constexpr int kCount = 357;
    static constexpr int kSortCourses = 11;    // entries 0..10 of the sort menu are the courses
    enum Sort { kBeaten = 11, kNotBeaten, kByName, kByTeam, kByHonor, kByNumber, kSorts };
    using Order = std::vector<uint16_t>;

    struct Rival {
        int battle = 0;        // kind of the battle
        bool uphill = false;   // bit 29 of the flags: message 0x335 + 1
        int course = 0;
        int car = 0;           // car DB id
        int team = -1;         // -1 = none
        int mark = 0;
    };
    struct BattleParams {
        uint32_t battle_kind = 0;   // rival+0x30
        uint32_t ability = 0;       // rival+0x180
        float speed_dry = 0.0f;     // rival+0x10 (time 0 or 3)
        float speed_wet = 0.0f;     // rival+0x14 (other weather/time)
        uint16_t start_pos[2] = {}; // rival+0x2C, +0x2E
        bool uphill = false;        // rival+0x34 bit 29
        int course = 0;             // rival+0x48
        int32_t limit[2] = {};      // rival+0x18, +0x1C (easier): time of kinds 1 and 2 in 1/60 s
        int32_t points[2] = {};     // rival+0x20, +0x24 (easier): points of kind 1
    };
    struct CarFacts {
        uint8_t drive_class = 0, turbo = 0, maker = 0, secret = 0;
    };

    bool load(const IFileSource& game, std::string& err);
    static uint32_t course_name_message(int course);
    const Rival& rival(int id) const { return rivals_[static_cast<size_t>(id)]; }
    BattleParams battle_params(int id) const;
    const uint8_t* raw_row(int id) const;   // raw 0x184-byte TOC 3101 record, null if out of range
    const CarFacts& car(int id) const { return cars_[static_cast<size_t>(id)]; }
    // The car of a rival as a car record of the save (FUN_003273F0).
    std::array<uint8_t, game::kSaveCarBytes> record(int id) const;

    // FUN_0032BCC0 with the orders of FUN_0032BC30 / 0032BF00: sorts what is there already, as the original does.
    void sort(Order& order, int by, const saveio::SaveData& s) const;
    static Order by_number();
    static uint32_t enabled_sorts(const saveio::SaveData& s);

    static int losses(const saveio::SaveData& s, int id) { return s.s16(row(id)); }
    static int wins(const saveio::SaveData& s, int id) { return s.s16(row(id) + 2); }
    static int status(const saveio::SaveData& s, int id) { return s.u8(row(id) + 4); }
    // FUN_0020CBD0: a rival of the marks 9 .. 11 can be met now and is not beaten yet; HOME then plays another song.
    bool rival_waits(const saveio::SaveData& s) const;
    static bool known(const saveio::SaveData& s, int id) { return status(s, id) >= 2; }

private:
    static size_t row(int id) { return 0x49CC + 6 * static_cast<size_t>(id); }
    int compare_names(int car_a, int car_b) const;
    std::vector<Rival> rivals_;
    std::vector<CarFacts> cars_;
    std::vector<uint8_t> rows_;
    std::vector<uint16_t> names_;       // the names of the cars, one after the other with their end codes
    std::vector<size_t> name_at_;
    std::array<uint8_t, 32> maker_rank_{};
};

struct RivalInfo {
    enum class Page { kList, kSort, kRival, kProfile, kQuestion, kDone, kCourse, kType, kAssist };   // the last three only in the RIVAL BATTLE
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave, kRace };
    static constexpr int kLines = 9, kSortLines = 7;
    static constexpr int64_t kListIn = 36, kListOut = 14, kSortIn = 32, kSortOut = 24, kRivalIn = 20, kRivalOut = 10, kProfileIn = 20,
                             kProfileOut = 24, kTurn = 20;
    static constexpr int64_t kAskIn = 26, kAskOut = 24, kNoticeIn = 17, kNoticeOut = 15;   // 19307 seq 0xA/0xB, 19306 seq 0x8/0x9
    static constexpr int64_t kGap = 2;     // labels between the end of one page and the first of the next
    static constexpr int64_t kSwap = 10;   // of a turn: the texts change, the next car is asked for
    static constexpr int64_t kProfileDelay = 2;   // labels between OK and the first of the profile
    static constexpr int kTextLines = 4;   // of the profile

    static constexpr int64_t kCourseIn = 45, kCourseOut = 20, kTypeIn = 30, kTypeOut = 20;   // rival_battle.md 2 and 3

    void open(int64_t first, const RivalTable* rivals, saveio::SaveData* save);
    void back_to_list(int64_t first);   // from the race: cursor, scroll and order are kept
    // `edges` as from PadRepeat; `text_lines(id)` = lines of the profile of a rival.
    template <class Lines>
    Event tick(int64_t L, uint16_t edges, Lines&& text_lines) {
        const Page before_page = page;
        const Event e = act(L, edges);
        if (page == Page::kProfile && before_page != Page::kProfile) steps = std::max(text_lines(id()) - kTextLines + 1, 0);
        return e;
    }
    // The page change that is due at label L (call before drawing and before the input).
    void update(int64_t L);

    bool popup() const { return page == Page::kQuestion || page == Page::kDone; }
    int64_t length_in() const { return still ? 0 : page == Page::kList ? kListIn : page == Page::kSort ? kSortIn : page == Page::kRival ? kRivalIn : page == Page::kCourse ? kCourseIn : page == Page::kType ? kTypeIn : kProfileIn; }
    int64_t length_out() const;
    int64_t next_from() const { return page_out + length_out() + (fading() ? 1 : kGap); }
    bool open_at(int64_t L) const {
        if (page == Page::kQuestion || page == Page::kAssist) return dlg_out < 0 && L >= dlg_from + kAskIn;
        if (page == Page::kDone) return dlg_out < 0 && L >= dlg_from + kNoticeIn;
        return page_out < 0 && L > page_from + length_in();
    }
    bool turning(int64_t L) const { return turn >= 0 && L <= turn + kTurn + 1; }
    bool fading() const { return page == Page::kSort && page_out >= 0 && next == Page::kList && sorted; }

    int id() const { return (*order)[static_cast<size_t>(list.cursor)]; }
    // The rival whose texts are shown.
    int shown(int64_t L) const { return turn >= 0 && L < turn + kSwap ? before : id(); }
    bool car_page() const { return page == Page::kRival || page == Page::kProfile || popup(); }

    Page page = Page::kList, next = Page::kList, dlg_next = Page::kDone;
    int64_t page_from = 0;     // first label of the page
    int64_t page_out = -1;     // press that leaves it for `next`
    int64_t fade_from = 0;     // start of the last fade from black
    bool still = false;        // the page was under the one before: it is there without its entry animation
    bool sorted = false;       // the sort menu was left by OK
    ListView list, sorts;
    int sort_line = 0;         // line of the sort menu as its rows are drawn when it has been left (dc of the original)
    int by = RivalTable::kByNumber, by_next = 0;
    uint32_t enabled = 0;
    std::shared_ptr<const RivalTable::Order> order;
    int64_t arrows = 0;
    int64_t turn = -1;         // press of LEFT or RIGHT on the page of a rival
    int turn_dir = 0;
    int before = 0;            // the rival before the turn
    int text = 0, steps = 0;   // first line of the profile that is shown, and the number of such positions
    int ask = 0;               // 0 = YES, 1 = NO
    int64_t dlg_from = -1, dlg_out = -1, blink_from = 0;

    // RIVAL BATTLE of KAIDO THEATER (rival_battle.md)
    bool theater = false;
    bool from_course = false;  // the profile comes in together with the page of the rival
    int row = 0, dir = 0, weather = 0, night = 0, type = 0;   // type: 0 SP, 1 FL, 2 LF
    int64_t name_from = 0;     // the name of the course came in
    bool only_day() const;     // the circuits have neither weather nor night
    int course() const;        // of the rival, number of the table of the rivals
    bool battle_page() const { return page == Page::kCourse || page == Page::kType || page == Page::kAssist; }
    bool to_course() const { return page == Page::kQuestion && dlg_out >= 0 && dlg_next == Page::kCourse; }

private:
    Event act(int64_t L, uint16_t edges);
    void go(int64_t L, Page to);
    const RivalTable* rivals_ = nullptr;
    saveio::SaveData* save_ = nullptr;
};

}  // namespace garage
