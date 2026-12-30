#include "scenes/rival_info.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "formats/car_db.h"
#include "formats/toc.h"
#include "input/pad_state.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"

namespace garage {
namespace {

constexpr uint32_t kTocRivals = 3101, kTocMessages0 = 19074;
constexpr size_t kRowBytes = 0x184, kSetup = 0x4C;
constexpr uint32_t kMakerRankVa = 0x3DDB00;   // place of each maker in the order of the makers

constexpr uint32_t kTocBack = 19397, kTocNone = 19400, kTocList = 19401, kTocSort = 19402, kTocRival = 19403, kTocMarks = 19404,
                   kTocProfile = 19488;
constexpr uint32_t kTocTheater = 19694, kTocBattleTitle = 19699;   // RIVAL BATTLE of KAIDO THEATER
constexpr int kSeqTheater = 0x341;
constexpr int kSeqBlink = 0, kSeqArrows = 0x2B;
constexpr int kSeqListIn = 0x167, kSeqListOut = 0x168, kSeqDown = 0x169, kSeqUp = 0x16A;
constexpr int kSeqSortIn = 0x16B, kSeqSortOut = 0x16C, kSeqSortDown = 0x16D, kSeqSortUp = 0x16E;
constexpr int kSeqRivalIn = 0x16F, kSeqRivalOut = 0x170, kSeqNext = 0x171, kSeqPrevious = 0x172;
constexpr int kSeqMarksIn = 0x173, kSeqMarksOut = 0x174, kSeqMarksTurn = 0x175;
constexpr int kSeqProfileIn = 0x176, kSeqProfileOut = 0x177;
constexpr int kPropX = 2, kPropY = 3, kPropSy = 13, kPropAlpha = 15, kPropBank = 23;
constexpr int kBlue = 4, kRed = 3;

// Parts of 19401.
constexpr uint32_t kArrowUp = 0, kArrowDown = 1, kThumb = 2, kIcons = 7, kRowTexts = 87, kHighlights = 133;
constexpr uint32_t kSortPlate = 192, kPageDown = 193, kPageUp = 194, kArrows = 195, kIconRows = 197, kTexts = 198, kLights = 199, kBars = 200;
constexpr double kTextsX = 76.0, kTop = 96.0, kBottom = 376.0;
constexpr double kTrackY = 32.0, kTrackLen = 32.0 * 7.75, kThumbLen = 16.0;
// Parts of 19402.
constexpr uint32_t kSortUpMark = 76, kSortDownMark = 77, kSortHighlights = 37, kSortCourses = 95, kSortLights = 97, kSortBars = 98,
                   kSortArrows = 99;
constexpr double kSortX = 248.0, kSortTop = 128.0, kSortBottom = 344.0;
constexpr int kOffAlpha = 38;
// Parts of 19403.
constexpr uint32_t kBattle = 5, kHonor = 10, kProfilePlate = 11, kRivalArrows = 12, kBattlePlate = 13, kConquest = 14;
// Parts of 19488.
constexpr uint32_t kTextUp = 2, kTextDown = 3, kTurbo = 24, kDrive = 25, kText = 51, kSaveMark = 52, kTextArrows = 53;
constexpr double kTextTop = 224.0, kTextBottom = 312.0, kTextLine = 22.0;

constexpr uint32_t kMsgUnknown = 0x3F0, kMsgNumber = 0x3F1, kMsgNo = 0x3F2, kMsgDashes = 0x371, kMsgName = 0x43F, kMsgNick = 0x6C0,
                   kMsgTeam = 0x8F9, kMsgCar = 0x16, kMsgGrade = 0x142, kMsgCourse = 0x2C9, kMsgWay = 0x335, kMsgSort = 0xE4C,
                   kMsgNotKnown = 0xE63, kMsgProfile = 0x124E;
constexpr uint8_t kCourseName[] = {1, 9, 0, 4, 10, 3, 12, 2, 6, 5, 11, 20, 13, 14, 15, 16, 18, 19, 17, 7, 8};   // FUN_0022A0C0

int16_t i16(const uint8_t* p) { return static_cast<int16_t>(p[0] | p[1] << 8); }

uint32_t battle_picture(int kind) {
    switch (kind) {
        case 0: return 8;
        case 1: case 8: return 4;
        case 3: return 6;
        case 4: return 7;
        case 5: return 10;
        case 6: return 5;
        default: return 9;
    }
}

int mark_picture(int mark) {
    static constexpr int kPicture[] = {-1, -1, 0x33, 0x26, 0x2E, 0x32, 0x2F, 0x30, 0x31, 0x27, 0x2B, 0x2C, 0x2D, 0x2A, 0x29, 0x28};
    return mark >= 0 && mark < 16 ? kPicture[mark] : -1;
}

uint32_t course_message(int course) { return kMsgCourse + (course < 21 ? kCourseName[course] : 0u); }

}  // namespace

bool RivalTable::load(const IFileSource& game, std::string& err) {
    BuildToc toc;
    std::vector<uint8_t> db, text;
    if (!toc.load(game, err) || !toc.read_entry(game, kTocRivals, rows_, err) || !toc.read_entry(game, cardb::kCarDbToc, db, err) ||
        !toc.read_entry(game, kTocMessages0, text, err))
        return false;
    UiMessages messages;
    if (!messages.load(text, err)) return false;
    cars_.clear();
    names_.clear();
    name_at_.clear();
    for (size_t at = 0; at + cardb::kCarDbRecBytes <= db.size(); at += cardb::kCarDbRecBytes)
        cars_.push_back({db[at + 0x2C4], db[at + 0x2C5], db[at + 0x2F5], db[at + 0x2E0]});
    for (size_t i = 0; i < cars_.size() && kMsgCar + i < messages.count(); ++i) {
        name_at_.push_back(names_.size());
        const std::vector<uint16_t>& m = messages.message(kMsgCar + i);
        names_.insert(names_.end(), m.begin(), m.end());
    }
    uint8_t rank[32 * 4];
    if (!cardb::elf_read(game, kMakerRankVa, rank, sizeof rank, err)) return false;
    for (size_t i = 0; i < maker_rank_.size(); ++i) maker_rank_[i] = rank[4 * i];
    if (rows_.size() < kCount * kRowBytes) {
        err = "rival table: too short";
        return false;
    }
    rivals_.clear();
    for (size_t i = 0; i < kCount; ++i) {
        const uint8_t* p = &rows_[i * kRowBytes];
        Rival r;
        r.battle = p[0x30];
        r.uphill = (p[0x37] & 0x20) != 0;
        r.course = p[0x48];
        r.car = i16(p + 0x170);
        r.team = i16(p + 0x174);
        r.mark = p[0x17D];
        if (r.car < 0 || static_cast<size_t>(r.car) >= name_at_.size()) {
            err = "rival table: unknown car";
            return false;
        }
        rivals_.push_back(r);
    }
    return true;
}

bool RivalTable::rival_waits(const saveio::SaveData& s) const {
    // FUN_00327FB0: stage of a course.
    const auto stage = [](int course) {
        static constexpr uint8_t kStage[19] = {1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 5, 1, 2, 2, 3, 3, 4, 5, 5};
        return course >= 0 && course < 19 ? static_cast<int>(kStage[course]) : 1;
    };
    // FUN_0023B8D0: the stage of the last open LONG COURSE.
    int last = -1;
    for (int i = 0; i < kSortCourses; ++i)
        if ((s.u32(0x49C4) >> i & 1) != 0) last = i;
    const int now = stage(last);
    for (int id = 0; id < kCount; ++id) {
        const Rival& r = rival(id);
        if (r.mark >= 9 && r.mark <= 11 && now <= stage(r.course) && status(s, id) != 0 && wins(s, id) == 0) return true;
    }
    return false;
}

const uint8_t* RivalTable::raw_row(int id) const {
    if (id < 0 || rows_.size() < static_cast<size_t>(id + 1) * kRowBytes) return nullptr;
    return &rows_[static_cast<size_t>(id) * kRowBytes];
}

RivalTable::BattleParams RivalTable::battle_params(int id) const {
    BattleParams bp;
    if (id < 0 || rows_.size() < static_cast<size_t>(id + 1) * kRowBytes) return bp;
    const uint8_t* p = &rows_[static_cast<size_t>(id) * kRowBytes];
    const auto u16 = [](const uint8_t* q) { return static_cast<uint16_t>(q[0] | (q[1] << 8)); };
    const auto u32 = [](const uint8_t* q) {
        return static_cast<uint32_t>(q[0]) | (static_cast<uint32_t>(q[1]) << 8) |
               (static_cast<uint32_t>(q[2]) << 16) | (static_cast<uint32_t>(q[3]) << 24);
    };
    const auto f32 = [&](const uint8_t* q) {
        const uint32_t v = u32(q);
        float f = 0.0f;
        std::memcpy(&f, &v, 4);
        return f;
    };
    bp.battle_kind = p[0x30];
    bp.ability = u32(p + 0x180);
    bp.speed_dry = f32(p + 0x10);
    bp.speed_wet = f32(p + 0x14);
    bp.start_pos[0] = u16(p + 0x2C);
    bp.start_pos[1] = u16(p + 0x2E);
    bp.uphill = (p[0x37] & 0x20) != 0;
    bp.course = p[0x48];
    for (int i = 0; i < 2; ++i) {
        bp.limit[i] = static_cast<int32_t>(u32(p + 0x18 + 4 * i));
        bp.points[i] = static_cast<int32_t>(u32(p + 0x20 + 4 * i));
    }
    return bp;
}

std::array<uint8_t, game::kSaveCarBytes> RivalTable::record(int id) const {
    std::array<uint8_t, game::kSaveCarBytes> r{};
    if (id < 0 || rows_.size() < static_cast<size_t>(id + 1) * kRowBytes) return r;
    const uint8_t* b = &rows_[static_cast<size_t>(id) * kRowBytes + kSetup];
    const auto w = [&](size_t k) { return i16(b + 2 * k); };
    const auto put = [&](size_t at, int v) { r[at] = static_cast<uint8_t>(v), r[at + 1] = static_cast<uint8_t>(v >> 8); };
    const CarFacts& c = car(w(0x92));
    put(0, w(0x93));
    put(2, w(0x93));
    put(8, w(0x92));
    static constexpr uint8_t kClass[8] = {0, 0, 0, 2, 2, 1, 1, 3};
    r[0x0A] = r[0x19] = kClass[c.drive_class & 7];
    static constexpr uint8_t kBytes[][2] = {
        {0x0B, 0x21}, {0x0C, 0x20}, {0x0D, 0x23}, {0x0E, 0x22}, {0x0F, 0x25}, {0x10, 0x24}, {0x12, 0x26}, {0x13, 0x28}, {0x14, 0x27},
        {0x15, 0x2A}, {0x16, 0x29}, {0x17, 0x2C}, {0x18, 0x2B}, {0x1A, 0x2D}, {0x1B, 0x2E}, {0x1E, 0x30}, {0x1F, 0x31}, {0x20, 0x32},
        {0x21, 0x33}, {0x22, 0x34}, {0x23, 0x35}, {0x24, 0x36}, {0x25, 0x38}, {0x26, 0x37}, {0x27, 0x39}, {0x28, 0x3A}, {0x29, 0x3B},
        {0x2A, 0x3C}, {0x2B, 0x3F}, {0x2C, 0x40}, {0x2D, 0x3D}, {0x2E, 0x3E}, {0x2F, 0x41}, {0x30, 0x42}, {0x31, 0x43}, {0x32, 0x44},
        {0x33, 0x45}, {0x34, 0x46}, {0x37, 0x48}, {0x38, 0x49}, {0x39, 0x4A}, {0x3A, 0x4B}, {0x3B, 0x4C}, {0x3C, 0x4D}, {0x3D, 0x4E},
        {0x3E, 0x4F}, {0x3F, 0x50}, {0x52, 0x07}, {0x53, 0x08}, {0x54, 0x09}, {0x55, 0x0A}, {0x56, 0x1E}, {0x57, 0x1F}, {0x66, 0x1B},
        {0x67, 0x1C}, {0x69, 0x19}, {0x6A, 0x1D}, {0xBC, 0x90}};
    for (const auto& [to, from] : kBytes) r[to] = static_cast<uint8_t>(w(from));
    for (size_t i = 0; i < 14; ++i) r[0x58 + i] = static_cast<uint8_t>(w(0x0B + i));
    r[0x1C] = static_cast<uint8_t>(w(0x2F) % 3);
    r[0x1D] = static_cast<uint8_t>(w(0x2F) / 3);
    if (w(0x47) > 0) {
        r[0x35] = 1;
        r[0x36] = static_cast<uint8_t>(w(0x47) - 1);
    }
    if (r[0x12] != 0 && c.turbo == 0) r[0x11] = 1;
    put(0x40, w(6));
    for (size_t i = 0; i < 6; ++i) put(0x42 + 2 * i, w(i));
    for (size_t i = 0; i < 16; ++i) r[0x6C + i] = static_cast<uint8_t>(w(0x52 + i));
    for (size_t side = 0; side < 2; ++side) {
        for (size_t i = 0; i < 5; ++i) {
            const size_t to = 0x7C + 0x20 * side + 6 * i;
            put(to, w((side == 0 ? 0x70u : 0x7Au) + 2 * i));
            put(to + 2, w((side == 0 ? 0x71u : 0x7Bu) + 2 * i));
            put(to + 4, w((side == 0 ? 0x66u : 0x6Bu) + i));
        }
    }
    for (size_t i = 0; i < 6; ++i) r[0xBD + i] = b[0x108 + 4 * i];
    return r;
}

RivalTable::Order RivalTable::by_number() {
    Order o(kCount);
    for (size_t i = 0; i < o.size(); ++i) o[i] = static_cast<uint16_t>(i);
    return o;
}

uint32_t RivalTable::enabled_sorts(const saveio::SaveData& s) {
    uint32_t on = (s.u32(0x49C4) & 0x7FFu) | 0x1E800u;
    for (int i = 0; i < kCount; ++i)
        if (wins(s, i) == 0) on |= 1u << kNotBeaten;
    return on;
}

// By the codes of the characters, up to the first that differs or is 0; > 0 = a comes later.
int RivalTable::compare_names(int car_a, int car_b) const {
    size_t a = name_at_[static_cast<size_t>(car_a)], b = name_at_[static_cast<size_t>(car_b)];
    if (a == b) return 0;
    while (a + 1 < names_.size() && b + 1 < names_.size() && names_[a] == names_[b] && names_[a] != 0) ++a, ++b;
    return names_[a] == names_[b] ? 0 : names_[a] > names_[b] ? 1 : -1;
}

void RivalTable::sort(Order& o, int by, const saveio::SaveData& s) const {
    // true = b belongs before a.
    const auto swapped = [&](int a, int b) {
        const auto split = [&](bool first_a, bool first_b) { return first_a == first_b ? b < a : !first_a; };
        const Rival &ra = rival(a), &rb = rival(b);
        switch (by) {
            case kBeaten: return split(wins(s, a) != 0, wins(s, b) != 0);
            case kNotBeaten: return split(wins(s, a) == 0, wins(s, b) == 0);
            case kByTeam: return split(ra.team != -1, rb.team != -1);
            case kByHonor: return split(status(s, a) >= 3, status(s, b) >= 3);
            case kByNumber: return b < a;
            case kByName: {
                const int ma = maker_rank_[car(ra.car).maker & 31], mb = maker_rank_[car(rb.car).maker & 31];
                if (ma != mb) return mb < ma;
                const int c = compare_names(ra.car, rb.car);
                return c != 0 ? c > 0 : b < a;
            }
            default:   // a course; of two rivals of other courses the later one comes first, whatever they are
                if (ra.course == by) return rb.course == by && b < a;
                return true;
        }
    };
    const int n = static_cast<int>(o.size());
    int gap = 1;
    while (gap <= n) gap = gap * 3 + 1;
    for (gap /= 3; gap >= 1; gap /= 3) {
        for (int i = gap; i < n; ++i) {
            const uint16_t v = o[static_cast<size_t>(i)];
            int k = i - gap;
            for (; k >= 0 && swapped(o[static_cast<size_t>(k)], v); k -= gap) o[static_cast<size_t>(k + gap)] = o[static_cast<size_t>(k)];
            o[static_cast<size_t>(k + gap)] = v;
        }
    }
}

void RivalInfo::open(int64_t first, const RivalTable* rivals, saveio::SaveData* save) {
    *this = RivalInfo{};
    rivals_ = rivals;
    save_ = save;
    page_from = fade_from = first;
    order = std::make_shared<const RivalTable::Order>(RivalTable::by_number());
    enabled = RivalTable::enabled_sorts(*save);
    list.open(RivalTable::kCount, kLines, first + kListIn);
}

int64_t RivalInfo::length_out() const {
    switch (page) {
        case Page::kList: return kListOut;
        case Page::kSort: return fading() ? kCancelFade : kSortOut;
        case Page::kRival: return kRivalOut;
        case Page::kProfile: return kProfileOut;
        case Page::kQuestion: return kAskOut;
        case Page::kDone: return kNoticeOut;
        case Page::kCourse: return kCourseOut;
        case Page::kType: return kTypeOut;
        case Page::kAssist: return kAskOut;
    }
    return 0;
}

int RivalInfo::course() const { return rivals_->rival(id()).course; }
bool RivalInfo::only_day() const { return course() >= 11; }

void RivalInfo::back_to_list(int64_t first) {
    page = Page::kList;
    page_from = fade_from = first;
    page_out = turn = dlg_from = dlg_out = -1;
    still = sorted = from_course = false;
    const int64_t steady = first + kListIn;
    list.scroll = -1;
    list.blink = list.arrows = steady;
}

void RivalInfo::go(int64_t L, Page to) {
    next = to;
    page_out = L;
}

void RivalInfo::update(int64_t L) {
    if (page == Page::kQuestion && dlg_out >= 0 && L > dlg_out + kAskOut) {
        dlg_out = -1;
        if (dlg_next == Page::kCourse) {
            page = Page::kCourse;
            page_from = name_from = L;
            still = false;
            dlg_from = -1;
            row = dir = weather = night = 0;
            blink_from = L + kCourseIn;
        } else if (dlg_next == Page::kDone) {
            page = Page::kDone;
            page_from = dlg_from = L;
            still = true;
        } else {
            page = Page::kProfile;
            page_from = L;
            still = false;
            dlg_from = -1;
            text = 0;
            arrows = L + kProfileIn;
        }
        return;
    }
    if (page == Page::kAssist) {
        if (dlg_out >= 0 && dlg_next == Page::kType && L > dlg_out + kAskOut) {
            page = Page::kType;   // it was there all the time
            page_from = L;
            still = true;
            dlg_out = dlg_from = -1;
            blink_from = L;
        }
        return;
    }
    if (page == Page::kDone && dlg_out >= 0 && L > dlg_out + kNoticeOut) {
        // FUN_00238F50: copy rival setup into sys+0x3880 with kind 3 and select the special record.
        if (save_ && save_->usable() && rivals_) {
            auto rec = rivals_->record(id());
            rec[0xC4] = 3;
            if (save_->sys.size() >= 0x3880 + rec.size()) std::copy(rec.begin(), rec.end(), save_->sys.begin() + 0x3880);
            save_->select_car(-1);
        }
        dlg_out = dlg_from = -1;
        page = Page::kRival;
        still = true;
        page_from = L;
        page_out = turn = -1;
        arrows = L;
        return;
    }
    if (page_out < 0 || L < next_from()) return;
    const int64_t at = next_from();
    const bool faded = fading();
    still = (page == Page::kSort && !faded) || page == Page::kProfile;
    from_course = page == Page::kCourse && next == Page::kProfile;
    if (next == Page::kType) type = 0;
    if (from_course) text = 0;
    if (page == Page::kProfile && next == Page::kQuestion) from_course = false;
    page = next;
    page_from = at;
    page_out = turn = -1;
    if (page == Page::kQuestion) {
        ask = 0;
        dlg_from = at;
        dlg_out = -1;
        blink_from = at + kAskIn;
        return;
    }
    if (faded) {
        fade_from = at;
        by = by_next;
        auto o = std::make_shared<RivalTable::Order>(*order);
        rivals_->sort(*o, by, *save_);
        order = std::move(o);
        list = ListView{};
    }
    if (page == Page::kCourse || page == Page::kType) blink_from = at + length_in();
    if (page == Page::kList) list.open(RivalTable::kCount, kLines, at + length_in());
    arrows = at + length_in();
}

RivalInfo::Event RivalInfo::act(int64_t L, uint16_t edges) {
    update(L);
    if (!open_at(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross), cancel = pressed(pad::kTriangle);
    const int step = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
    if (page == Page::kQuestion) {
        if (cancel) {
            if (ask != 1) blink_from = L;
            ask = 1;
            return Event::kCancel;
        }
        if (ok) {
            dlg_out = L;
            dlg_next = ask != 0 ? Page::kProfile : theater ? Page::kCourse : Page::kDone;
            return Event::kOk;
        }
        if (step != 0) {
            ask = 1 - ask;
            blink_from = L;
            return Event::kMove;
        }
        return Event::kNone;
    }
    if (page == Page::kCourse) {
        const int d = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
        if (cancel) {
            go(L, Page::kProfile);
            return Event::kCancel;
        }
        if (ok) {
            go(L, Page::kType);
            return Event::kOk;
        }
        if (step != 0) {
            row = (row + step + 3) % 3;
        } else if (d != 0) {
            if (row > 0 && only_day()) return Event::kBlocked;
            int& value = row == 0 ? dir : row == 1 ? weather : night;
            const int n = row == 1 ? 4 : 2;
            value = (value + d + n) % n;
        } else {
            return Event::kNone;
        }
        blink_from = L;
        return Event::kMove;
    }
    if (page == Page::kType) {
        const int d = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
        if (cancel) {
            go(L, Page::kCourse);
            return Event::kCancel;
        }
        if (ok) {
            page = Page::kAssist;   // over the page, which stays
            page_from = dlg_from = L + kGap;
            dlg_out = -1;
            blink_from = dlg_from + kAskIn;
            ask = save_->usable() && save_->u32(0x21D40) != 0 ? 0 : 1;
            return Event::kOk;
        }
        if (d == 0) return Event::kNone;
        type = (type + d + 3) % 3;
        blink_from = L;
        return Event::kMove;
    }
    if (page == Page::kAssist) {
        if (cancel) {
            dlg_out = L;
            dlg_next = Page::kType;
            return Event::kCancel;
        }
        if (ok) return Event::kRace;
        if (step == 0) return Event::kNone;
        ask = 1 - ask;
        blink_from = L;
        return Event::kMove;
    }
    if (page == Page::kDone) {
        if (!ok && !cancel) return Event::kNone;
        dlg_out = L;
        dlg_next = Page::kRival;
        return ok ? Event::kOk : Event::kCancel;
    }
    if (page == Page::kList) {
        if (cancel) return Event::kLeave;
        if (ok) {
            go(L, Page::kRival);
            return Event::kOk;
        }
        if (pressed(pad::kR1)) {
            // The menu grows over the list, which stays.
            page = Page::kSort;
            page_from = L;
            still = sorted = false;
            sorts = ListView{};
            sorts.open(RivalTable::kSorts, kSortLines, L + kSortIn);
            sort_line = 0;
            return Event::kOk;
        }
        if (step != 0) return list.step(step, L) ? Event::kMove : Event::kBlocked;
        const int page_step = pressed(pad::kR2) ? 1 : pressed(pad::kL2) ? -1 : 0;
        if (page_step != 0) return list.page(page_step, L) ? Event::kMove : Event::kBlocked;
        return Event::kNone;
    }
    if (page == Page::kSort) {
        if (cancel) {
            go(L, Page::kList);
            return Event::kCancel;
        }
        if (ok) {
            if ((enabled >> sorts.cursor & 1) == 0) return Event::kBlocked;
            by_next = sorts.cursor;
            sorted = true;
            go(L, Page::kList);
            return Event::kOk;
        }
        if (step == 0) return Event::kNone;
        if (!sorts.step(step, L)) return Event::kBlocked;
        sort_line = sorts.line + (sorts.scroll == L ? sorts.dir : 0);
        return Event::kMove;
    }
    if (page == Page::kProfile) {
        if (cancel) {
            go(L, Page::kRival);
            return Event::kCancel;
        }
        if (ok) {
            if (!theater && RivalTable::status(*save_, id()) < 3) return Event::kBlocked;
            go(L, Page::kQuestion);
            return Event::kOk;
        }
        if (step == 0 || steps < 2) return step == 0 ? Event::kNone : Event::kBlocked;
        if (text + step < 0 || text + step >= steps) return Event::kBlocked;
        text += step;
        arrows = L;
        return Event::kMove;
    }
    if (turning(L)) return Event::kNone;
    if (cancel) {
        go(L, Page::kList);
        return Event::kCancel;
    }
    if (ok) {
        if (RivalTable::wins(*save_, id()) == 0) return Event::kBlocked;
        page = Page::kProfile;   // over the page of the rival, which stays
        page_from = L + kProfileDelay;
        still = from_course = false;
        turn = -1;
        text = 0;
        arrows = page_from + kProfileIn;
        return Event::kOk;
    }
    const int d = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0;
    if (d == 0) return Event::kNone;
    before = id();
    list.cursor = (list.cursor + d + RivalTable::kCount) % RivalTable::kCount;
    turn = L;   // the arrows go on blinking
    turn_dir = d;
    return Event::kMove;
}

uint32_t RivalTable::course_name_message(int course) { return course_message(course); }

int InfoArt::profile_lines(const home::HomeArt& kit, int id) {
    int n = 1;
    for (uint32_t c : InfoText::message(kit, kMsgProfile + static_cast<uint32_t>(id))) n += c == InfoText::kBreak;
    return n;
}

// FUN_002D8280 (list), FUN_002D8060 (sort menu), FUN_002D7D00 (one rival) and FUN_002D7A10 (profile).
size_t InfoArt::rival(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, bool leaving) const {
    using InfoText = garage::InfoText;
    using Page = RivalInfo::Page;
    const int64_t L = cx.L;
    const saveio::SaveData& s = kit.save();
    const RivalTable& rivals = rivals_;
    const auto blink = [&](int seq, uint32_t obj, int64_t from) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - from, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto show = [&](uint32_t pk, uint32_t part, bool on) {
        if (!on) alpha(pk, part, 0.0);
    };
    const auto message = [&](uint32_t mid, int bank = 0) { return InfoText::message(kit, mid, {}, bank); };
    // One group of the root of a package.
    const auto group = [&](uint32_t pk, uint32_t part, int gid, double x, double y) {
        const auto& node = cx.ov[{pk, part}];
        const auto at = [&](int prop, double d) { return node.count(prop) != 0 ? node.at(prop) : d; };
        kit.walk(cx, pk, gid, at(kPropX, x), at(kPropY, y), 1.0, 1.0, at(kPropAlpha, 1.0), true);
        alpha(pk, part, 0.0);
    };
    if (v.theater) {
        kit.play_seq(cx, kTocTheater, kSeqTheater, L - v.fade_from, true, true);
        kit.walk(cx, kTocTheater, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    const size_t under = cx.out->size();
    if (v.theater) kit.walk(cx, kTocBattleTitle, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (v.battle_page()) {
        battle_pages(kit, cx, v, leaving);
        return under;
    }
    const bool out = v.page_out >= 0, open = v.open_at(L) && !leaving;
    const int64_t t = out ? L - v.page_out - 1 : L - v.page_from;
    constexpr int64_t kOver = 1000;   // the entry animation is over

    if (v.page == Page::kList || v.page == Page::kSort) {
        const ListView& l = v.list;
        const bool on_list = v.page == Page::kList;
        const bool is_open = open && on_list;
        kit.play_seq(cx, kTocList, on_list && out ? kSeqListOut : kSeqListIn, on_list && !v.still ? t : on_list && out ? t : kOver, false);
        const int moving = l.scrolled(L);
        if (moving >= 0) kit.play_seq(cx, kTocList, l.dir > 0 ? kSeqDown : kSeqUp, moving, false);
        show(kTocList, kPageDown, is_open && l.cursor < l.total - 1);
        show(kTocList, kPageUp, is_open && l.cursor > 0);
        const int top = l.first() - (moving >= 0 ? l.dir : 0);   // the marks follow when the list stands
        show(kTocList, kArrowUp, top > 0);
        show(kTocList, kArrowDown, top + l.lines < l.total);
        show(kTocList, kSortPlate, on_list);
        alpha(kTocList, kArrows, is_open ? blink(kSeqArrows, 2, l.arrows) : 0.0);
        for (int i = 0; i < l.lines; ++i)
            alpha(kTocList, kHighlights + static_cast<uint32_t>(i), is_open && i == l.line ? blink(kSeqBlink, 0, l.blink) : 0.0);
        const bool texts = !on_list || is_open || leaving;
        for (uint32_t k = 0; k < 2; ++k) {
            cx.ov[{kTocList, kThumb + k}][kPropSy] = kTrackLen / kThumbLen * l.lines / l.total;
            cx.ov[{kTocList, kThumb + k}][kPropY] = kTrackY + kTrackLen / l.total * l.bar(L);
            show(kTocList, kThumb + k, texts || out);
        }
        for (int i = 0; i <= l.lines; ++i) {
            const int n = l.entry(i, L);
            const bool won = n >= 0 && n < l.total && RivalTable::wins(s, (*v.order)[static_cast<size_t>(n)]) != 0;
            cx.ov[{kTocList, kIcons + 2 * static_cast<uint32_t>(i)}][kPropBank] = won ? 0.0 : 1.0;
        }
        const double text_y = kit_y(kit, cx, kTocList, kTexts);
        const size_t lines = cx.out->size();
        group(kTocList, kBars, 44, 40.0, kTop);
        group(kTocList, kLights, 33, 48.0, kTop);
        group(kTocList, kIconRows, 12, 48.0, kTop);
        InfoText::cut(*cx.out, lines, kTop, kBottom);
        kit.walk(cx, kTocList, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (texts) {
            const size_t from = cx.out->size();
            for (int i = 0; i <= l.lines; ++i) {
                const int n = l.entry(i, L);
                if (n < 0 || n >= l.total) continue;
                const int id = (*v.order)[static_cast<size_t>(n)];
                const RivalTable::Rival& r = rivals.rival(id);
                const bool known = RivalTable::known(s, id);
                const uint32_t u = static_cast<uint32_t>(i), part = 37 + 5 * u;
                const double row = text_y + kit_y(kit, cx, kTocList, kRowTexts + u);
                const auto put = [&](uint32_t p, const InfoText::Glyphs& g) { InfoText::put(kit, cx, kTocList, part + p, kTextsX, row, g, InfoText::font_of(kit, kTocList, part + p)); };
                put(4, InfoText::message(kit, kMsgNumber, {id}, kBlue));
                const bool maker = known && v.by == RivalTable::kByName;
                put(maker ? 2 : 3, message(!known ? kMsgUnknown : maker ? static_cast<uint32_t>(rivals.car(r.car).maker) : kMsgNick + static_cast<uint32_t>(id)));
                uint32_t mid = kMsgUnknown;
                if (v.by < RivalTable::kSortCourses) {
                    if ((s.u32(0x49C4) >> r.course & 1) != 0) mid = course_message(r.course);
                } else if (v.by == RivalTable::kBeaten || v.by == RivalTable::kNotBeaten) {
                    mid = RivalTable::wins(s, id) == 0 ? kMsgSort + RivalTable::kNotBeaten : kMsgSort + RivalTable::kBeaten;
                } else if (v.by == RivalTable::kByTeam) {
                    if (r.team < 0) mid = kMsgDashes;
                    else if (known) mid = kMsgTeam + static_cast<uint32_t>(r.team);
                } else if (v.by == RivalTable::kByHonor) {
                    mid = RivalTable::status(s, id) < 3 ? kMsgDashes : kMsgSort + RivalTable::kByHonor;
                } else if (known) {
                    mid = kMsgCar + static_cast<uint32_t>(r.car);
                }
                put(v.by < RivalTable::kSortCourses || v.by == RivalTable::kByTeam ? 0 : 1, message(mid));
            }
            InfoText::cut(*cx.out, from, kTop, kBottom);
        }
        if (on_list) return under;

        const ListView& m = v.sorts;
        const bool faded = v.fading();
        kit.play_seq(cx, kTocSort, out && !faded ? kSeqSortOut : kSeqSortIn, faded ? kOver : t, false);
        const int step = m.scrolled(L);
        if (step >= 0 && !out) kit.play_seq(cx, kTocSort, m.dir > 0 ? kSeqSortDown : kSeqSortUp, step, false);
        const int first = faded ? m.cursor - v.sort_line : m.first() - (step >= 0 ? m.dir : 0);   // the marks follow when the list stands
        show(kTocSort, kSortUpMark, first > 0);
        show(kTocSort, kSortDownMark, first + m.lines < m.total);
        const double arrows = open ? blink(kSeqArrows, 2, m.arrows) : 0.0;
        for (uint32_t i = 0; i < 7; ++i)
            alpha(kTocSort, kSortHighlights + i, open && static_cast<int>(i) == m.line ? blink(kSeqBlink, 0, m.blink) : 0.0);
        const double x_courses = kit_y(kit, cx, kTocSort, kSortCourses);
        const auto rows_alpha = cx.ov[{kTocSort, kSortBars}], lights_alpha = cx.ov[{kTocSort, kSortLights}];
        alpha(kTocSort, kSortBars, 0.0);
        alpha(kTocSort, kSortLights, 0.0);
        alpha(kTocSort, kSortArrows, arrows);
        kit.walk(cx, kTocSort, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        cx.ov[{kTocSort, kSortBars}] = rows_alpha;
        cx.ov[{kTocSort, kSortLights}] = lights_alpha;
        const size_t rows = cx.out->size();
        group(kTocSort, kSortBars, 18, 224.0, 128.0);
        group(kTocSort, kSortLights, 9, 224.0, 128.0);
        InfoText::cut(*cx.out, rows, kSortTop, kSortBottom + 8.0);
        if (!open && !faded) return under;
        const size_t from = cx.out->size();
        for (int i = 0; i <= m.lines; ++i) {
            const int n = faded ? first + i : m.entry(i, L);
            if (n < 0 || n >= m.total) continue;
            const bool on = (v.enabled >> n & 1) != 0, course = n < RivalTable::kSortCourses;
            const double y = x_courses + (i == m.lines && step >= 0 && m.dir < 0 ? -32.0 - 32.0 * m.lines : 0.0);
            const uint32_t part = static_cast<uint32_t>(i) + (course ? 0u : 8u);
            InfoText::put(kit, cx, kTocSort, part, kSortX, y,
                          message(course ? on ? course_message(n) : kMsgUnknown : kMsgSort + static_cast<uint32_t>(n)), InfoText::font_of(kit, kTocSort, part), on ? 128 : kOffAlpha);
        }
        InfoText::cut(*cx.out, from, kSortTop, kSortBottom + 8.0);
        return under;
    }

    // The page of one rival; the profile lies over it.
    const bool on_rival = v.page == Page::kRival, is_open = open && on_rival;
    const bool rival_out = (on_rival && out) || v.to_course();   // RIVAL BATTLE: the page goes with the question
    const int64_t at = v.to_course() ? L - v.dlg_out - 1 : (on_rival && (out || !v.still)) || (v.page == Page::kProfile && v.from_course && !out) ? t : kOver;
    const int id = v.shown(L);
    const RivalTable::Rival& r = rivals.rival(id);
    const bool known = RivalTable::known(s, id), won = RivalTable::wins(s, id) != 0;
    kit.play_seq(cx, kTocRival, rival_out ? kSeqRivalOut : kSeqRivalIn, at, false);
    kit.play_seq(cx, kTocMarks, rival_out ? kSeqMarksOut : kSeqMarksIn, at, false);
    if (v.turn >= 0 && L > v.turn && !out) {
        kit.play_seq(cx, kTocRival, v.turn_dir > 0 ? kSeqNext : kSeqPrevious, L - v.turn - 1, false);
        kit.play_seq(cx, kTocMarks, kSeqMarksTurn, L - v.turn - 1, false);
    }
    alpha(kTocRival, kRivalArrows, is_open ? blink(kSeqArrows, 2, v.arrows) : 0.0);
    show(kTocRival, kProfilePlate, on_rival && won);
    show(kTocRival, kConquest, won);
    show(kTocRival, kHonor, RivalTable::status(s, id) >= 3);
    show(kTocRival, kBattlePlate, known);
    cx.frame_ov[{kTocRival, kBattle}] = battle_picture(r.battle);
    kit.walk(cx, kTocRival, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (known) {
        const int mark = mark_picture(r.mark);
        show(kTocMarks, 0, mark >= 0);
        show(kTocMarks, 1, r.team >= 0);
        if (mark >= 0) cx.frame_ov[{kTocMarks, 0}] = static_cast<uint32_t>(mark);
        if (r.team >= 0) cx.frame_ov[{kTocMarks, 1}] = static_cast<uint32_t>(r.team);
        kit.walk(cx, kTocMarks, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else {
        kit.walk(cx, kTocNone, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    }
    if ((is_open && (v.turn < 0 || !v.turning(L))) || (!on_rival && !rival_out && at > RivalInfo::kRivalIn)) {
        InfoText::put(kit, cx, kTocRival, 15, 0.0, 0.0, InfoText::message(kit, kMsgNo, {kBlue, id}), InfoText::kLatin);
        const uint32_t u = static_cast<uint32_t>(id);
        InfoText::put(kit, cx, kTocRival, 7, 120.0, 364.0, message(known ? kMsgName + u : kMsgUnknown), InfoText::kSmall);
        InfoText::put(kit, cx, kTocRival, 6, 120.0, 364.0, message(known ? kMsgNick + u : kMsgUnknown, kBlue), InfoText::kSmall);
        if (!known) InfoText::put(kit, cx, kTocNone, 1, 0.0, 0.0, message(kMsgNotKnown), InfoText::kBig);
    }
    if (v.page == Page::kProfile && t >= 0) profile(kit, cx, v, t);
    return under;
}

// FUN_002D5790.
void InfoArt::profile(const home::HomeArt& kit, home::HomeArt::Ctx& cx, const RivalInfo& v, int64_t t) const {
    using InfoText = garage::InfoText;
    const int64_t L = cx.L;
    const saveio::SaveData& s = kit.save();
    const int id = v.id();
    const RivalTable::Rival& r = rivals_.rival(id);
    const uint32_t car = static_cast<uint32_t>(r.car);
    const auto alpha = [&](uint32_t part, double a) { cx.ov[{kTocProfile, part}][kPropAlpha] = a; };
    const bool open = v.open_at(L);
    if (stats_id_ != id) {
        std::string err;
        stats_ = {};
        const auto record = rivals_.record(id);
        if (!kit.game_ || !game::car_stats(*kit.game_, car, record.data(), stats_, err)) stats_ = {};
        stats_id_ = id;
    }
    kit.play_seq(cx, kTocProfile, v.page_out >= 0 ? kSeqProfileOut : kSeqProfileIn, t, false);
    double arrows = 0.0;
    if (open && v.steps >= 2) {
        const modesel::MotionSeq& sq = kit.seqs_.at(kSeqArrows);
        arrows = sq.value(2, kPropAlpha, std::max<int64_t>(L - v.arrows, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    }
    alpha(kTextArrows, arrows);
    if (v.text <= 0) alpha(kTextUp, 0.0);
    if (v.text >= v.steps - 1) alpha(kTextDown, 0.0);
    if (v.theater) cx.frame_ov[{kTocProfile, 1}] = 1;   // BATTLE START
    else if (RivalTable::status(s, id) < 3) alpha(kSaveMark, 0.0);
    cx.frame_ov[{kTocProfile, kDrive}] = static_cast<uint32_t>(stats_.drive_icon + 2);
    cx.frame_ov[{kTocProfile, kTurbo}] = rivals_.car(r.car).turbo != 0 ? 9u : 8u;
    kit.walk(cx, kTocProfile, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    if (!open) return;

    const auto narrow = [&](uint32_t part, uint32_t mid, int bank) {
        home::HomeArt::Box b = kit.box(kTocProfile, part);
        b.x += 40, b.y += 112;
        const std::vector<uint32_t> codes = kit.msg(mid);
        kit.line(cx, codes, std::vector<int>(codes.size(), 10), b, 24, 16, 0, 3, bank);
    };
    narrow(20, rivals_.car(r.car).maker, 0);
    narrow(22, kMsgCar + car, 0);
    narrow(21, kMsgGrade + car, kBlue);
    const auto put = [&](uint32_t part, double x, double y, const InfoText::Glyphs& g) {
        InfoText::put(kit, cx, kTocProfile, part, x, y, g, InfoText::font_of(kit, kTocProfile, part));
    };
    const auto msg = [&](uint32_t mid, const std::vector<TextArg>& a = {}, int bank = 0) { return InfoText::message(kit, mid, a, bank); };
    constexpr double kCarX = 312.0, kCarY = 112.0, kRowX = 40.0, kRowY = 186.0;
    put(13, kCarX, kCarY, msg(0xE5D, {}, kBlue));
    put(14, kCarX, kCarY, msg(0xE1C, {}, kBlue));
    put(15, kCarX, kCarY, msg(0xE20, {}, kBlue));
    put(16, kCarX, kCarY, msg(0xE21, {}, kBlue));
    if (rivals_.car(r.car).secret == 2) {
        put(12, kCarX, kCarY, msg(0x307));
        put(17, kCarX, kCarY, msg(0x306));
        put(18, kCarX, kCarY, msg(0x308));
        put(19, kCarX, kCarY, msg(0x309));
    } else {
        put(12, kCarX, kCarY, msg(0x2F6, {stats_.cc, 0}));
        put(17, kCarX, kCarY, msg(0x2F5, {stats_.weight_kg, 0}));
        put(18, kCarX, kCarY, msg(0x2F8, {stats_.ps, 0, 0, stats_.ps_rpm, 0}));
        put(19, kCarX, kCarY, msg(0x2F9, {stats_.torque_x10 / 10, stats_.torque_x10 % 10, 0, 0, stats_.torque_rpm, 0}));
    }
    const uint32_t way = kMsgWay + (r.uphill ? 1u : 0u);
    put(4, kRowX, kRowY, msg(0xE5E, {}, kBlue));
    put(8, kRowX, kRowY, msg(0x35F, {kit.msg(course_message(r.course)), kit.msg(way)}));
    put(5, kRowX, kRowY, msg(0xE5F, {}, kBlue));
    put(9, kRowX, kRowY, msg(way));
    put(6, kRowX, kRowY, msg(0xE60, {}, kBlue));
    put(10, kRowX, kRowY, msg(0xE62, {kRed, 0, std::min(RivalTable::wins(s, id), 999), 5, kBlue, 0, std::min(RivalTable::losses(s, id), 999)}));
    put(7, kRowX, kRowY, msg(0xE61, {}, kBlue));
    put(11, kRowX, kRowY, msg(r.team < 0 ? kMsgDashes : kMsgTeam + static_cast<uint32_t>(r.team)));
    const size_t from = cx.out->size();
    put(kText, 0.0, -kTextLine * v.text, msg(kMsgProfile + static_cast<uint32_t>(id)));
    InfoText::cut(*cx.out, from, kTextTop, kTextBottom);
}

}  // namespace garage
