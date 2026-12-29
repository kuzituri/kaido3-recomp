#include "scenes/course_info.h"

#include <cmath>
#include <cstring>

#include "formats/car_db.h"
#include "input/pad_state.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocBack = 19622, kTocTiles = 19623, kTocDirection = 19624, kTocMap = 19625, kTocNames = 19386, kTocPlaces = 19388;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqNamesIn = 0x90, kSeqNamesRight = 0x92, kSeqNamesLeft = 0x93, kSeqPlacesIn = 0x96, kSeqPlacesOut = 0x97, kSeqMark = 0x98;
constexpr int kSeqBackFirst = 0x288, kSeqBackOpen = 0x289, kSeqBackAgain = 0x28A, kSeqBackLoop = 0x28B;
constexpr int kSeqTilesIn = 0x28C, kSeqDirectionIn = 0x28E, kSeqDirectionOut = 0x28F;
constexpr int kSeqMapIn = 0x290, kSeqMapTabs = 0x292, kSeqNext = 0x293, kSeqPrevious = 0x294, kSeqToSection = 0x295, kSeqToCa = 0x296;
constexpr uint32_t kTocGymBack = 19713, kTocGymPlan = 19714;
constexpr int kSeqGymBackIn = 0x372, kSeqGymBackLoop = 0x373, kSeqGymPlanIn = 0x374;
constexpr uint32_t kGymTitle = 0, kGymPlan = 12, kGymTitleFrame = 0x16, kGymPlanFrame = 2;   // 19714: parts and their first frames
constexpr uint32_t kTocCover = 19652;
constexpr int kSeqCoverIn = 0x2E6, kSeqCoverOut = 0x2E7, kSeqCover = 0x2E8;
constexpr int64_t kCoverInLen = 17, kCoverOutLen = 30;
constexpr int kPropX = 2, kPropAlpha = 15;
constexpr double kOff = 0.3;                         // an icon that cannot be chosen
constexpr uint32_t kPlate0 = 7, kBase = 15;          // 19622: the plates, and the base under the film
constexpr uint32_t kMsgTile = 0xBD9, kMsgHelpTile = 0xBDB, kMsgHelpList = 0xBDD, kMsgHelpDirection = 0xBDE, kMsgDirection = 0x333;
constexpr uint32_t kMsgLatin = 0x2DE, kMsgKanji = 0x2C9, kMsgLength = 0xBCB, kMsgHeight = 0xBCC, kMsgStartGoal = 0xBCD, kMsgMetres = 0xBCE;
constexpr uint32_t kMsgFull = 0xBCF, kMsgNoHelp = 0x32E;
constexpr int kBlue = 4;
constexpr double kWindow0 = 408.0, kWindow1 = 584.0;   // the name of the section slides behind the arrows
constexpr int kSectionPlates = 6;                      // group of 19625
constexpr uint32_t kSectionText = 28, kSectionBars = 29, kMapArrows = 27;
constexpr uint32_t kTableVa[2] = {0x3DCEF0, 0x3DD250};
constexpr size_t kTableRow = 18, kTableShort = kTableRow * CourseInfo::kLong + 2;   // SHORT: {downhill, hillclimb} behind the rows
constexpr size_t kTableLen = kTableShort + 2 * (CourseInfo::kCourses - CourseInfo::kLong);
constexpr size_t kSaveCaKnown = 0xD14, kSaveCa = 0xCE4;

}  // namespace

bool CourseTable::load(const IFileSource& game, std::string& err) {
    for (size_t i = 0; i < 2; ++i) {
        std::vector<uint8_t> b(kTableLen * 4);
        if (!cardb::elf_read(game, kTableVa[i], b.data(), b.size(), err)) return false;
        v_[i].resize(kTableLen);
        std::memcpy(v_[i].data(), b.data(), b.size());
    }
    return true;
}

