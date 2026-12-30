// RECORD CHALLENGE, course and ghost: state and drawing (record_challenge.md 6).
#include "scenes/record_course.h"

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
    film_wait = 18;
    reopened = false;
    mask = courses & 0x7FFFFu;
    if (mask == 0) mask = 1;
    if ((mask >> course & 1) == 0)
        for (course = 0; (mask >> course & 1) == 0;) ++course;
    course_was = course;
    blink = page_from + kIn[0] + 1;
}

void Course::reopen_ghost(int64_t from) {
    open(from, mask);
    page = next = Page::kGhost;
    film_wait = 1;
    reopened = true;
    blink = page_from + length_in() + 1;
}

void Course::turn(int64_t L, Page to) {
    next = to;
    out = L;
}

void Course::update(int64_t L) {
    if (out < 0 || L <= out + kOut[static_cast<int>(page)] + kGap - 1) return;
    page_from = out + kOut[static_cast<int>(page)] + kGap;
    out = -1;
    page = next;
    reopened = false;
    step = 0;
    if (page == Page::kOption) row = 0;
    if (page == Page::kGhost && ghost < 2 && !ghost_on(ghost)) ghost = 2;
    blink = page_from + kIn[static_cast<int>(page)] + 1;
}

Course::Event Course::tick(int64_t L, uint16_t edges) {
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
    if (ok) {
        if (page == Page::kGhost) {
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
constexpr uint32_t kBase = 20, kWord = 9, kWordTime = 0xC, kPoints = 10, kPlateObject = 77;
constexpr int kPointsAt = 0xEC68;
constexpr uint32_t kMsgPoints = 0x326, kMsgHelpCourse = 0x3C0, kMsgHelpGhost = 0x3C7, kMsgGhost = 0x357;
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
        return sq.value(obj, kPropAlpha, std::max<int64_t>(L - v.blink, 0) % (static_cast<int64_t>(sq.length) + 1), 1.0);
    };
    const bool out_now = v.out >= 0 && L > v.out, open = L > v.page_from + v.length_in() && v.out < 0 && (v.leave < 0 || L <= v.leave);
    const bool shown = open || v.leave >= 0;
    const int64_t t = out_now ? std::max<int64_t>(L - v.out - 2, 0) : L - v.page_from + 1;
    const uint32_t course = static_cast<uint32_t>(v.course);
    TestRunArt::Boxes boxes;

    // Backdrop: base, film, plates.
    kit.play_seq(cx, kTocBack, kSeqBackIn, L - v.backdrop_from + 1, false, true);
    kit.play_seq(cx, kTocBack, kSeqBackLoop, L - v.backdrop_from, true, true);
    cx.frame_ov[{kTocBack, kWord}] = kWordTime;
    if (film != nullptr) {
        home::HomeArt::Ctx base = cx;
        for (uint32_t p = 8; p < kBase; ++p) base.ov[{kTocBack, p}][kPropAlpha] = 0.0;
        kit.walk(base, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        out.push_back(*film);
        alpha(kTocBack, kBase, 0.0);
    }
    kit.walk(cx, kTocBack, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    const saveio::SaveData& save = kit.save();
    const int points = save.usable() ? static_cast<int16_t>(save.u8(kPointsAt) | save.u8(kPointsAt + 1) << 8) : 0;
    InfoText::put(kit, cx, kTocBack, kPoints, 0.0, 0.0, InfoText::message(kit, kMsgPoints, {points}), InfoText::font_of(kit, kTocBack, kPoints));

    uint32_t help = kMsgHelpCourse;
    if (v.page == Page::kCourse) {
        kit.play_seq(cx, kTocNames, out_now ? kSeqNamesOut : kSeqNamesIn, t, false, true);
        const int64_t mc = v.step != 0 ? L - v.move : Course::kMoveLen;
        const bool moving = mc < Course::kMoveLen;
        if (moving) kit.play_seq(cx, kTocNames, v.step > 0 ? kSeqNamesRight : kSeqNamesLeft, mc, false);
        const uint32_t old = moving ? static_cast<uint32_t>(v.course_was) : course, base[3] = {19, 0, 40};   // names, length and height, badges
        for (uint32_t i = 0; i < 3; ++i) {
            cx.frame_ov[{kTocNames, 2 + 2 * i}] = base[i] + old;
            cx.frame_ov[{kTocNames, 3 + 2 * i}] = base[i] + course;
            if (!moving) alpha(kTocNames, 3 + 2 * i, 0.0);
        }
        if (v.circuit()) alpha(kTocNames, 11, 0.0);
        const modesel::MotionSeq& arrows = kit.seqs_.at(kSeqArrows);
        const bool many = (v.mask & (v.mask - 1)) != 0;
        alpha(kTocNames, 8, shown && many ? arrows.value(2, kPropAlpha, std::max<int64_t>(L - v.page_from - Course::kIn[0], 0) % (static_cast<int64_t>(arrows.length) + 1), 1.0) : 0.0);
        const int64_t mark = std::max(v.page_from + Course::kIn[0], v.step != 0 ? v.move + Course::kMoveLen : 0);
        kit.play_seq(cx, kTocMap, kSeqMapMark, std::max<int64_t>(L - mark, 0), true);
        kit.play_seq(cx, kTocMap, out_now ? kSeqMapOut : kSeqMapIn, t, false, true);
        for (uint32_t i = 0; i < static_cast<uint32_t>(Course::kCourses); ++i)
            if (i != course || !shown || moving) alpha(kTocMap, i, 0.0);
        kit.walk(cx, kTocMap, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        kit.walk(cx, kTocNames, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
    } else if (v.page == Page::kOption) {
        const bool snow = course == 8 || course == 9;
        help = kMsgHelp[v.row];
        kit.play_seq(cx, kTocOption, out_now ? kSeqOptionOut : kSeqOptionIn, t, false);
        cx.frame_ov[{kTocOption, 71}] = course;
        cx.frame_ov[{kTocOption, 13}] = snow ? 0x1Au : 0x19u;
        cx.frame_ov[{kTocOption, 14}] = snow ? 0x1Bu : 0x1Cu;
        for (uint32_t i = 0; i < 3; ++i) alpha(kTocOption, 59 + i, open && static_cast<int>(i) == v.row ? loop(kSeqPlate, kPlateObject) : 0.0);
        const uint32_t chosen[3] = {static_cast<uint32_t>(v.dir), 2 + static_cast<uint32_t>(v.weather), 6 + static_cast<uint32_t>(v.night)};
        for (uint32_t i = 0; i < 8; ++i) {
            const bool on = open && std::find(std::begin(chosen), std::end(chosen), i) != std::end(chosen);
            alpha(kTocOption, 31 + i, on ? 1.0 : 0.0);
            alpha(kTocOption, 20 + i, on && i == chosen[v.row] ? loop(kSeqBlink, 0) : 0.0);
        }
        if (v.circuit())
            for (uint32_t p : {12u, 13u, 14u, 16u}) alpha(kTocOption, p, 0.3);
        kit.walk(cx, kTocOption, -1, 0.0, 0.0, 1.0, 1.0, 1.0, true);
        if (open) {
            const uint32_t weather[4] = {0x339, 0x33B, snow ? 0x33Du : 0x33Au, snow ? 0x33Eu : 0x33Cu};
            const uint32_t text[6] = {1000, 0x333 + static_cast<uint32_t>(v.dir), 999, weather[v.weather], 0x3A5, 0x33F + static_cast<uint32_t>(v.night)};
            TestRunArt::collect_boxes(kit, kTocOption, -1, 0.0, 0.0, boxes);
            for (uint32_t i = 0; i < 6; ++i) TestRunArt::text_at(kit, cx, kTocOption, boxes, i, text[i], InfoText::kLatin, i % 2 == 0 ? kNavy : -1);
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
    garage::InfoArt::help_line(kit, cx, help);
    kit.walk(cx, kTocHelp, -1, 0.0, 0.0, 1.0, 1.0, 1.0, false);
    if (gone > 0) kit.emit_black(cx, static_cast<int>(128 * gone / Course::kFadeOut));
    else if (L - v.first < Course::kFadeIn) kit.emit_black(cx, static_cast<int>(128 * (Course::kFadeIn - (L - v.first)) / Course::kFadeIn));
}

}  // namespace record
