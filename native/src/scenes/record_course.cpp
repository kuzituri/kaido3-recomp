// RECORD CHALLENGE, course and ghost: state and drawing (record_challenge.md 6).
#include "scenes/record_course.h"

#include "game/course_table.h"
#include "input/pad_state.h"
#include "scenes/info_screens.h"
#include "scenes/info_text.h"
#include "scenes/record_art.h"
#include "scenes/test_run_art.h"

namespace record {

void Course::open(int64_t from, uint32_t courses) {
    first = from;
    page = next = Page::kCourse;
    page_from = backdrop_from = from + 1;
    out = leave = move = -1;
    step = row = 0;
    left = Left::kNo;
    film_wait = versus ? 0 : 18;
    reopened = false;
    exchange = false;
    dialog = Dialog::kNone;
    dialog_out = sold = shown_from = -1;
    bought = -1;
    mask = courses & 0x7FFFFu;
    if (mask == 0) mask = 1;
    if ((mask >> course & 1) == 0)
        for (course = 0; (mask >> course & 1) == 0;) ++course;
    course_was = course;
    blink = page_from + kIn[0] + 1;
}

void Course::open_exchange(int64_t from, uint32_t courses, const std::array<int, 19>& cost, int rp) {
    course = 0;
    weather = night = dir = 0;
    open(from, courses);
    film_wait = 41;   // FIT
    exchange = true;
    prices = cost;
    points = rp;
}

// The course is paid; the next one that is left comes to the front.
void Course::take() {
    bought = course;
    points -= prices[static_cast<size_t>(course)];
    mask &= ~(1u << course);
    if (mask == 0) return;
    do course = (course + 1) % kCourses;
    while ((mask >> course & 1) == 0);
    course_was = course;
    step = 0;
}

Course::Event Course::tick_dialog(int64_t L, uint16_t edges) {
    if (dialog_out >= 0 || L <= dialog_from + kDialogIn) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    if (cancel && dialog == Dialog::kAsk) {   // only moves to NO (FUN_00355290)
        ask = 1;
        blink = L;
        return Event::kCancel;
    }
    if (ok || cancel) {
        if (dialog == Dialog::kDone) {   // the notice stays while the picture fades
            if ((mask & (mask - 1)) == 0) {
                left = Left::kCancel;
                leave = L;
                take();
            } else {
                sold = L;
            }
            return ok ? Event::kOk : Event::kCancel;
        }
        const bool yes = dialog == Dialog::kAsk && ask == 0;
        dialog_next = !yes ? Dialog::kNone : points < prices[static_cast<size_t>(course)] ? Dialog::kShort : Dialog::kDone;
        dialog_out = L;
        return ok && (dialog != Dialog::kAsk || yes) ? Event::kOk : Event::kCancel;
    }
    if (dialog != Dialog::kAsk || (!pressed(pad::kDown) && !pressed(pad::kUp))) return Event::kNone;
    ask = 1 - ask;
    blink = L;
    return Event::kMove;
}

void Course::reopen_ghost(int64_t from) {
    open(from, mask);
    page = next = Page::kGhost;
    film_wait = 1;
    reopened = true;
    blink = page_from + length_in() + 1;
}

void Course::reopen_option(int64_t from) {
    const int at = course, d = dir, w = weather, n = night;
    open(from, mask);
    course = course_was = at;
    dir = d, weather = w, night = n;
    page = next = Page::kOption;
    row = 0;
    film_wait = 1;
    blink = page_from + length_in() + 1;
}

void Course::turn(int64_t L, Page to) {
    next = to;
    out = L;
}

void Course::update(int64_t L) {
    if (sold >= 0) {
        if (L < sold + kFadeOut) return;
        shown_from = blink = sold + kFadeOut;
        sold = -1;
        dialog = Dialog::kNone;
        take();
        return;
    }
    if (dialog != Dialog::kNone) {
        if (dialog_out < 0 || L <= dialog_out + kDialogOut || left != Left::kNo) return;
        dialog_from = dialog_out + kDialogOut + 1;
        dialog_out = -1;
        dialog = dialog_next;
        blink = dialog_from;
        return;
    }
    if (out < 0 || L <= out + length_out() + kGap - 1) return;
    page_from = out + length_out() + kGap;
    out = -1;
    page = next;
    reopened = false;
    step = 0;
    if (page == Page::kOption) row = 0;
    if (page == Page::kOption && versus) dir = weather = night = 0;
    if (page == Page::kGhost && ghost < 2 && !ghost_on(ghost)) ghost = 2;
    blink = page_from + kIn[static_cast<int>(page)] + 1;
}

Course::Event Course::tick(int64_t L, uint16_t edges) {
    if (dialog != Dialog::kNone && left == Left::kNo && sold < 0) return tick_dialog(L, edges);
    if (!steady(L)) return Event::kNone;
    const auto pressed = [&](uint16_t b) { return (edges & b) != 0; };
    const bool ok = pressed(pad::kCross) || pressed(pad::kCircle), cancel = pressed(pad::kTriangle) || pressed(pad::kSquare);
    const int lr = pressed(pad::kRight) ? 1 : pressed(pad::kLeft) ? -1 : 0, ud = pressed(pad::kDown) ? 1 : pressed(pad::kUp) ? -1 : 0;
    if (cancel) {
        if (page == Page::kCourse) {
            left = Left::kCancel;
            leave = L;
        } else {
            turn(L, page == Page::kGhost ? Page::kOption : Page::kCourse);
        }
        return Event::kCancel;
    }
    if (ok && exchange) {
        dialog = Dialog::kAsk;
        dialog_from = L + 1;
        dialog_out = -1;
        ask = 0;
        blink = dialog_from + kDialogIn + 1;
        return Event::kOk;
    }
    if (ok) {
        if (page == Page::kOption && versus) {
            left = Left::kChosen;
            leave = L;
        } else if (page == Page::kGhost) {
            left = ghost == 0 ? Left::kGhosts : Left::kChosen;
            leave = L;
        } else {
            turn(L, page == Page::kCourse ? Page::kOption : Page::kGhost);
        }
        return Event::kOk;
    }
    if (page == Page::kCourse) {
        if (lr == 0) return Event::kNone;
        int to = course;
        do to = (to + lr + kCourses) % kCourses;
        while ((mask >> to & 1) == 0);
        if (to == course) return Event::kBlocked;
        course_was = course;
        course = to;
        if (circuit()) weather = night = 0;
        step = lr;
        move = L;
        blink = L;
        return Event::kMove;
    }
    if (page == Page::kGhost) {
        if (lr == 0) return Event::kNone;
        int to = ghost;
        do to = (to + lr + 3) % 3;
        while (to < 2 && !ghost_on(to));
        if (to == ghost) return Event::kBlocked;
        ghost = to;
        blink = L;
        return Event::kMove;
    }
    if (ud != 0) {
        row = (row + ud + 3) % 3;
        blink = L;
        return Event::kMove;
    }
    if (lr == 0) return Event::kNone;
    if (row != 0 && circuit()) return Event::kBlocked;
    int& v = row == 0 ? dir : row == 1 ? weather : night;
    const int n = row == 1 ? 4 : 2;
    v = (v + lr + n) % n;
    blink = L;
    return Event::kMove;
}

namespace {
using garage::InfoText;
using garage::TestRunArt;
constexpr uint32_t kTocHelp = 19241, kTocNames = 19311, kTocMap = 19312, kTocBack = 19313, kTocOption = 19314, kTocGhost = 19315;
constexpr int kSeqBlink = 0, kSeqNamesIn = 0x14, kSeqNamesRight = 0x16, kSeqNamesLeft = 0x17, kSeqMapIn = 0x18, kSeqMapOut = 0x19, kSeqMapMark = 0x1A, kSeqBackIn = 0x1B,
              kSeqBackLoop = 0x1C, kSeqOptionIn = 0x1D, kSeqOptionOut = 0x1E, kSeqPlate = 0x1F, kSeqGhostIn = 0x20, kSeqGhostOut = 0x21, kSeqArrows = 0x2B, kSeqNamesOut = 0x15;
constexpr int kPropAlpha = 15, kPropBank = 23;
constexpr int kNavy = 0x0B175E;
constexpr uint32_t kBase = 20, kWord = 9, kWordTime = 0xC, kWordCa = 8, kPoints = 10, kPlateObject = 77;
constexpr int kPointsAt = 0xEC68;
constexpr uint32_t kMsgPoints = 0x326, kMsgHelpCourse = 0x3C0, kMsgHelpGhost = 0x3C7, kMsgGhost = 0x357;
constexpr uint32_t kTocPrice = 19553, kWordExchange = 10, kMsgHelpExchange = 0xA63, kMsgPrice = 0xA79, kMsgPriceValue = 0x3FD, kMsgAsk = 0xA5E, kMsgAdded = 0xA5F, kMsgShort = 0xA60,
                   kMsgCourseName = 0x2C9;
constexpr double kPriceX = 96.0, kPriceY = 240.0;   // group 2 of 19553
// VS BATTLE: the same pages in packages of its own
constexpr uint32_t kTocVsBack = 19717, kTocVsOption = 19718, kVsBase = 17;
constexpr int kSeqVsBackIn = 0x378, kSeqVsTitleOut = 0x379, kSeqVsBackLoop = 0x37A, kSeqVsOptionIn = 0x37B, kSeqVsOptionOut = 0x37C, kSeqVsPlate = 0x37D, kSeqVsTitleIn = 0x38A;
constexpr uint32_t kMsgHelp[3] = {0x3C1, 0x3C3, 0x3C4};
}  // namespace

void RecordArt::course(const home::HomeArt& kit, int64_t L, const Course& v, const GpuTexture& fb, const GsDraw* film, std::vector<GsDraw>& out) {
    using Page = Course::Page;
    const int64_t gone = v.leave >= 0 ? std::max<int64_t>(L - v.leave, 0) : 0;
    if (L < v.first || gone >= Course::kFadeOut) return;
    home::HomeArt::Ctx cx;
    cx.L = L;
    cx.show = true;
    cx.fb = &fb;
    cx.out = &out;
    const auto alpha = [&](uint32_t pk, uint32_t part, double a) { cx.ov[{pk, part}][kPropAlpha] = a; };
    const auto loop = [&](int seq, uint32_t obj) {
        const modesel::MotionSeq& sq = kit.seqs_.at(seq);
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - (seq == kSeqVsPlate ? v.page_from : v.blink), 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool out_now = v.out >= 0 && L > v.out, open = L > v.page_from + v.length_in() && v.out < 0 && (v.leave < 0 || L <= v.leave);
    const bool shown = open || v.leave >= 0;
    const int64_t t = out_now ? std::max<int64_t>(L - v.out - 2, 0) : L - v.page_from + 1;
    const uint32_t course = static_cast<uint32_t>(v.course);
    TestRunArt::Boxes boxes;

    // Backdrop: base, film, plates.
    const uint32_t back = v.versus ? kTocVsBack : kTocBack, base_part = v.versus ? kVsBase : kBase;
    kit.play_seq(cx, back, v.versus ? kSeqVsBackIn : kSeqBackIn, L - v.backdrop_from + 1, false, true);
    kit.play_seq(cx, back, v.versus ? kSeqVsBackLoop : kSeqBackLoop, L - v.backdrop_from, true, true);
    if (!v.versus) cx.frame_ov[{kTocBack, kWord}] = v.exchange ? kWordExchange : v.kind == 1 ? kWordCa : kWordTime;
    else if (v.page == Page::kOption && !out_now) kit.play_seq(cx, back, kSeqVsTitleOut, 1000, false, true);
    else if (v.page == Page::kOption) kit.play_seq(cx, back, kSeqVsTitleIn, t, false, true);
    else if (out_now) kit.play_seq(cx, back, kSeqVsTitleOut, t, false, true);
    if (film != nullptr) {
        home::HomeArt::Ctx base = cx;
        for (uint32_t p = 8; p < base_part; ++p) base.ov[{back, p}][kPropAlpha] = 0.0;
        kit.walk(base, back, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        out.push_back(*film);
        alpha(back, base_part, 0.0);
    }
    kit.walk(cx, back, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const saveio::SaveData& save = kit.save();
    const int points = v.exchange ? v.points : save.usable() ? static_cast<int16_t>(save.u8(kPointsAt) | save.u8(kPointsAt + 1) << 8) : 0;
    if (!v.versus) InfoText::put(kit, cx, kTocBack, kPoints, 0.0, 0.0, InfoText::message(kit, kMsgPoints, {points}), InfoText::font_of(kit, kTocBack, kPoints));

    uint32_t help = v.exchange ? kMsgHelpExchange : kMsgHelpCourse;
    const bool free = v.dialog == Course::Dialog::kNone;
    if (v.page == Page::kCourse) {
        kit.play_seq(cx, kTocNames, out_now && !v.versus ? kSeqNamesOut : kSeqNamesIn, out_now && v.versus ? 1000 : t, false, true);
        const int64_t mc = v.step != 0 ? L - v.move : Course::kMoveLen;
        const bool moving = mc < Course::kMoveLen;
        if (moving) kit.play_seq(cx, kTocNames, v.step > 0 ? kSeqNamesRight : kSeqNamesLeft, mc, false);
        const uint32_t old = moving ? static_cast<uint32_t>(v.course_was) : course, base[3] = {19, 0, 40};   // names, length and height, badges
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocNames, 2 + 2 * i}] = base[i] + old;
            cx.frame_ov[{kTocNames, 3 + 2 * i}] = base[i] + course;
            if (!moving) alpha(kTocNames, 3 + 2 * i, 0.0);
        }
        if (old >= static_cast<uint32_t>(Course::kLong)) alpha(kTocNames, 6, 0.0);   // the circuits have no badge
        if (v.circuit()) alpha(kTocNames, 7, 0.0);
        const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
        const bool many = (v.mask & (v.mask - 1)) != 0;
        alpha(kTocNames, 8, shown && many && free && !moving ? arrows.value(2, kPropAlpha, std::max<int64_t>(L - std::max(v.page_from + Course::kIn[0], v.shown_from), 0) % (static_cast<int64_t>(arrows.length) + 1), 1.0) : 0.0);
        const int64_t mark = std::max(v.page_from + Course::kIn[0], v.step != 0 ? v.move + Course::kMoveLen : 0);
        kit.play_seq(cx, kTocMap, kSeqMapMark, std::max<int64_t>(L - mark, 0), true);
        kit.play_seq(cx, kTocMap, out_now ? kSeqMapOut : kSeqMapIn, t, false, true);
        for (uint32_t i = 0; i < static_cast<uint32_t>(Course::kCourses); ++i)
            if (i != course || !shown || moving || !free) alpha(kTocMap, i, 0.0);
        kit.walk(cx, kTocMap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.walk(cx, kTocNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (v.exchange && shown) {
            InfoText::put(kit, cx, kTocPrice, 0, kPriceX, kPriceY, InfoText::message(kit, kMsgPrice, {}, 3), InfoText::font_of(kit, kTocPrice, 0));
            InfoText::put(kit, cx, kTocPrice, 1, kPriceX, kPriceY, InfoText::message(kit, kMsgPriceValue, {0, v.prices[course], 4}), InfoText::font_of(kit, kTocPrice, 1));
        }
    } else if (v.page == Page::kOption) {
        const uint32_t opt = v.versus ? kTocVsOption : kTocOption, more = v.versus ? 1u : 0u;
        const bool snow = course == 8 || course == 9;
        help = kMsgHelp[v.row];
        kit.play_seq(cx, opt, v.versus ? (out_now ? kSeqVsOptionOut : kSeqVsOptionIn) : out_now ? kSeqOptionOut : kSeqOptionIn, t, false);
        cx.frame_ov[{opt, 71 + more}] = course;
        cx.frame_ov[{opt, 13}] = snow ? 0x1Au : 0x19u;
        cx.frame_ov[{opt, 14}] = snow ? 0x1Bu : 0x1Cu;
        for (uint32_t i = 0; i < 3; ++i) alpha(opt, 59 + i, (open || v.versus) && static_cast<int>(i) == v.row ? loop(v.versus ? kSeqVsPlate : kSeqPlate, kPlateObject + more) : 0.0);
        const uint32_t chosen[3] = {static_cast<uint32_t>(v.dir), 2 + static_cast<uint32_t>(v.weather), 6 + static_cast<uint32_t>(v.night)};
        for (uint32_t i = 0; i < 8; ++i) {
            const bool on = open && std::find(std::begin(chosen), std::end(chosen), i) != std::end(chosen);
            alpha(opt, 31 + i, on ? 1.0 : 0.0);
            alpha(opt, 20 + i, on && i == chosen[v.row] ? loop(kSeqBlink, 0) : 0.0);
        }
        if (v.circuit())
            for (uint32_t p : {12u, 13u, 14u, 16u}) alpha(opt, p, 0.3);
        kit.walk(cx, opt, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            const uint32_t weather[4] = {0x339, 0x33B, snow ? 0x33Du : 0x33Au, snow ? 0x33Eu : 0x33Cu};
            const uint32_t text[6] = {1000, 0x333 + static_cast<uint32_t>(v.dir), 999, weather[v.weather], 0x3A5, 0x33F + static_cast<uint32_t>(v.night)};
            TestRunArt::collect_boxes(kit, opt, -1, 0.0, 0.0, boxes);
            for (uint32_t i = 0; i < 6; ++i) TestRunArt::text_at(kit, cx, opt, boxes, i, text[i], InfoText::kLatin, i % 2 == 0 ? kNavy : -1);
        }
    } else {
        help = kMsgHelpGhost + static_cast<uint32_t>(v.ghost);
        kit.play_seq(cx, kTocGhost, out_now ? kSeqGhostOut : kSeqGhostIn, t, false, true);
        for (uint32_t i = 0; i < 3; ++i) {
            alpha(kTocGhost, 5 + i, open && static_cast<int>(i) == v.ghost ? loop(kSeqBlink, 0) : 0.0);
            if (i < 2 && !v.ghost_on(static_cast<int>(i))) alpha(kTocGhost, 2 + i, 0.3);
        }
        kit.walk(cx, kTocGhost, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (shown) {
            TestRunArt::collect_boxes(kit, kTocGhost, -1, 0.0, 0.0, boxes);
            const auto it = boxes.find(11);
            const home::HomeArt::Box b = kit.box(kTocGhost, 11);
            if (it != boxes.end())
                InfoText::put(kit, cx, kTocGhost, 11, it->second.first - b.x, it->second.second - b.y, InfoText::message(kit, kMsgGhost + static_cast<uint32_t>(v.ghost)),
                              InfoText::font_of(kit, kTocGhost, 11));
        }
    }
    cx.ov[{kTocHelp, 0}][kPropBank] = 2.0;
    if (v.dialog == Course::Dialog::kNone) garage::InfoArt::help_line(kit, cx, help);
    else kit.help_panel(cx);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (v.dialog != Course::Dialog::kNone && L >= v.dialog_from) {
        const InfoText::Glyphs name = InfoText::message(kit, kMsgCourseName + static_cast<uint32_t>(game::course_of_list(v.course)));
        if (v.dialog == Course::Dialog::kAsk) garage::InfoArt::popup_yes_no(kit, cx, v.dialog_from, v.dialog_out, v.ask, v.blink, kMsgAsk, {name});
        else if (v.dialog == Course::Dialog::kDone) garage::InfoArt::popup_ok(kit, cx, v.dialog_from, v.dialog_out, kMsgAdded, {name});
        else garage::InfoArt::popup_ok(kit, cx, v.dialog_from, v.dialog_out, kMsgShort);
    }
    const int64_t since = L - (v.shown_from >= 0 ? v.shown_from : v.first);
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / Course::kFadeOut));
    else if (v.sold >= 0) kit.emit_black(cx, static_cast<int>(128 * std::clamp<int64_t>(L - v.sold, 0, Course::kFadeOut) / Course::kFadeOut));
    else if (since < Course::kFadeIn) kit.emit_black(cx, static_cast<int>(128 * (Course::kFadeIn - since) / Course::kFadeIn));
}

}  // namespace record
