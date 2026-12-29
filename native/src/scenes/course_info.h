#pragma once
// COURSE INFO (screen 0x04, info_screens.md 5): LONG or SHORT COURSE, the course, the direction, and the map of the course by section with
// its CA areas. All labels as in garage_state.h.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "scenes/course_map.h"
#include "scenes/load_waits.h"
#include "vfs/file_source.h"

namespace garage {

struct CourseInfo {
    enum class Page { kTiles, kList, kDirection, kMap, kCaMap, kGymkhana };
    enum class Event { kNone, kMove, kBlocked, kOk, kCancel, kLeave };
    static constexpr int kLong = 11, kCourses = 19, kSections = 10;
    static constexpr int64_t kFade = 40, kGap = 2;
    static constexpr int64_t kListMove = 11, kSectionMove = 11;

    // `courses` = the open courses (save): bits 0..10 LONG, 11..18 SHORT.
    void open(int64_t first, uint32_t courses);
    // From the parking area (FUN_0024A640, previous screen 9): only the map of the race against the rival, from point `from` to `to`.
    void open_battle(int64_t first, int list, int from, int to, bool ca);
    // From the GYMKHANA pages (previous screen 2): only the plan of the level (0..9).
    void open_gymkhana(int64_t first, int level);
    // `edges` as from PadRepeat.
    Event tick(int64_t L, uint16_t edges);
    void update(int64_t L);

    bool map() const { return page == Page::kMap || page == Page::kCaMap; }
    bool is_short() const { return tile == 1; }
    bool short_open() const { return (open_courses >> kLong) != 0; }
    bool single() const { return is_short() && next_course(1) == course; }
    static bool tab_change(Page a, Page b) { return a != b && (a == Page::kMap || a == Page::kCaMap) && (b == Page::kMap || b == Page::kCaMap); }
    // The page goes with a black fade.
    static bool fades(Page from, Page to) {
        return !tab_change(from, to) && !(from == Page::kList && to == Page::kDirection) && !(from == Page::kDirection && to == Page::kList);
    }
    int64_t entry() const;                                    // length of the entry animation
    int64_t input_from() const { return page_from + entry() + 1; }
    int64_t next_from() const;                                // first label of the page that comes
    bool ready(int64_t L) const { return page_out < 0 && L >= input_from(); }
    bool black(int64_t L) const { return page_out >= 0 && fades(page, next) && L >= page_out + kFade; }
    // The film shows (or gets ready) behind the page.
    bool film(int64_t L) const;
    int64_t film_from() const { return page == Page::kList || page == Page::kDirection ? back_from : next_from(); }
    // The map comes out of its cover from this label on.
    int64_t map_from() const { return page_from + load_waits::frames(tab_change(before, page) ? 32 : battle ? 2 : 20); }
    int shown_section(int64_t L) const { return section_step != 0 && L < section_move + kSectionMove ? section_before : section; }
    int start() const { return battle ? from_point : dir != 0 ? 0 : is_short() ? 1 : 9; }
    int goal() const { return battle ? to_point : dir == 0 ? 0 : is_short() ? 1 : 9; }

    Page page = Page::kTiles, before = Page::kTiles, next = Page::kTiles;
    bool again = false;          // the first page has been there before
    int64_t page_from = 0;       // first label of the page
    int64_t page_out = -1;       // press that leaves it
    int64_t back_from = 0;       // first label of the backdrop, which stays while the list and the direction page change
    int64_t blink = 0;           // start of the blinking of the cursor or of the arrows
    uint32_t open_courses = 0;
    int tile = 0;                // 0 LONG, 1 SHORT
    int course = 0, course_before = 0, course_step = 0;
    int64_t course_move = 0;
    int dir = 0;                 // 0 DOWNHILL, 1 HILLCLIMB
    int section = 0, section_before = 0, section_step = 0;   // 0 = FULL
    int64_t section_move = 0;
    std::vector<CourseMap::Move> camera;
    bool battle = false;         // opened from the parking area or for one race: one page, OK and CANCEL both leave
    bool leave_ok = false;       // left with OK
    int level = 0;               // GYMKHANA
    int from_point = 0, to_point = 0;
    uint32_t sections = 0x3FF;   // the sections that LEFT / RIGHT go through, bit 0 = FULL

private:
    int next_course(int step) const;
    void leave_for(Page to, int64_t L) { next = to, page_out = L; }
};

// Lengths and heights of the sections (ELF tables of FUN_0031A580 and FUN_0031A150).
class CourseTable {
public:
    bool load(const IFileSource& game, std::string& err);
    int length(int course, int from, int to) const { return sum(0, course, from, to); }
    int height(int course, int from, int to) const { return sum(1, course, from, to); }

private:
    int sum(size_t table, int course, int from, int to) const;
    std::array<std::vector<float>, 2> v_;
};

}  // namespace garage