int CourseTable::sum(size_t table, int course, int from, int to) const {
    const std::vector<float>& t = v_[table];
    if (t.empty() || from == to) return 0;
    if (course >= CourseInfo::kLong) return static_cast<int>(std::fabs(t[kTableShort + 2 * static_cast<size_t>(course - CourseInfo::kLong) + (from < to ? 1 : 0)]));
    const size_t row = kTableRow * static_cast<size_t>(course);
    float s = 0.0f;
    for (int i = std::min(from, to); i < std::max(from, to); ++i) s += t[row + static_cast<size_t>(i) + (from < to ? 9 : 0)];
    return static_cast<int>(std::fabs(s));
}

void CourseInfo::open(int64_t first, uint32_t courses) {
    *this = CourseInfo{};
    open_courses = courses;
    page_from = back_from = first;
    blink = input_from();
}

void CourseInfo::open_battle(int64_t first, int list, int from, int to, bool ca) {
    *this = CourseInfo{};
    battle = true;
    course = list;
    tile = list >= kLong ? 1 : 0;
    from_point = from;
    to_point = to;
    dir = from <= to ? 1 : 0;
    before = Page::kDirection;   // the page comes out of the black
    page = ca ? Page::kCaMap : Page::kMap;
    page_from = back_from = first;
    blink = input_from();
    camera = {{0, first - 1000}};
    sections = 1;
    if (!is_short())
        for (int i = std::min(from, to); i < std::max(from, to) && i + 1 < kSections; ++i) sections |= 2u << i;
}

void CourseInfo::open_gymkhana(int64_t first, int gym_level) {
    *this = CourseInfo{};
    battle = true;
    level = gym_level;
    before = Page::kDirection;   // the page comes out of the black
    page = Page::kGymkhana;
    page_from = back_from = first;
}

int64_t CourseInfo::entry() const {
    switch (page) {
        case Page::kGymkhana: return 60;
        case Page::kTiles: return again ? 21 : 60;
        case Page::kList: return before == Page::kDirection ? 50 : 70;
        case Page::kDirection: return before == Page::kList ? 29 : 70;
        default: return tab_change(before, page) ? 0 : 20;
    }
}

int64_t CourseInfo::next_from() const {
    if (tab_change(page, next)) return page_out + 5 + kGap;
    if (!fades(page, next)) return page_out + (page == Page::kList ? 20 : 17) + kGap;
    // The original reads the film or the map while the screen is black.
    const int64_t wait = page == Page::kTiles ? 90 : page == Page::kList ? 21 : page == Page::kDirection ? 20 : 18;
    return page_out + kFade + load_waits::frames(wait, 1);
}

bool CourseInfo::film(int64_t) const {
    return page == Page::kList || page == Page::kDirection || (page_out >= 0 && (next == Page::kList || next == Page::kDirection));
}

int CourseInfo::next_course(int step) const {
    const int first = is_short() ? kLong : 0, n = is_short() ? kCourses - kLong : kLong;
    int at = course - first;
    for (int i = 0; i < n; ++i) {
        at = (at + step + n) % n;
        if (open_courses >> (first + at) & 1u) return first + at;
    }
    return course;
}

void CourseInfo::update(int64_t L) {
    if (page_out < 0 || L < next_from()) return;
    const int64_t from = next_from();
    const bool fade = fades(page, next);
    before = page;
    page = next;
    page_from = from;
    page_out = -1;
    if (fade) back_from = from;
    if (page == Page::kTiles) again = true;
    course_step = section_step = 0;
    blink = input_from();
    if (map()) {
        if (fade) section = 0;
        camera = {{section, from - 1000}};   // there before the cover goes
    }
}

CourseInfo::Event CourseInfo::tick(int64_t L, uint16_t edges) {
    update(L);
    if (!ready(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const int step = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    if (battle && (pressed(pad::kTriangle) || pressed(pad::kCross))) {
        leave_ok = !pressed(pad::kTriangle);
        return Event::kLeave;
    }
    if (pressed(pad::kTriangle)) {
        if (page == Page::kTiles) return Event::kLeave;
        leave_for(page == Page::kList ? Page::kTiles : page == Page::kDirection ? Page::kList : Page::kDirection, L);
        return Event::kCancel;
    }
    if (pressed(pad::kCross)) {
        if (page == Page::kTiles) {
            course = is_short() ? kCourses - 1 : kLong - 1;
            course = next_course(1);
        }
        leave_for(page == Page::kTiles ? Page::kList : page == Page::kDirection ? Page::kMap : Page::kDirection, L);
        return Event::kOk;
    }
    if (map() && !battle && (pressed(pad::kL1) || pressed(pad::kR1))) {
        const Page to = pressed(pad::kL1) ? Page::kCaMap : Page::kMap;
        if (to == page) return Event::kBlocked;
        if (L < map_from()) return Event::kNone;
        leave_for(to, L);
        return Event::kMove;
    }
    if (step == 0 || page == Page::kGymkhana) return Event::kNone;
    if (page == Page::kTiles || page == Page::kDirection) {
        if (page == Page::kTiles && !short_open()) return Event::kBlocked;
        int& v = page == Page::kTiles ? tile : dir;
        v ^= 1;
        blink = L;
        return Event::kMove;
    }
    if (page == Page::kList) {
        const int to = next_course(step);
        if (to == course) return Event::kBlocked;
        course_before = course;
        course = to;
        course_step = step;
        course_move = L;
        blink = L + kListMove;
        return Event::kMove;
    }
    if (is_short() || (sections & ~1u) == 0) return Event::kBlocked;
    section_before = section;
    do section = (section + step + kSections) % kSections;
    while ((sections >> section & 1u) == 0);
    section_step = step;
    section_move = L;
    blink = L + kSectionMove;
    if (camera.back().at + CourseMap::kMoveLen <= L) camera = {{camera.back().section, L - 1000}};
    camera.push_back({section, L});
    return Event::kMove;
}

// FUN_0024A260: the pages FUN_0024A2A8, FUN_00249000, FUN_00248E50 and FUN_00248A80.
size_t InfoArt::course(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const CourseInfo& v, const GsDraw* film) const {
    using Page = CourseInfo::Page;
    const int64_t L = cx.L;
    if (v.black(L)) return 0;
    const bool out = v.page_out >= 0;
    const int64_t t = L - v.page_from, gone = out ? L - v.page_out - 1 : -1;
    const bool slides = out && !CourseInfo::fades(v.page, v.next);   // leaves with an animation, not with a fade
    const bool open = v.ready(L);
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto blink = [&](int seq, uint32_t obj) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const auto walk = [&](uint32_t pk) { kit.walk(cx, pk, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true); };
    const auto text = [&](uint32_t pk, uint32_t part, double x, double y, uint32_t mid, const std::vector<TextArg>& a = {}, int bank = 0, InfoText::Font font = InfoText::kLatin) {
        InfoText::put(kit, cx, pk, part, x, y, InfoText::message(kit, mid, a, bank), font);
    };
    const uint32_t course = static_cast<uint32_t>(v.course);

    if (v.page == Page::kGymkhana) {   // state 5: the plan of the level, no texts
        const uint32_t level = static_cast<uint32_t>(v.level);
        kit.play_seq(cx, kTocGymBack, kSeqGymBackIn, t, false);
        kit.play_seq(cx, kTocGymBack, kSeqGymBackLoop, t, true);
        walk(kTocGymBack);
        kit.play_seq(cx, kTocGymPlan, kSeqGymPlanIn, t, false);
        cx.frame_ov[{kTocGymPlan, kGymTitle}] = kGymTitleFrame + level;
        cx.frame_ov[{kTocGymPlan, kGymPlan}] = kGymPlanFrame + level;
        walk(kTocGymPlan);
        help_line(kit, cx, kMsgNoHelp);
        return 0;
    }

    if (v.map()) {
        const size_t under = cx.out->size();
        if (v.before == Page::kDirection || out) {
            kit.play_seq(cx, kTocMap, kSeqMapIn, t, false);
            kit.play_seq(cx, kTocMap, kSeqMapTabs, t, false);
        }
        if (CourseInfo::tab_change(v.before, v.page)) kit.play_seq(cx, kTocMap, v.page == Page::kMap ? kSeqToSection : kSeqToCa, 5, false);
        if (slides) kit.play_seq(cx, kTocMap, v.next == Page::kMap ? kSeqToSection : kSeqToCa, gone, false);
        if (v.battle) {   // the tabs cannot be changed: only the plate of the page is there
            alpha(kTocMap, 23, 0.0);
            alpha(kTocMap, 24, 0.0);
            alpha(kTocMap, v.page == Page::kMap ? 21 : 22, 0.0);
        }
        const bool moving = v.section_step != 0 && L < v.section_move + CourseInfo::kSectionMove;
        if (moving) kit.play_seq(cx, kTocMap, v.section_step > 0 ? kSeqNext : kSeqPrevious, L - v.section_move, false);
        const auto prop = [&](uint32_t part, int p) {
            const auto& node = cx.ov[{kTocMap, part}];
            const auto it = node.find(p);
            return it != node.end() ? it->second : kit.node_default(kTocMap, part, p);
        };
        const bool texts = t > v.entry() || CourseInfo::tab_change(v.before, v.page);
        const size_t from = cx.out->size();
        kit.walk(cx, kTocMap, kSectionPlates, prop(kSectionBars, kPropX), prop(kSectionBars, 3), 1.0, 1.0, prop(kSectionBars, kPropAlpha), true);
        const auto name = [&](uint32_t part, int s) {
            const double x = prop(kSectionText, kPropX) + (part == 12 && moving ? prop(12, kPropX) - kit.box(kTocMap, 12).x : 0.0);
            text(kTocMap, part, x, prop(kSectionText, 3), s == 0 ? kMsgFull : v.dir == 0 ? kMsgFull + 10 - static_cast<uint32_t>(s) : kMsgFull + static_cast<uint32_t>(s));
        };
        if (texts) name(11, v.shown_section(L));
        if (texts && moving) name(12, v.section);
        InfoText::cut(*cx.out, from, kWindow0, kWindow1, true);
        alpha(kTocMap, kSectionBars, 0.0);
        alpha(kTocMap, kMapArrows, v.is_short() || !texts ? 0.0 : blink(kSeqArrows, 2));
        walk(kTocMap);
        if (!texts) return under;
        const uint32_t map = static_cast<uint32_t>(CourseMap::map_of(v.course));
        const double x = 24.0, y0 = 64.0, y1 = 352.0;
        text(kTocMap, 0, x, y0, kMsgLatin + map);
        text(kTocMap, 1, x, y0, kMsgKanji + map, {}, 0, InfoText::kBig);
        text(kTocMap, 2, x, y0, kMsgDirection + static_cast<uint32_t>(v.dir), {}, kBlue);
        text(kTocMap, 3, x, y1, kMsgLength, {}, kBlue);
        text(kTocMap, 5, x, y1, kMsgHeight, {}, kBlue);
        text(kTocMap, 7, x, y1, kMsgStartGoal, {}, kBlue);
        const int s = v.section, a = s == 0 ? v.start() : v.dir == 0 ? s : s - 1, b = s == 0 ? v.goal() : v.dir == 0 ? s - 1 : s;
        text(kTocMap, 4, x, y1, kMsgMetres, {0, table_.length(v.course, a, b), kBlue});
        text(kTocMap, 6, x, y1, kMsgMetres, {0, table_.height(v.course, v.start(), v.goal()), kBlue});
        text(kTocMap, 8, x, y1, kMsgMetres, {0, table_.length(v.course, v.start(), v.goal()), kBlue});
        return under;
    }

    // The backdrop. The film lies between its base and its plates.
    const int64_t back = L - v.back_from;
    if (v.page == Page::kTiles) kit.play_seq(cx, kTocBack, v.again ? kSeqBackAgain : kSeqBackFirst, back, false);
    else kit.play_seq(cx, kTocBack, kSeqBackOpen, back, false);
    kit.play_seq(cx, kTocBack, kSeqBackLoop, back, true);
    if (film != nullptr && v.page != Page::kTiles) {
        home::HomeArt::Ctx base = cx;
        for (uint32_t p = kPlate0; p < kBase; ++p) base.ov[{kTocBack, p}][kPropAlpha] = 0.0;
        kit.walk(base, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        cx.out->push_back(*film);
        alpha(kTocBack, kBase, 0.0);
    }
    walk(kTocBack);

    uint32_t help = kMsgHelpList;
    if (v.page == Page::kTiles) {
        const uint32_t tile = static_cast<uint32_t>(v.tile);
        help = kMsgHelpTile + tile;
        kit.play_seq(cx, kTocTiles, kSeqTilesIn, t, false);
        if (!v.short_open()) alpha(kTocTiles, 3, kOff);
        for (uint32_t i = 0; i < 2; ++i) alpha(kTocTiles, 4 + i, open && i == tile ? blink(kSeqBlink, 0) : 0.0);
        walk(kTocTiles);
        if (open || out) text(kTocTiles, 8, 0.0, 0.0, kMsgTile + tile);
    } else {
        // Name, length and height, badge: the second part of each pair is the course that comes.
        const bool moving = v.course_step != 0 && L < v.course_move + CourseInfo::kListMove;
        const bool fresh = CourseInfo::fades(v.before, v.page);
        kit.play_seq(cx, kTocNames, kSeqNamesIn, fresh ? t : 1000, false);
        if (moving) kit.play_seq(cx, kTocNames, v.course_step > 0 ? kSeqNamesRight : kSeqNamesLeft, L - v.course_move, false);
        const uint32_t shown = moving ? static_cast<uint32_t>(v.course_before) : course;
        constexpr uint32_t kFrames[3] = {19, 0, 40};
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocNames, 2 + 2 * i}] = kFrames[i] + shown;
            cx.frame_ov[{kTocNames, 3 + 2 * i}] = kFrames[i] + course;
        }
        if (v.is_short()) alpha(kTocNames, 11, 0.0);   // no badges
        alpha(kTocNames, 8, v.page == Page::kList && open && !moving && !v.single() ? blink(kSeqBlink, 0) : 0.0);
        if (v.page == Page::kList) {
            kit.play_seq(cx, kTocPlaces, kSeqMark, std::max<int64_t>(L - v.blink, 0), true);
            kit.play_seq(cx, kTocPlaces, kSeqPlacesIn, t, false);
            if (slides) kit.play_seq(cx, kTocPlaces, kSeqPlacesOut, gone, false);
            for (uint32_t i = 0; i < static_cast<uint32_t>(CourseInfo::kCourses); ++i)
                if (i != course || !open || moving) alpha(kTocPlaces, i, 0.0);
            walk(kTocNames);
            walk(kTocPlaces);
        } else {
            const uint32_t dir = static_cast<uint32_t>(v.dir);
            help = kMsgHelpDirection;
            kit.play_seq(cx, kTocDirection, kSeqDirectionIn, t, false);
            if (slides) kit.play_seq(cx, kTocDirection, kSeqDirectionOut, gone, false);
            for (uint32_t i = 0; i < 2; ++i) alpha(kTocDirection, 4 + i, open && i == dir ? blink(kSeqBlink, 0) : 0.0);
            walk(kTocDirection);
            if (open || (out && !slides)) text(kTocDirection, 8, 0.0, 0.0, kMsgDirection + dir);
            walk(kTocNames);
        }
    }
    help_line(kit, cx, help);
    return 0;
}

void InfoArt::course_cover(const home::HomeArt& kit, int64_t L, const CourseInfo& v, const GpuTexture& fb, std::vector<GsDraw>& out) const {
    const int64_t gone = L - v.map_from();
    // The ring grows when the tab changes, and turns already when the page comes out of the black.
    const int64_t c = CourseInfo::tab_change(v.before, v.page) ? L - v.page_from - 1 : L - v.page_from + kCoverInLen + 1;
    if (c < 0 || gone >= kCoverOutLen) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    kit.play_seq(cx, kTocCover, kSeqCoverIn, c, false);
    if (c > kCoverInLen) kit.play_seq(cx, kTocCover, kSeqCover, c - kCoverInLen, true);
    if (gone >= 0) kit.play_seq(cx, kTocCover, kSeqCoverOut, gone, false);
    kit.walk(cx, kTocCover, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
}

}  // namespace garage
